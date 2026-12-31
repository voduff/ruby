#pragma once
// Does the work of CCSpriteBatchNode::sortAllChildren() and CCSprite::updateTransform() for all batch nodes of a level at
// once, on several threads.
//
// The engine does it one node at a time while it draws. Nothing in there depends on another batch node, and within one
// a sprite only depends on its parent sprite. So every node is sorted by one thread, and then shared out in chunks of
// top level sprites. The results are the same to the last bit: positions use the same operations in the same order.
//
// OpenGL is never touched here. The caller draws the nodes in the engine's order on its own thread, and doesn't wait for
// all of them: it only makes sure with finish(index) that the one it is about to draw is complete.
#include "ThreadPool.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <vector>

namespace ruby {

/// Whether a class inherits the engine's own updateTransform() and friends. Provided by the mod.
using IsPlainSprite = bool (*)(cocos2d::CCSprite* sprite);

class BatchPreparer {
public:
    using Quad = cocos2d::ccV3F_C4B_T2F_Quad;

    struct Stats {
        int batches = 0, sorted = 0, sprites = 0, chunks = 0, leftovers = 0;
    };

    explicit BatchPreparer(IsPlainSprite isPlain) : m_isPlain(isPlain) {}

    /// Below this many top level sprites the caller is done before the others have started.
    static constexpr int kMinSpritesForThreads = 384;
    static constexpr int kChunk = 64;
    static constexpr int kMaxThreads = 32;

    void clear() {
        m_nodes.clear();
        m_added = 0;
    }

    /// Whether the nodes so far are worth it. If not, the engine is best left alone.
    bool isWorthwhile() const { return m_added >= kMinSpritesForThreads; }

    /// Adds a node that is going to be drawn in this frame.
    /// @param turn when it was drawn in the last frame, as the ones that are needed first should be done first
    void add(cocos2d::CCSpriteBatchNode* node, int turn = 0) {
        cocos2d::CCArray* children = node->m_pChildren;
        if (!children || !children->data) return;
        const bool needsSort = node->m_bReorderChildDirty && (!node->m_bManualSortChildren || node->m_bManualSortAllChildrenDirty);
        // Objects that left the screen leave empty slots behind. Sorting closes the gaps, and `num` is already the number
        // of sprites after that. Without sorting, the engine's loops simply end at the first gap.
        const int count = needsSort ? static_cast<int>(children->data->num) : countSprites(children);
        if (count == 0 && !needsSort) return;
        m_nodes.push_back({node, count, needsSort, turn, 0, 0, false, nullptr, 0});
        m_added += count;
    }

    /// How many sprites the engine's loops over an array reach.
    static int countSprites(cocos2d::CCArray* array) {
        if (!array || !array->data) return 0;
        int count = 0;
        while (count < static_cast<int>(array->data->num) && array->data->arr[count]) ++count;
        return count;
    }

    int size() const { return static_cast<int>(m_nodes.size()); }
    cocos2d::CCSpriteBatchNode* node(int index) const { return m_nodes[index].node; }
    Stats const& stats() const { return m_stats; }

    void run(ThreadPool& pool) {
        begin(pool);
        finish();
    }

    /// How many quads all the nodes have together.
    int quads() const {
        int count = 0;
        for (Node const& node : m_nodes) count += static_cast<int>(node.node->m_pobTextureAtlas->m_uTotalQuads);
        return count;
    }

    /// @param memory room for quads(), where the threads also write the finished quads to. Can be nullptr.
    void begin(ThreadPool& pool, Quad* memory = nullptr) {
        m_stats = {};
        m_stats.batches = size();
        // In the order of drawing. Among those that have to be sorted, the biggest come first, as they take longest.
        std::sort(m_nodes.begin(), m_nodes.end(), [](Node const& a, Node const& b) { return a.turn < b.turn; });
        m_sorts.clear();
        m_chunks.clear();
        m_copies.clear();
        m_nextCopy.store(0, std::memory_order_relaxed);
        if (m_states.size() < m_nodes.size()) m_states = std::vector<State>(m_nodes.size() * 2);
        for (int i = 0; i < size(); ++i) {
            Node& node = m_nodes[i];
            if (node.needsSort) m_sorts.push_back(i);
            node.firstChunk = static_cast<int>(m_chunks.size());
            for (int begin = 0; begin < node.sprites; begin += kChunk) {
                m_chunks.push_back({i, begin, std::min(begin + kChunk, node.sprites), 0, false, {}});
            }
            node.lastChunk = static_cast<int>(m_chunks.size());
            node.copy = memory;
            node.quads = static_cast<int>(node.node->m_pobTextureAtlas->m_uTotalQuads);
            if (memory) {
                for (int begin = 0; begin < node.quads; begin += kCopy) m_copies.push_back({i, begin, std::min(kCopy, node.quads - begin)});
                memory += node.quads;
            }
            m_states[i].copiesLeft.store(memory ? (node.quads + kCopy - 1) / kCopy : 0, std::memory_order_relaxed);
            m_states[i].isSorted.store(!node.needsSort, std::memory_order_relaxed);
            m_states[i].chunksLeft.store(node.lastChunk - node.firstChunk, std::memory_order_relaxed);
            m_stats.sprites += node.sprites;
        }
        std::sort(m_sorts.begin(), m_sorts.end(), [this](int a, int b) { return m_nodes[a].sprites > m_nodes[b].sprites; });
        m_stats.sorted = static_cast<int>(m_sorts.size());
        m_stats.chunks = static_cast<int>(m_chunks.size());
        m_nextSort.store(0, std::memory_order_relaxed);
        m_nextChunk.store(0, std::memory_order_relaxed);
        m_pool = &pool;
        m_isRunning = true;
        m_hasWorkers = m_stats.sprites >= kMinSpritesForThreads && pool.size() > 0;
        if (m_hasWorkers) pool.begin([](void* self, int thread) { static_cast<BatchPreparer*>(self)->work(thread); }, this);
    }

    bool isRunning() const { return m_isRunning; }

    /// Returns when a node is complete. Until then, the caller helps.
    void finish(int index) {
        Node& node = m_nodes[index];
        if (node.isFinished) return;
        State& state = m_states[index];
        while (!state.isSorted.load(std::memory_order_acquire) || state.chunksLeft.load(std::memory_order_acquire) > 0 ||
               state.copiesLeft.load(std::memory_order_acquire) > 0) {
            if (!step(0)) _mm_pause();
        }
        node.isFinished = true;
        // What the engine's updateQuad() does to the atlas itself, which the threads would only have fought over.
        cocos2d::CCTextureAtlas* const atlas = node.node->m_pobTextureAtlas;
        for (int i = node.firstChunk; i < node.lastChunk; ++i) {
            Chunk& chunk = m_chunks[i];
            if (chunk.isDirty) {
                atlas->setDirty(true);
                atlas->m_uTotalQuads = std::max(atlas->m_uTotalQuads, chunk.quadsEnd);
            }
            m_stats.leftovers += static_cast<int>(chunk.leftovers.size());
            for (cocos2d::CCSprite* sprite : chunk.leftovers) sprite->updateTransform();
            if (!chunk.leftovers.empty() && node.copy) std::memcpy(node.copy, atlas->m_pQuads, node.quads * sizeof(Quad));
        }
    }

    /// Where the finished quads of a node are. nullptr if the engine should draw it: there was no room, or nothing has
    /// changed, and OpenGL still has the quads from last time.
    Quad const* copyOf(int index) const {
        Node const& node = m_nodes[index];
        cocos2d::CCTextureAtlas* const atlas = node.node->m_pobTextureAtlas;
        return atlas->isDirty() && static_cast<int>(atlas->m_uTotalQuads) == node.quads ? node.copy : nullptr;
    }

    /// Returns when all nodes are complete and no thread is at work any more.
    void finish() {
        if (!m_isRunning) return;
        m_isRunning = false;
        if (m_hasWorkers) {
            m_pool->finish();
        } else {
            work(0);
        }
        for (int i = 0; i < size(); ++i) finish(i);
    }

private:
    struct Node {
        cocos2d::CCSpriteBatchNode* node;
        int sprites;
        bool needsSort;
        int turn, firstChunk, lastChunk;
        bool isFinished;
        Quad* copy = nullptr;
        int quads = 0;
    };
    struct Copy {
        int node, begin, count;
    };
    static constexpr int kCopy = 256;
    struct alignas(64) State {
        std::atomic<bool> isSorted{false};
        std::atomic<int> chunksLeft{0}, copiesLeft{0};
    };
    struct Chunk {
        int node, begin, end;
        unsigned int quadsEnd;
        bool isDirty;
        /// Sprites that have to go through the engine's own code, together with their children.
        std::vector<cocos2d::CCSprite*> leftovers;
    };

    void work(int thread) {
        while (step(thread)) {}
    }

    /// Does one piece of work, if there is any left.
    bool step(int thread) {
        if (m_nextSort.load(std::memory_order_relaxed) < static_cast<int>(m_sorts.size())) {
            int const i = m_nextSort.fetch_add(1, std::memory_order_relaxed);
            if (i < static_cast<int>(m_sorts.size())) {
                sort(m_nodes[m_sorts[i]].node, thread);
                m_states[m_sorts[i]].isSorted.store(true, std::memory_order_release);
                return true;
            }
        }
        int const count = static_cast<int>(m_chunks.size());
        if (m_nextChunk.load(std::memory_order_relaxed) >= count) return copyStep();
        int const i = m_nextChunk.fetch_add(1, std::memory_order_relaxed);
        if (i >= count) return copyStep();
        Chunk& chunk = m_chunks[i];
        State& state = m_states[chunk.node];
        while (!state.isSorted.load(std::memory_order_acquire)) _mm_pause();
        cocos2d::CCObject** const sprites = m_nodes[chunk.node].node->m_pChildren->data->arr;
        for (int j = chunk.begin; j < chunk.end; ++j) {
            if (j + kPrefetch < chunk.end) prefetch(sprites[j + kPrefetch]);
            transform(static_cast<cocos2d::CCSprite*>(sprites[j]), chunk, thread);
        }
        state.chunksLeft.fetch_sub(1, std::memory_order_release);
        return true;
    }

    bool copyStep() {
        int const count = static_cast<int>(m_copies.size());
        if (m_nextCopy.load(std::memory_order_relaxed) >= count) return false;
        int const i = m_nextCopy.fetch_add(1, std::memory_order_relaxed);
        if (i >= count) return false;
        Copy const& copy = m_copies[i];
        State& state = m_states[copy.node];
        while (state.chunksLeft.load(std::memory_order_acquire) > 0) _mm_pause();
        Node const& node = m_nodes[copy.node];
        std::memcpy(node.copy + copy.begin, node.node->m_pobTextureAtlas->m_pQuads + copy.begin, copy.count * sizeof(Quad));
        state.copiesLeft.fetch_sub(1, std::memory_order_release);
        return true;
    }

    static constexpr int kPrefetch = 3;
    static void prefetch(void const* object) {
        // A sprite is about 600 bytes. These are the lines that transform() reads and writes.
        for (int offset : {0, 64, 128, 192, 256, 320, 384, 448, 512, 576}) {
            _mm_prefetch(static_cast<char const*>(object) + offset, _MM_HINT_T0);
        }
    }

    // -- order ----------------------------------------------------------------------------------

    /// Fields of the engine's objects without a public name, in libcocos2d.dll 2.2081.
    enum Field : std::size_t {
        kPlaceAmongChildren = 0x24, kPlaceInAtlas = 0x28, kZOrder = 0x2c, kArrival = 0x30, kIsMoved = 0x112, kHasExtraTransform = 0x11d,
        kPlacedX = 0x114, kPlacedY = 0x118,
    };
    template <class Type>
    static Type& at(void* object, std::size_t offset) { return *reinterpret_cast<Type*>(static_cast<char*>(object) + offset); }

    struct Keyed {
        std::uint64_t key;
        cocos2d::CCObject* sprite;
        bool operator<(Keyed const& other) const { return key < other.key; }
    };
    struct Placed {
        cocos2d::CCSprite* sprite;
        int from;
    };
    /// Memory that each thread keeps.
    struct alignas(64) Workspace {
        std::vector<Keyed> keyed, merged;
        std::vector<Placed> placed;
        std::vector<cocos2d::ccV3F_C4B_T2F_Quad> quads;
        std::uintptr_t plainClass = 0;
    };

    /// CCSpriteBatchNode::sortAllChildren(). The engine sorts from scratch and then swaps quads into place. But most
    /// of a node is still in order from the last frame, with new sprites at the end, and a sprite that is going to be
    /// placed anew doesn't need its old quad.
    void sort(cocos2d::CCSpriteBatchNode* node, int thread) {
        Workspace& space = m_spaces[thread];
        cocos2d::CCArray* const children = node->m_pChildren;
        if (!node->m_bUseChildIndex || !children || !children->data) return node->sortAllChildren();
        static_cast<cocos2d::CCNode*>(node)->updateChildIndexes();  // closes gaps

        auto* const array = children->data;
        int const count = static_cast<int>(array->num);
        space.keyed.resize(count);
        int inOrder = count;
        std::uint64_t last = 0;
        for (int i = 0; i < count; ++i) {
            if (i + 8 < count) _mm_prefetch(reinterpret_cast<char const*>(array->arr[i + 8]), _MM_HINT_T0);
            auto* const sprite = array->arr[i];
            if (!sprite || !isPlain(static_cast<cocos2d::CCSprite*>(sprite), space)) return node->sortAllChildren();
            std::uint64_t const key = static_cast<std::uint64_t>(at<std::uint32_t>(sprite, kZOrder) ^ 0x80000000u) << 32 | at<std::uint32_t>(sprite, kArrival);
            // Two that are equal: which one comes first depends on every step of the engine's algorithm.
            if (key == last && i > 0) return node->sortAllChildren();
            if (key < last && inOrder == count) inOrder = i;
            last = key;
            space.keyed[i] = {key, sprite};
        }
        if (inOrder < count) {
            auto const middle = space.keyed.begin() + inOrder;
            std::sort(middle, space.keyed.end());
            space.merged.resize(count);
            std::merge(space.keyed.begin(), middle, middle, space.keyed.end(), space.merged.begin());
            for (int i = 1; i < count; ++i) {
                if (space.merged[i].key == space.merged[i - 1].key) return node->sortAllChildren();
            }
            space.keyed.swap(space.merged);
        }
        for (int i = 0; i < count; ++i) {
            auto* const sprite = space.keyed[i].sprite;
            array->arr[i] = sprite;
            if (at<int>(sprite, kPlaceAmongChildren) != i) at<int>(sprite, kPlaceAmongChildren) = i;
        }

        space.placed.clear();
        for (int i = 0; i < count; ++i) {
            auto* const sprite = static_cast<cocos2d::CCSprite*>(array->arr[i]);
            if (sprite->m_bReorderChildDirty) sprite->sortAllChildren();
        }
        for (int i = 0; i < count; ++i) place(static_cast<cocos2d::CCSprite*>(array->arr[i]), space.placed);
        reorderAtlas(node, space);
        node->m_bReorderChildDirty = false;
        node->m_bManualSortAllChildrenDirty = false;
    }

    /// CCSpriteBatchNode::updateAtlasIndex(): children with a negative z order come before their parent.
    static void place(cocos2d::CCSprite* sprite, std::vector<Placed>& placed) {
        cocos2d::CCArray* const children = sprite->m_pChildren;
        int const count = children && children->data ? static_cast<int>(children->data->num) : 0;
        bool isPlaced = sprite->m_bDontDraw;
        for (int i = 0; i < count; ++i) {
            auto* const child = static_cast<cocos2d::CCSprite*>(children->data->arr[i]);
            if (!child) break;
            if (!isPlaced && at<int>(child, kZOrder) >= 0) {
                placed.push_back({sprite, static_cast<int>(sprite->m_uAtlasIndex)});
                isPlaced = true;
            }
            place(child, placed);
        }
        if (!isPlaced) placed.push_back({sprite, static_cast<int>(sprite->m_uAtlasIndex)});
    }

    static void reorderAtlas(cocos2d::CCSpriteBatchNode* node, Workspace& space) {
        auto& placed = space.placed;
        int const count = static_cast<int>(placed.size());
        auto* const quads = node->m_pobTextureAtlas->m_pQuads;
        auto** const descendants = node->m_pobDescendants->data->arr;
        int first = 0;
        while (first < count && placed[first].from == first) ++first;
        if (first == count) return;
        space.quads.resize(count);
        for (int i = first; i < count; ++i) {
            if (placed[i].from != i && !placed[i].sprite->m_bDirty) space.quads[i] = quads[placed[i].from];
        }
        for (int i = first; i < count; ++i) {
            auto* const sprite = placed[i].sprite;
            if (placed[i].from == i) continue;
            if (!sprite->m_bDirty) quads[i] = space.quads[i];
            sprite->m_uAtlasIndex = i;
            descendants[i] = sprite;
            at<int>(sprite, kPlaceInAtlas) = i;
        }
    }

    // -- position -------------------------------------------------------------------------------

    /// Sprites that follow each other are mostly of the same class.
    bool isPlain(cocos2d::CCSprite* sprite, Workspace& space) const {
        std::uintptr_t const table = at<std::uintptr_t>(sprite, 0);
        if (table == space.plainClass) return true;
        if (!m_isPlain(sprite)) return false;
        space.plainClass = table;
        return true;
    }

    /// CCAffineTransformConcat()
    static cocos2d::CCAffineTransform combine(cocos2d::CCAffineTransform const& a, cocos2d::CCAffineTransform const& b) {
        return {a.a * b.a + a.b * b.c, a.a * b.b + a.b * b.d, a.c * b.a + a.d * b.c, a.c * b.b + a.d * b.d,
                a.tx * b.a + a.ty * b.c + b.tx, a.tx * b.b + a.ty * b.d + b.ty};
    }

    /// CCNode::nodeToParentTransform(), with the operations in the engine's order. Rare cases go to the engine.
    static cocos2d::CCAffineTransform const& toParent(cocos2d::CCSprite* sprite, cocos2d::CCAffineTransform& other) {
        auto& transform = sprite->m_sTransform;
        float x = sprite->m_obPosition.x, y = sprite->m_obPosition.y;
        if (!sprite->m_bTransformDirty) {
            if (at<bool>(sprite, kIsMoved)) {
                transform.tx = (x - at<float>(sprite, kPlacedX)) + transform.tx;
                transform.ty = (y - at<float>(sprite, kPlacedY)) + transform.ty;
                at<float>(sprite, kPlacedX) = x;
                at<float>(sprite, kPlacedY) = y;
                at<bool>(sprite, kIsMoved) = false;
            }
            return transform;
        }
        if (sprite->m_fSkewX != 0.0f || sprite->m_fSkewY != 0.0f || at<bool>(sprite, kHasExtraTransform)) {
            other = sprite->nodeToParentTransform();
            return other;
        }
        at<float>(sprite, kPlacedX) = x;
        at<float>(sprite, kPlacedY) = y;
        auto const& anchor = sprite->m_obAnchorPointInPoints;
        if (sprite->m_bIgnoreAnchorPointForPosition) {
            x = x + anchor.x;
            y = y + anchor.y;
        }
        constexpr float kRadians = 0.01745329252f;
        float cosX = 1.0f, sinX = 0.0f, cosY = 1.0f, sinY = 0.0f;
        float const rotationX = sprite->m_fRotationX, rotationY = sprite->m_fRotationY;
        if (rotationX != 0.0f || rotationY != 0.0f) {
            float const angleX = -(rotationX * kRadians);
            cosX = cosf(angleX);
            sinX = sinf(angleX);
            cosY = cosX;
            sinY = sinX;
            if (rotationX != rotationY) {
                float const angleY = -(rotationY * kRadians);
                cosY = cosf(angleY);
                sinY = sinf(angleY);
            }
        }
        float const scaleX = sprite->m_fScaleX, scaleY = sprite->m_fScaleY;
        if (anchor.x != 0.0f || anchor.y != 0.0f) {
            y = y + (-anchor.y * cosX * scaleY - anchor.x * sinY * scaleX);
            x = x + (-anchor.x * cosY * scaleX - -anchor.y * sinX * scaleY);
        }
        transform.a = scaleX * cosY;
        transform.b = scaleX * sinY;
        transform.c = -sinX * scaleY;
        transform.d = scaleY * cosX;
        transform.tx = x;
        transform.ty = y;
        sprite->m_bTransformDirty = false;
        at<bool>(sprite, kIsMoved) = false;
        return transform;
    }

    static cocos2d::ccVertex3F vertex(float x, float y, float z) { return {x, y, z}; }

    /// CCSprite::updateTransform(), apart from the two fields of the atlas that all sprites share.
    void transform(cocos2d::CCSprite* sprite, Chunk& chunk, int thread) {
        if (!isPlain(sprite, m_spaces[thread]) || (sprite->m_bDirty && sprite->m_bUseVertexMod)) {
            chunk.leftovers.push_back(sprite);
            return;
        }
        if (sprite->m_bDirty) {
            auto* const parent = static_cast<cocos2d::CCSprite*>(sprite->m_pParent);
            const bool isNested = parent && static_cast<cocos2d::CCNode*>(parent) != sprite->m_pobBatchNode;
            auto& quad = sprite->m_sQuad;
            if (!sprite->m_bVisible || (isNested && parent->m_bShouldBeHidden)) {
                quad.br.vertices = quad.tl.vertices = quad.tr.vertices = quad.bl.vertices = vertex(0.0f, 0.0f, 0.0f);
                sprite->m_bShouldBeHidden = true;
            } else {
                sprite->m_bShouldBeHidden = false;
                cocos2d::CCAffineTransform other;
                auto const& own = toParent(sprite, other);
                sprite->m_transformToBatch = isNested ? combine(own, parent->m_transformToBatch) : own;
                if (sprite->m_bDontDraw) {
                    // only its children are drawn
                } else if (sprite->_realOpacity == 0) {
                    quad.br.vertices = quad.tl.vertices = quad.tr.vertices = quad.bl.vertices = vertex(0.0f, 0.0f, 0.0f);
                } else {
                    placeQuad(sprite);
                }
            }
            if (!sprite->m_bDontDraw && sprite->m_pobTextureAtlas) {
                const unsigned int index = sprite->m_uAtlasIndex;
                sprite->m_pobTextureAtlas->m_pQuads[index] = quad;
                chunk.quadsEnd = std::max(chunk.quadsEnd, index + 1);
                chunk.isDirty = true;
            }
            sprite->m_bRecursiveDirty = false;
            sprite->m_bDirty = false;
        }
        cocos2d::CCArray* children = sprite->m_pChildren;
        if (!children || !children->data) return;
        for (unsigned int i = 0; i < children->data->num && children->data->arr[i]; ++i) {
            transform(static_cast<cocos2d::CCSprite*>(children->data->arr[i]), chunk, thread);
        }
    }

    static void placeQuad(cocos2d::CCSprite* sprite) {
        const float x1 = sprite->m_obOffsetPosition.x;
        const float y1 = sprite->m_obOffsetPosition.y;
        const float x2 = x1 + sprite->m_obRect.size.width;
        const float y2 = y1 + sprite->m_obRect.size.height;
        auto const& t = sprite->m_transformToBatch;
        const float x = t.tx, y = t.ty;
        const float cr = t.a, sr = t.b, cr2 = t.d, sr2 = -t.c;
        const float z = sprite->m_fVertexZ;
        auto& quad = sprite->m_sQuad;
        quad.bl.vertices = vertex(x1 * cr - y1 * sr2 + x, x1 * sr + y1 * cr2 + y, z);
        quad.br.vertices = vertex(x2 * cr - y1 * sr2 + x, x2 * sr + y1 * cr2 + y, z);
        quad.tr.vertices = vertex(x2 * cr - y2 * sr2 + x, x2 * sr + y2 * cr2 + y, z);
        quad.tl.vertices = vertex(x1 * cr - y2 * sr2 + x, x1 * sr + y2 * cr2 + y, z);
    }

    IsPlainSprite m_isPlain;
    std::vector<Node> m_nodes;
    std::vector<Chunk> m_chunks;
    std::vector<Copy> m_copies;
    alignas(64) std::atomic<int> m_nextCopy{0};
    std::vector<State> m_states;
    std::vector<int> m_sorts;
    ThreadPool* m_pool = nullptr;
    bool m_isRunning = false, m_hasWorkers = false;
    Workspace m_spaces[kMaxThreads + 1];
    alignas(64) std::atomic<int> m_nextSort{0};
    alignas(64) std::atomic<int> m_nextChunk{0};
    int m_added = 0;
    Stats m_stats;
};

}  // namespace ruby
