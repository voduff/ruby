#pragma once
// Test builds only (cmake -DRUBY_VERIFY=ON). In every frame, prepares the level twice from the same state, once by Ruby
// and once by the engine, and compares all bytes of all sprites, their order and their vertices.
#include "BatchPreparer.hpp"
#include "ObjectMover.hpp"
#include "ObjectPainter.hpp"
#include "SectionCuller.hpp"

#include <array>
#include <cstring>
#include <set>
#include <string>
#include <vector>

namespace ruby {

class Verifier {
public:
    struct Result {
        std::uint64_t frames = 0, sprites = 0, dirtySprites = 0, sortedNodes = 0, differentSprites = 0, differentQuads = 0, differentOrders = 0, differentAtlases = 0, emptySlots = 0;
    };

    Result const& result() const { return m_result; }

    void run(BatchPreparer& preparer, ThreadPool& pool, std::vector<cocos2d::CCSpriteBatchNode*> const& nodes) {
        collect(nodes);
        copyOut(m_before);
        preparer.run(pool);
        compareWithEngine(nodes);
    }

protected:
    void collect(std::vector<cocos2d::CCSpriteBatchNode*> const& nodes) {
        m_regions.clear();
        for (auto* node : nodes) {
            addRegion(kNode, node, sizeof *node);
            auto* atlas = node->m_pobTextureAtlas;
            addRegion(kAtlas, atlas, sizeof *atlas);
            addRegion(kQuad, atlas->m_pQuads, atlas->m_uTotalQuads * sizeof *atlas->m_pQuads);
            addArray(node->m_pobDescendants);
            addArray(node->m_pChildren);
            addSprites(node->m_pChildren);
            m_result.sortedNodes += node->m_bReorderChildDirty;
        }
    }

    void compareWithEngine(std::vector<cocos2d::CCSpriteBatchNode*> const& nodes) {
        for (auto* node : nodes) node->sortAllChildren();
        copyOut(m_byRuby);

        for (Region const& region : m_regions) std::memcpy(region.data, &m_before[region.offset], region.size);
        for (auto* node : nodes) {
            node->sortAllChildren();
            for (int i = 0; i < BatchPreparer::countSprites(node->m_pChildren); ++i) static_cast<cocos2d::CCSprite*>(node->m_pChildren->data->arr[i])->updateTransform();
        }
        for (Region const& region : m_regions) {
            if (std::memcmp(region.data, &m_byRuby[region.offset], region.size) == 0) continue;
            switch (region.kind) {
                case kSprite: ++m_result.differentSprites; break;
                case kQuad: ++m_result.differentQuads; break;
                case kArray: ++m_result.differentOrders; break;
                default: ++m_result.differentAtlases; break;
            }
        }
        ++m_result.frames;
    }

    enum Kind { kNode, kAtlas, kQuad, kArray, kSprite };
    struct Region {
        Kind kind;
        void* data;
        std::size_t size, offset;
    };

    void addRegion(Kind kind, void* data, std::size_t size) {
        std::size_t const offset = m_regions.empty() ? 0 : m_regions.back().offset + m_regions.back().size;
        m_regions.push_back({kind, data, size, offset});
    }
    void addArray(cocos2d::CCArray* array) {
        if (!array || !array->data) return;
        addRegion(kArray, array->data, sizeof *array->data);
        // While there are gaps, the field behind `max` holds the number of slots to look at. It is -1 otherwise.
        int slots;
        std::memcpy(&slots, reinterpret_cast<char const*>(array->data) + 8, sizeof slots);
        slots = std::min(std::max(slots, static_cast<int>(array->data->num)), static_cast<int>(array->data->max));
        if (slots > 0) addRegion(kArray, array->data->arr, slots * sizeof(void*));
    }
    void addSprite(cocos2d::CCSprite* sprite) {
        addRegion(kSprite, sprite, sizeof *sprite);
        ++m_result.sprites;
        m_result.dirtySprites += sprite->m_bDirty;
        addArray(sprite->m_pChildren);
        addSprites(sprite->m_pChildren);
    }
    void addSprites(cocos2d::CCArray* array) {
        if (!array || !array->data) return;
        for (unsigned int i = 0, found = 0; found < array->data->num && i < array->data->max; ++i) {
            if (auto* sprite = static_cast<cocos2d::CCSprite*>(array->data->arr[i])) {
                ++found;
                addSprite(sprite);
            } else {
                ++m_result.emptySlots;
            }
        }
    }
    void copyOut(std::vector<unsigned char>& to) {
        to.resize(m_regions.empty() ? 0 : m_regions.back().offset + m_regions.back().size);
        for (Region const& region : m_regions) std::memcpy(&to[region.offset], region.data, region.size);
    }

    std::vector<Region> m_regions;
    std::vector<unsigned char> m_before, m_byRuby;
    Result m_result;
};

/// Preparing while drawing: does it all at once first, puts everything back, does it again as usual, and compares every
/// node at the moment it is drawn, and everything at the end.
class OverlapVerifier : Verifier {
public:
    struct Result {
        std::uint64_t frames = 0, draws = 0, differentDraws = 0, differentRegions = 0;
    };
    Result const& result() const { return m_overlap; }

    void begin(BatchPreparer& preparer, ThreadPool& pool, std::vector<cocos2d::CCSpriteBatchNode*> const& nodes) {
        collect(nodes);
        copyOut(m_before);
        preparer.run(pool);
        copyOut(m_byRuby);
        for (Region const& region : m_regions) std::memcpy(region.data, &m_before[region.offset], region.size);
        preparer.clear();
        for (auto* node : nodes) preparer.add(node);
        preparer.begin(pool);
        m_isActive = true;
        ++m_overlap.frames;
    }

    void onDraw(cocos2d::CCSpriteBatchNode* node) {
        if (!m_isActive) return;
        for (Region const& region : m_regions) {
            if (region.kind != kQuad || region.data != node->m_pobTextureAtlas->m_pQuads) continue;
            ++m_overlap.draws;
            m_overlap.differentDraws += std::memcmp(region.data, &m_byRuby[region.offset], region.size) != 0;
        }
    }

    void onEnd() {
        if (!m_isActive) return;
        m_isActive = false;
        for (Region const& region : m_regions) {
            // Drawing changes the nodes and atlases themselves.
            if (region.kind == kNode || region.kind == kAtlas) continue;
            m_overlap.differentRegions += std::memcmp(region.data, &m_byRuby[region.offset], region.size) != 0;
        }
    }

private:
    bool m_isActive = false;
    Result m_overlap;
};

/// The same for the colours: Ruby paints its objects, everything is put back, the game goes through the full list, and
/// all bytes of the objects that Ruby had painted have to be the same.
class PaintVerifier {
public:
    struct Result {
        std::uint64_t frames = 0, objects = 0, painted = 0, differentObjects = 0, differentSprites = 0, differentColors = 0, differentQuads = 0, differentKeys = 0;
    };

    Result const& result() const { return m_result; }

    void beforePainting(PlayLayer* layer) {
        m_layer = layer;
        m_regions.clear();
        m_before.clear();
        for (int i = 0; i < layer->m_activeObjectsCount; ++i) {
            GameObject* object = layer->m_activeObjects[i];
            m_current = i;
            bool const isEnhanced = object->getHasSyncedAnimation() || object->getHasRotateAction();
            add(kObject, object, isEnhanced ? sizeof(EnhancedGameObject) : sizeof(GameObject));
            if (object->m_baseColor) add(kColor, object->m_baseColor, sizeof *object->m_baseColor);
            if (object->m_detailColor) add(kColor, object->m_detailColor, sizeof *object->m_detailColor);
            addQuad(object);
            addChildren(object);
            for (auto* sprite : {object->m_colorSprite, object->m_glowSprite}) {
                if (!sprite) continue;
                add(kSprite, sprite, sizeof *sprite);
                addQuad(sprite);
                addChildren(sprite);
            }
        }
    }

    void afterPainting(ObjectPainter const& painter) {
        m_isPending = true;
        ++m_result.frames;
        m_result.objects += painter.objects().size();
        m_result.painted += painter.stats().painted;
        // Let the game mix all colours again.
        m_mixed.clear();
        for (int key : painter.keys()) {
            auto& word = m_layer->m_keyPulses.m_bits[key >> 5];
            if (word >> (key & 31) & 1) m_mixed.push_back({key, m_layer->m_keyColors[key], m_layer->m_keyOpacities[key]});
        }
        for (auto& word : m_layer->m_keyPulses.m_bits) word = 0;
        m_byRuby.resize(m_before.size());
        for (Region& region : m_regions) {
            region.isPainted = painter.isPainted(region.object);
            std::memcpy(&m_byRuby[region.offset], address(region), region.size);
        }
        // Only now, as a sprite can be in the list twice.
        for (Region const& region : m_regions) {
            // An object that Ruby leaves to the game must not have been touched, except that one of these can be the first
            // with a key. Its m_groupColor is where the game's function leaves the result.
            if (!region.isPainted) {
                if (region.kind == kObject) std::memcpy(&static_cast<GameObject*>(region.data)->m_groupColor, &m_before[region.offset + offsetof(GameObject, m_groupColor)], 3);
                check(region, &m_before[region.offset]);
            }
            std::memcpy(address(region), &m_before[region.offset], region.size);
        }
    }

    void compare(ObjectPainter const& painter) {
        if (!m_isPending) return;
        m_isPending = false;
        for (std::size_t i = 0; i < m_mixed.size(); ++i) {
            auto const& [key, color, opacity] = m_mixed[i];
            if (std::memcmp(&m_layer->m_keyColors[key], &color, sizeof color) != 0 || m_layer->m_keyOpacities[key] != opacity) ++m_result.differentKeys;
        }
        for (Region const& region : m_regions) {
            if (region.isPainted) check(region, &m_byRuby[region.offset]);
        }
    }

private:
    enum Kind { kObject, kColor, kSprite, kQuad };
    struct Region {
        Kind kind;
        void* data;  // of the atlas, for a quad: its memory can move
        std::size_t size, offset;
        int object;
        unsigned int index;
        bool isPainted;
    };

    static void* address(Region const& region) {
        return region.kind == kQuad ? &static_cast<cocos2d::CCTextureAtlas*>(region.data)->m_pQuads[region.index] : region.data;
    }
    void check(Region const& region, void const* expected) {
        if (std::memcmp(address(region), expected, region.size) == 0) return;
        ++(region.kind == kObject ? m_result.differentObjects : region.kind == kColor ? m_result.differentColors : region.kind == kSprite ? m_result.differentSprites : m_result.differentQuads);
    }
    void add(Kind kind, void* data, std::size_t size, unsigned int index = 0) {
        Region const region{kind, data, size, m_before.size(), m_current, index, false};
        m_regions.push_back(region);
        m_before.resize(region.offset + size);
        std::memcpy(&m_before[region.offset], address(region), size);
    }
    void addQuad(cocos2d::CCSprite* sprite) {
        if (sprite->m_pobBatchNode && sprite->m_pobTextureAtlas && sprite->m_uAtlasIndex < sprite->m_pobTextureAtlas->m_uTotalQuads) {
            add(kQuad, sprite->m_pobTextureAtlas, sizeof(cocos2d::ccV3F_C4B_T2F_Quad), sprite->m_uAtlasIndex);
        }
    }
    void addChildren(cocos2d::CCSprite* sprite) {
        for (int i = 0; i < BatchPreparer::countSprites(sprite->m_pChildren); ++i) {
            auto* child = static_cast<cocos2d::CCSprite*>(sprite->m_pChildren->data->arr[i]);
            add(kSprite, child, sizeof *child);
            addQuad(child);
            addChildren(child);
        }
    }

    struct Mixed {
        int key;
        cocos2d::ccColor3B color;
        float opacity;
    };

    PlayLayer* m_layer = nullptr;
    std::vector<Mixed> m_mixed;
    std::vector<Region> m_regions;
    std::vector<unsigned char> m_before, m_byRuby;
    int m_current = 0;
    bool m_isPending = false;
    Result m_result;
};

/// Culling: Ruby only looks, everything it touched is put back, then the game does it all.
class CullVerifier {
public:
    struct Result {
        std::uint64_t frames = 0, visible = 0, linked = 0, leaving = 0, lists = 0, marks = 0, active = 0, bounds = 0;
    };
    Result const& result() const { return m_result; }

    template <class Original>
    void run(GJBaseGameLayer* layer, SectionCuller& culler, ThreadPool& pool, Original original) {
        // Everything in the layer's own list of objects, on screen or not.
        std::vector<GameObject*> objects;
        for (unsigned int i = 0; i < layer->m_objects->count(); ++i) objects.push_back(static_cast<GameObject*>(layer->m_objects->objectAtIndex(i)));
        auto const read = [&](std::vector<State>& states) {
            states.resize(objects.size());
            for (std::size_t i = 0; i < objects.size(); ++i) std::memcpy(&states[i], reinterpret_cast<char*>(objects[i]) + 0x300, sizeof(State));
        };
        std::vector<State> before, byRuby, byGame;
        read(before);
        std::vector<char> layerBefore(reinterpret_cast<char*>(layer), reinterpret_cast<char*>(layer) + kLayerPart);
        culler.before(layer);
        original();
        culler.after();
        culler.look(pool);
        read(byRuby);
        auto const visible = culler.visible(), linked = culler.linked();
        auto leaving = culler.leaving();
        for (GameObject* object : culler.leavingLinked()) {
            if (object->m_isActivated) leaving.push_back(object);
        }
        m_result.linked += linked.size();
        for (std::size_t i = 0; i < objects.size(); ++i) std::memcpy(reinterpret_cast<char*>(objects[i]) + 0x300, &before[i], sizeof(State));
        for (auto field : {SectionCuller::kLeft, SectionCuller::kRight, SectionCuller::kBottom, SectionCuller::kTop}) at<int>(layer, field) = at<int>(layerBefore.data(), field);
        at<bool>(layer, SectionCuller::kKeepObjects) = at<bool>(layerBefore.data(), SectionCuller::kKeepObjects);
        original();
        read(byGame);

        ++m_result.frames;
        m_result.visible += visible.size();
        m_result.leaving += leaving.size();
        auto const* list = at<gd::vector<GameObject*>>(layer, SectionCuller::kObjects).data();
        m_result.lists += visible.size() != static_cast<std::size_t>(at<int>(layer, SectionCuller::kCount)) || !std::equal(visible.begin(), visible.end(), list);
        auto const* links = at<gd::vector<GameObject*>>(layer, SectionCuller::kLastLinked).data();
        m_result.lists += linked.size() != static_cast<std::size_t>(at<int>(layer, SectionCuller::kLastLinkedCount)) || !std::equal(linked.begin(), linked.end(), links);
        std::set<GameObject*> const seen(visible.begin(), visible.end());
        std::set<GameObject*> const left(leaving.begin(), leaving.end());
        for (std::size_t i = 0; i < objects.size(); ++i) {
            // What the interface's and the moved objects do comes later, and is the game's own function either way.
            bool const isLate = objects[i]->m_isUIObject || (before[i].isActive() && !byGame[i].isActive() && !left.contains(objects[i]) && isOutOfReach(layer, objects[i]));
            if (isLate) continue;
            m_result.active += (before[i].isActive() && !byGame[i].isActive()) != left.contains(objects[i]);
            m_result.marks += !seen.contains(objects[i]) && byRuby[i].bytes[0xee] != byGame[i].bytes[0xee];
            m_result.bounds += std::memcmp(byRuby[i].bytes + 0x40, byGame[i].bytes + 0x40, 0x12) != 0;
        }
    }

private:
    static constexpr std::size_t kLayerPart = 0x3200;
    struct State {
        unsigned char bytes[0xf0];
        bool isActive() const { return bytes[5]; }
    };
    static bool isOutOfReach(GJBaseGameLayer* layer, GameObject* object) {
        int const x = object->m_outerSectionIndex, y = object->m_middleSectionIndex;
        return x < at<int>(layer, SectionCuller::kLeft) || x > at<int>(layer, SectionCuller::kRight) || y < at<int>(layer, SectionCuller::kBottom) || y > at<int>(layer, SectionCuller::kTop);
    }
    Result m_result;
};

/// Moving: Ruby moves the objects, they are put back, and then the game moves them.
class MoveVerifier {
public:
    template <class Original>
    void run(GJBaseGameLayer* layer, cocos2d::CCArray* array, double dx, double dy, Original original) {
        std::vector<GameObject*> objects;
        for (int i = 0; i < BatchPreparer::countSprites(array); ++i) objects.push_back(static_cast<GameObject*>(array->data->arr[i]));
        using State = std::array<char, kEnd - kBegin>;
        std::vector<State> before(objects.size()), byRuby(objects.size());
        std::vector<char> leaves(objects.size());
        std::vector<std::pair<int, int>> sections(objects.size());
        for (std::size_t i = 0; i < objects.size(); ++i) {
            std::memcpy(&before[i], reinterpret_cast<char*>(objects[i]) + kBegin, sizeof(State));
            sections[i] = {objects[i]->m_outerSectionIndex, objects[i]->m_middleSectionIndex};
        }
        for (std::size_t i = 0; i < objects.size(); ++i) {
            ObjectMover::place(layer, objects[i], dx, dy);
            leaves[i] = ObjectMover::leavesSection(layer, objects[i]);
        }
        for (std::size_t i = 0; i < objects.size(); ++i) std::memcpy(&byRuby[i], reinterpret_cast<char*>(objects[i]) + kBegin, sizeof(State));
        for (std::size_t i = objects.size(); i-- > 0;) std::memcpy(reinterpret_cast<char*>(objects[i]) + kBegin, &before[i], sizeof(State));
        original();
        ++m_calls;
        for (std::size_t i = 0; i < objects.size(); ++i) {
            auto const* now = reinterpret_cast<char*>(objects[i]) + kBegin;
            // Leaving a section can mark the object at 0x3ee, which updateObjectSection() does by itself.
            byRuby[i][0x3ee - kBegin] = now[0x3ee - kBegin];
            m_different += std::memcmp(now, &byRuby[i], sizeof(State)) != 0;
            bool const hasLeft = sections[i] != std::pair{objects[i]->m_outerSectionIndex, objects[i]->m_middleSectionIndex};
            m_missed += hasLeft && !leaves[i];
            m_left += hasLeft;
        }
        m_objects += objects.size();
        if (m_calls % 20000 == 0) geode::log::info("verify moving: {} calls, {} objects, {} left their section | different: {} objects, {} missed", m_calls, m_objects, m_left, m_different, m_missed);
    }

private:
    static constexpr std::size_t kBegin = 0x280, kEnd = 0x520;
    std::uint64_t m_calls = 0, m_objects = 0, m_left = 0, m_different = 0, m_missed = 0;
};

}  // namespace ruby
