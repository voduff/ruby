#pragma once
// Does the work of CCSpriteBatchNode::sortAllChildren() and CCSprite::updateTransform() for all batch nodes of a level at
// once, on several threads.
//
// The engine does it one node at a time while it draws. Nothing in there depends on another batch node, and within one
// a sprite only depends on its parent sprite. So every node is sorted by one thread, and then shared out in chunks of
// top level sprites. The results are the same to the last bit: positions use the same operations in the same order.
//
// OpenGL is never touched here. The caller draws the nodes afterwards, in the engine's order, on its own thread.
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
    void add(cocos2d::CCSpriteBatchNode* node) {
        cocos2d::CCArray* children = node->m_pChildren;
        if (!children || !children->data) return;
        const bool needsSort = node->m_bReorderChildDirty && (!node->m_bManualSortChildren || node->m_bManualSortAllChildrenDirty);
        // Objects that left the screen leave empty slots behind. Sorting closes the gaps, and `num` is already the number
        // of sprites after that. Without sorting, the engine's loops simply end at the first gap.
        const int count = needsSort ? static_cast<int>(children->data->num) : countSprites(children);
        if (count == 0 && !needsSort) return;
        m_nodes.push_back({node, count, needsSort});
        m_added += count;
    }

    /// How many sprites the engine's loops over an array reach.
    static int countSprites(cocos2d::CCArray* array) {
        if (!array || !array->data) return 0;
        int count = 0;
        while (count < static_cast<int>(array->data->num) && array->data->arr[count]) ++count;
        return count;
    }

    std::vector<cocos2d::CCSpriteBatchNode*> const& prepared() const { return m_prepared; }
    Stats const& stats() const { return m_stats; }

    void run(ThreadPool& pool) {
        m_prepared.clear();
        m_stats = {};
        m_stats.batches = static_cast<int>(m_nodes.size());
        if (m_nodes.empty()) return;

        // Sort the biggest first. Transform the nodes that need no sorting first, and the biggest sorted ones last.
        std::sort(m_nodes.begin(), m_nodes.end(), [](Node const& a, Node const& b) {
            return a.needsSort != b.needsSort ? a.needsSort : a.sprites > b.sprites;
        });
        m_sortCount = 0;
        m_chunks.clear();
        if (m_isSorted.size() < m_nodes.size()) m_isSorted = std::vector<std::atomic<bool>>(m_nodes.size() * 2);
        for (std::size_t i = 0; i < m_nodes.size(); ++i) {
            m_sortCount += m_nodes[i].needsSort;
            m_isSorted[i].store(!m_nodes[i].needsSort, std::memory_order_relaxed);
            m_stats.sprites += m_nodes[i].sprites;
        }
        for (int i = static_cast<int>(m_nodes.size()) - 1; i >= 0; --i) {
            for (int begin = 0; begin < m_nodes[i].sprites; begin += kChunk) {
                m_chunks.push_back({i, begin, std::min(begin + kChunk, m_nodes[i].sprites), 0, false});
            }
        }
        m_nextSort.store(0, std::memory_order_relaxed);
        m_nextChunk.store(0, std::memory_order_relaxed);
        for (auto& list : m_leftovers) list.sprites.clear();

        if (m_stats.sprites < kMinSpritesForThreads || pool.size() == 0) {
            work(0);
        } else {
            pool.run([](void* self, int thread) { static_cast<BatchPreparer*>(self)->work(thread); }, this);
        }

        // What the engine's updateQuad() does to the atlas itself, which the threads would only have fought over.
        for (Chunk const& chunk : m_chunks) {
            if (!chunk.isDirty) continue;
            cocos2d::CCTextureAtlas* atlas = m_nodes[chunk.node].node->m_pobTextureAtlas;
            atlas->setDirty(true);
            atlas->m_uTotalQuads = std::max(atlas->m_uTotalQuads, chunk.quadsEnd);
        }
        for (auto& list : m_leftovers) {
            m_stats.leftovers += static_cast<int>(list.sprites.size());
            for (cocos2d::CCSprite* sprite : list.sprites) sprite->updateTransform();
        }
        m_stats.sorted = m_sortCount;
        m_stats.chunks = static_cast<int>(m_chunks.size());
        for (Node const& node : m_nodes) m_prepared.push_back(node.node);
    }

private:
    struct Node {
        cocos2d::CCSpriteBatchNode* node;
        int sprites;
        bool needsSort;
    };
    struct Chunk {
        int node, begin, end;
        unsigned int quadsEnd;
        bool isDirty;
    };
    /// Sprites that have to go through the engine's own code, together with their children.
    struct alignas(64) Leftovers {
        std::vector<cocos2d::CCSprite*> sprites;
    };

    void work(int thread) {
        for (int i; (i = m_nextSort.fetch_add(1, std::memory_order_relaxed)) < m_sortCount;) {
            sort(m_nodes[i].node, thread);
            m_isSorted[i].store(true, std::memory_order_release);
        }
        const int count = static_cast<int>(m_chunks.size());
        for (int i; (i = m_nextChunk.fetch_add(1, std::memory_order_relaxed)) < count;) {
            Chunk& chunk = m_chunks[i];
            while (!m_isSorted[chunk.node].load(std::memory_order_acquire)) _mm_pause();
            unsigned int quadsEnd = 0;
            bool isDirty = false;
            cocos2d::CCObject** sprites = m_nodes[chunk.node].node->m_pChildren->data->arr;
            for (int j = chunk.begin; j < chunk.end; ++j) {
                if (j + kPrefetch < chunk.end) prefetch(sprites[j + kPrefetch]);
                transform(static_cast<cocos2d::CCSprite*>(sprites[j]), quadsEnd, isDirty, thread);
            }
            chunk.quadsEnd = quadsEnd;
            chunk.isDirty = isDirty;
        }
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
    void transform(cocos2d::CCSprite* sprite, unsigned int& quadsEnd, bool& isDirty, int thread) {
        if (!isPlain(sprite, m_spaces[thread]) || (sprite->m_bDirty && sprite->m_bUseVertexMod)) {
            m_leftovers[thread].sprites.push_back(sprite);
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
                quadsEnd = std::max(quadsEnd, index + 1);
                isDirty = true;
            }
            sprite->m_bRecursiveDirty = false;
            sprite->m_bDirty = false;
        }
        cocos2d::CCArray* children = sprite->m_pChildren;
        if (!children || !children->data) return;
        for (unsigned int i = 0; i < children->data->num && children->data->arr[i]; ++i) {
            transform(static_cast<cocos2d::CCSprite*>(children->data->arr[i]), quadsEnd, isDirty, thread);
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
    std::vector<std::atomic<bool>> m_isSorted;
    std::vector<cocos2d::CCSpriteBatchNode*> m_prepared;
    Leftovers m_leftovers[kMaxThreads + 1];
    Workspace m_spaces[kMaxThreads + 1];
    alignas(64) std::atomic<int> m_nextSort{0};
    alignas(64) std::atomic<int> m_nextChunk{0};
    int m_sortCount = 0, m_added = 0;
    Stats m_stats;
};

}  // namespace ruby
