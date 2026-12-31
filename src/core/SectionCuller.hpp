#pragma once
// Replaces what GJBaseGameLayer::preUpdateVisibility() does with the objects in the level's sections, on several threads.
//
// The game goes through all objects around the screen three times: it marks those that were visible in the last frame,
// looks which ones are visible now, and takes those out that no longer are. Nothing of that depends on another object,
// so one look at each is enough. Only taking objects out changes the batch nodes, and is left to one thread, in the
// game's order.
//
// The game's function still runs for everything else, like the size of the view. Its lists are hidden from it meanwhile.
#include <Geode/Geode.hpp>

#include "ThreadPool.hpp"

#include <algorithm>
#include <cstring>
#include <unordered_set>
#include <vector>

namespace ruby {

template <class Type>
Type& at(void* object, std::size_t offset) {
    return *reinterpret_cast<Type*>(static_cast<char*>(object) + offset);
}

class SectionCuller {
public:
    /// Fields of the layer that this needs, in GeometryDash.exe 2.2081.
    enum Field : std::size_t {
        kZoom = 0x1a8, kAngle = 0x324, kCameraX = 0x50c, kCameraY = 0x510, kGroups = 0xe58, kLastLinked = 0xeb8,
        kLastLinkedCount = 0xed0, kLastLinkedCapacity = 0xed4, kDictionary = 0x1030, kLeft = 0x308c, kRight = 0x3090, kBottom = 0x3094, kTop = 0x3098,
        kIsEditor = 0x309c, kKeepObjects = 0x3180, kExtraWidth = 0x3208, kExtraHeight = 0x320c, kObjects = 0x3280, kCount = 0x3298,
        kCapacity = 0x329c, kUiObjects = 0x3548, kSections = 0x3598, kSizes = 0x3640,
    };
    static constexpr int kChunk = 64;

    static bool canCull(GJBaseGameLayer* layer) {
        return !at<bool>(layer, kIsEditor);
    }

    /// Hides the objects from the game's function.
    void before(GJBaseGameLayer* layer) {
        m_layer = layer;
        m_old = {at<int>(layer, kLeft), at<int>(layer, kRight), at<int>(layer, kBottom), at<int>(layer, kTop)};
        m_keepsObjects = at<bool>(layer, kKeepObjects);
        m_sectionsEnd = at<void*>(layer, kSections + 8);
        at<void*>(layer, kSections + 8) = at<void*>(layer, kSections);
        m_lastLinkedCount = std::exchange(at<int>(layer, kLastLinkedCount), 0);
        m_uiObjects = std::exchange(at<cocos2d::CCArray*>(layer, kUiObjects), nullptr);
        if (!m_noObjects) {
            m_noObjects = cocos2d::CCDictionary::create();
            m_noObjects->retain();
        }
        m_movedObjects = std::exchange(at<cocos2d::CCDictionary*>(layer, kDictionary), m_noObjects);
    }

    void after() {
        at<void*>(m_layer, kSections + 8) = m_sectionsEnd;
        at<int>(m_layer, kLastLinkedCount) = m_lastLinkedCount;
        at<cocos2d::CCArray*>(m_layer, kUiObjects) = m_uiObjects;
        at<cocos2d::CCDictionary*>(m_layer, kDictionary) = m_movedObjects;
    }

    /// Looks at all objects and fills visible() and leaving(). Changes nothing but the objects' marks.
    void look(ThreadPool& pool) {
        m_new = {at<int>(m_layer, kLeft), at<int>(m_layer, kRight), at<int>(m_layer, kBottom), at<int>(m_layer, kTop)};
        findView();
        collectChunks();
        m_hasLinks = !m_layer->m_visibilityGroups.empty();
        auto const& lastLinked = at<gd::vector<GameObject*>>(m_layer, kLastLinked);
        for (int i = 0; i < m_lastLinkedCount; ++i) lastLinked[i]->m_unk3ee = true;
        m_next.store(0, std::memory_order_relaxed);
        if (m_total < 256) {
            work();
        } else {
            pool.run([](void* self, int) { static_cast<SectionCuller*>(self)->work(); }, this);
        }
        m_visible.clear();
        m_leaving.clear();
        for (Chunk const& chunk : m_chunks) {
            auto const* found = &m_found[chunk.output];
            m_visible.insert(m_visible.end(), found, found + chunk.visible);
            m_leaving.insert(m_leaving.end(), found + chunk.size - chunk.leaving, found + chunk.size);
        }
        lookAtInterface();
        lookAtLinks();
    }

    /// Hands the visible objects over and takes the others out.
    void apply() {
        store(m_visible, kObjects, kCount, kCapacity);
        for (GameObject* object : m_leavingLinked) object->deactivateObject(false);
        store(m_linked, kLastLinked, kLastLinkedCount, kLastLinkedCapacity);
        for (GameObject* object : m_leaving) object->deactivateObject(false);
        if (m_uiObjects) {
            for (unsigned int i = 0; i < m_uiObjects->count(); ++i) static_cast<GameObject*>(m_uiObjects->objectAtIndex(i))->deactivateObject(false);
        }
        if (m_movedObjects) {
            for (cocos2d::CCDictElement *element = m_movedObjects->m_pElements, *next; element; element = next) {
                next = static_cast<cocos2d::CCDictElement*>(element->hh.next);
                auto* object = static_cast<GameObject*>(element->getObject());
                int const x = object->m_outerSectionIndex, y = object->m_middleSectionIndex;
                if (x < m_new.left || x > m_new.right || y < m_new.bottom || y > m_new.top) object->deactivateObject(true);
            }
            m_movedObjects->removeAllObjects();
        }
        auto* nodes = m_layer->m_batchNodes;
        for (unsigned int i = 0; nodes && i < nodes->count(); ++i) static_cast<cocos2d::CCNode*>(nodes->objectAtIndex(i))->updateChildIndexes();
    }

    std::vector<GameObject*> const& visible() const { return m_visible; }
    std::vector<GameObject*> const& leaving() const { return m_leaving; }
    std::vector<GameObject*> const& leavingLinked() const { return m_leavingLinked; }
    std::vector<GameObject*> const& linked() const { return m_linked; }

private:
    using Column = gd::vector<gd::vector<GameObject*>*>;
    struct Range {
        int left, right, bottom, top;
        bool contains(int x, int y) const { return x >= left && x <= right && y >= bottom && y <= top; }
    };
    struct Chunk {
        GameObject** objects;
        int size, output;
        bool wasVisible, isVisible, checksAll;
        int visible, leaving;
    };

    void findView() {
        float const zoom = at<float>(m_layer, kZoom);
        cocos2d::CCSize const size = cocos2d::CCDirector::sharedDirector()->getWinSize();
        m_screen = size;
        float x = at<float>(m_layer, kCameraX), y = at<float>(m_layer, kCameraY);
        float width = size.width / zoom, height = size.height / zoom;
        if (at<float>(m_layer, kAngle) != 0.0f && at<float>(m_layer, kExtraWidth) != 0.0f) {
            float const extraWidth = at<float>(m_layer, kExtraWidth) / zoom, extraHeight = at<float>(m_layer, kExtraHeight) / zoom;
            x = x - extraWidth * 0.5f;
            y = y - extraHeight * 0.5f;
            width = width + extraWidth;
            height = height + extraHeight;
        }
        m_minX = x;
        m_minY = y;
        m_maxX = x + width;
        m_maxY = y + height;
    }

    void collectChunks() {
        auto const& sections = at<gd::vector<Column*>>(m_layer, kSections);
        auto const& sizes = at<gd::vector<gd::vector<int>*>>(m_layer, kSizes);
        int const columns = static_cast<int>(sections.size());
        // Which sections the game takes for ones in the middle of the screen, where it doesn't check active objects. It
        // compares the size of the grid, not the section's index.
        bool const checksColumn = !(m_new.left + 1 < columns && columns < m_new.right - 1);
        m_chunks.clear();
        m_total = 0;
        for (int x = std::min(m_old.left, m_new.left); x <= std::max(m_old.right, m_new.right) && x < columns; ++x) {
            if (x < 0 || !sections[x]) continue;
            int const rows = static_cast<int>(sections[x]->size());
            bool const checksAll = checksColumn || !(m_new.bottom + 1 < rows && rows < m_new.top - 1);
            for (int y = std::min(m_old.bottom, m_new.bottom); y <= std::max(m_old.top, m_new.top) && y < rows; ++y) {
                if (y < 0 || !(*sections[x])[y]) continue;
                bool const wasVisible = m_old.contains(x, y), isVisible = m_new.contains(x, y);
                if (!wasVisible && !isVisible) continue;
                int const size = (*sizes[x])[y];
                for (int i = 0; i < size; i += kChunk) {
                    int const part = std::min(kChunk, size - i);
                    m_chunks.push_back({(*sections[x])[y]->data() + i, part, m_total, wasVisible, isVisible, checksAll, 0, 0});
                    m_total += part;
                }
            }
        }
        if (m_found.size() < static_cast<std::size_t>(m_total)) m_found.resize(m_total * 2);
    }

    static bool isOutside(cocos2d::CCRect const& rect, float minX, float minY, float maxX, float maxY) {
        return rect.origin.x > maxX || minX > rect.origin.x + rect.size.width || rect.origin.y > maxY || minY > rect.origin.y + rect.size.height;
    }

    static void prefetch(void const* object) {
        for (int offset : {0, 0x280, 0x300, 0x340, 0x380, 0x3c0}) _mm_prefetch(static_cast<char const*>(object) + offset, _MM_HINT_T0);
    }

    void work() {
        int const count = static_cast<int>(m_chunks.size());
        for (int i; (i = m_next.fetch_add(1, std::memory_order_relaxed)) < count;) {
            Chunk& chunk = m_chunks[i];
            GameObject** const found = &m_found[chunk.output];
            for (int j = 0; j < chunk.size; ++j) {
                if (j + 4 < chunk.size) prefetch(chunk.objects[j + 4]);
                GameObject* const object = chunk.objects[j];
                bool const isActive = object->m_isActivated;
                bool const isVisible = chunk.isVisible && !object->m_isGroupDisabled &&
                    ((!chunk.checksAll && isActive) || !isOutside(object->getObjectTextureRect(), m_minX, m_minY, m_maxX, m_maxY) || at<bool>(object, 0x388));
                if (isVisible) found[chunk.visible++] = object;
                // deactivateObject(false) takes an object out that is marked and active. It marks all the others.
                if (chunk.wasVisible && !m_keepsObjects && isActive && !isVisible) found[chunk.size - ++chunk.leaving] = object;
                // (The game marks the visible ones too, a moment later, and takes that back when it shows them.)
                if (object->m_unk3ee == isVisible) object->m_unk3ee = !isVisible;
            }
            std::reverse(found + chunk.size - chunk.leaving, found + chunk.size);
        }
    }

    void lookAtInterface() {
        if (!m_uiObjects) return;
        for (unsigned int i = 0; i < m_uiObjects->count(); ++i) {
            auto* object = static_cast<GameObject*>(m_uiObjects->objectAtIndex(i));
            bool const isVisible = !object->m_isGroupDisabled &&
                (!isOutside(object->getObjectTextureRect(), 0.0f, 0.0f, m_screen.width, m_screen.height) || at<bool>(object, 0x388));
            if (isVisible) m_visible.push_back(object);
            object->m_unk3ee = !isVisible;
        }
    }

    /// One visible object is enough to show everything that a "link visible" trigger ties to it.
    void lookAtLinks() {
        m_linked.clear();
        m_leavingLinked.clear();
        if (m_hasLinks) {
            // The same container as the game's, as its order decides which objects come first.
            std::unordered_set<int> links;
            for (GameObject* object : m_visible) {
                if (int const link = at<int>(object, 0x374); link > 0) links.insert(link);
            }
            for (int link : links) {
                auto const group = m_layer->m_visibilityGroups.find(link);
                if (group == m_layer->m_visibilityGroups.end()) continue;
                for (GameObject* object : group->second) {
                    if ((object->m_isActivated && !object->m_unk3ee) || object->m_isGroupDisabled) continue;
                    object->m_unk3ee = false;
                    m_visible.push_back(object);
                    m_linked.push_back(object);
                }
            }
            std::erase_if(m_leaving, [](GameObject* object) { return !object->m_unk3ee; });
        }
        auto const& lastLinked = at<gd::vector<GameObject*>>(m_layer, kLastLinked);
        for (int i = 0; i < m_lastLinkedCount; ++i) {
            if (lastLinked[i]->m_unk3ee) m_leavingLinked.push_back(lastLinked[i]);
        }
    }

    /// The game's lists never shrink, and their used size is kept apart.
    void store(std::vector<GameObject*> const& from, Field list, Field count, Field capacity) {
        auto& objects = at<gd::vector<GameObject*>>(m_layer, list);
        int const size = static_cast<int>(from.size());
        while (at<int>(m_layer, capacity) < size) {
            objects.push_back(nullptr);
            ++at<int>(m_layer, capacity);
        }
        std::copy(from.begin(), from.end(), objects.data());
        at<int>(m_layer, count) = size;
    }

    GJBaseGameLayer* m_layer = nullptr;
    int m_lastLinkedCount = 0;
    bool m_hasLinks = false;
    std::vector<GameObject*> m_linked, m_leavingLinked;
    void* m_sectionsEnd = nullptr;
    cocos2d::CCArray* m_uiObjects = nullptr;
    cocos2d::CCDictionary *m_movedObjects = nullptr, *m_noObjects = nullptr;
    Range m_old{}, m_new{};
    cocos2d::CCSize m_screen;
    float m_minX = 0, m_minY = 0, m_maxX = 0, m_maxY = 0;
    bool m_keepsObjects = false;
    int m_total = 0;
    std::vector<Chunk> m_chunks;
    std::vector<GameObject*> m_found, m_visible, m_leaving;
    alignas(64) std::atomic<int> m_next{0};
};

}  // namespace ruby
