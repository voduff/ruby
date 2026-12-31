#pragma once
// Does the part of PlayLayer::updateVisibility() that most objects on screen need, on several threads: giving them their
// main and detail colour and their opacity, and putting them where triggers have moved them.
//
// Objects that need anything else stay with the game's own code: pulsing or glowing ones, animated ones that
// change their picture in this frame, objects that are still coming in, that have particles, or that have just come on screen. The game then goes through a list of only those.
//
// Objects with the same colour, HSV and groups share a key, and the game works out the colour of a key once per frame,
// with the first object that has it. Objects with the same key are not always the same in every detail, so it has to be
// that very object. Hence three steps: look at all objects (on all threads), work out the keys (on one), paint (on all).
//
// Everything that is read here belongs to the level and doesn't change meanwhile. Everything that is written belongs to
// one object and its sprites. (The atlas of a batch node is shared, see patchUpdateQuad() in EngineCheck.cpp.)
#include <Geode/Geode.hpp>

#include "../GameVersion.hpp"
#include "ThreadPool.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <vector>

namespace ruby {

// The conditions below were read from the game's machine code. If the bindings ever move a field, this must not compile.
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Winvalid-offsetof"
#define RUBY_AT(Class, field, offset) static_assert(offsetof(Class, field) == offset)
RUBY_AT(GameObject, m_activeMainColorID, 0x294);
RUBY_AT(GameObject, m_activeDetailColorID, 0x298);
RUBY_AT(GameObject, m_isActivated, 0x305);
RUBY_AT(GameObject, m_fadeMargin, 0x354);
RUBY_AT(GameObject, m_hasAnimatedChild, 0x37f);
RUBY_AT(GameObject, m_colorSprite, 0x380);
RUBY_AT(GameObject, m_usesAudioScale, 0x3d0);
RUBY_AT(GameObject, m_hasNoAudioScale, 0x3d1);
RUBY_AT(GameObject, m_enterType, 0x3f8);
RUBY_AT(GameObject, m_exitType, 0x3fa);
RUBY_AT(GameObject, m_enterChannel, 0x3fc);
RUBY_AT(GameObject, m_unk3E8, 0x400);
RUBY_AT(GameObject, m_objectID, 0x40c);
RUBY_AT(GameObject, m_unk3F8, 0x410);
RUBY_AT(GameObject, m_intrinsicDontFade, 0x411);
RUBY_AT(GameObject, m_ignoreEnter, 0x412);
RUBY_AT(GameObject, m_ignoreFade, 0x413);
RUBY_AT(GameObject, m_isSolidColorBlock, 0x414);
RUBY_AT(GameObject, m_isInvisibleBlock, 0x438);
RUBY_AT(GameObject, m_customGlowColor, 0x439);
RUBY_AT(GameObject, m_baseColor, 0x450);
RUBY_AT(GameObject, m_detailColor, 0x458);
RUBY_AT(GameObject, m_baseOrDetailBlending, 0x460);
RUBY_AT(GameObject, m_groupCount, 0x498);
RUBY_AT(GameObject, m_opacityGroupCount, 0x4b8);
RUBY_AT(GameObject, m_mainActionSprite, 0x4f8);
RUBY_AT(GameObject, m_detailActionSprite, 0x500);
RUBY_AT(GameObject, m_mainColorKeyIndex, 0x530);
RUBY_AT(GameObject, m_detailColorKeyIndex, 0x534);
RUBY_AT(GJBaseGameLayer, m_gameState, 0x1a8);
RUBY_AT(GJBaseGameLayer, m_effectManager, kEffectManager);
RUBY_AT(GJBaseGameLayer, m_visibilityGroups, kGroups);
RUBY_AT(GJBaseGameLayer, m_batchNodes, kBatchNodes);
RUBY_AT(GJBaseGameLayer, m_loadingProgress, kLoadingProgress);
RUBY_AT(GJBaseGameLayer, m_flashNode, kFlashNode);
RUBY_AT(GJBaseGameLayer, m_resetActiveObjects, kResetsObjects);
RUBY_AT(GJBaseGameLayer, m_cameraWidth, kCameraWidth);
RUBY_AT(GJBaseGameLayer, m_halfCameraWidth, kHalfCameraWidth);
RUBY_AT(GJBaseGameLayer, m_activeObjects, kObjects);
RUBY_AT(GJBaseGameLayer, m_activeObjectsCount, kCount);
RUBY_AT(GJGameState, m_cameraPosition, 0x268);
RUBY_AT(GJGameState, m_levelFlipProgress, 0x274);
RUBY_AT(GJGameState, m_enterChannelMap, 0x480);
RUBY_AT(GJGameState, m_exitChannelMap, 0x498);
RUBY_AT(GJEffectManager, m_pulseEffectMap, 0x170);
RUBY_AT(GJEffectManager, m_colorActionSpriteVector, 0x2f8);
RUBY_AT(PlayLayer, m_blendingColors, kBlendingColors);
RUBY_AT(PlayLayer, m_keyColors, kKeyColors);
RUBY_AT(PlayLayer, m_keyOpacities, kKeyOpacities);
RUBY_AT(PlayLayer, m_keyPulses, kKeyPulses);
#undef RUBY_AT
#pragma clang diagnostic pop

class ObjectPainter {
public:
    struct Stats {
        int objects = 0, painted = 0;
    };

    static constexpr int kMinObjects = 384;
    static constexpr int kChunk = 48;
    static constexpr int kMaxThreads = 32;

    /// Classes for which the functions used here are GameObject's own. Provided by the mod.
    using IsPlainObject = bool (*)(GameObject* object);
    explicit ObjectPainter(IsPlainObject isPlain) : m_isPlain(isPlain) {}

    Stats const& stats() const { return m_stats; }

    /// Whether this frame has something going on that involves all objects, or that would change the level itself.
    static bool canPaint(PlayLayer* layer) {
        auto& state = layer->m_gameState;
        if (layer->m_activeObjectsCount < kMinObjects || layer->m_resetActiveObjects || !layer->m_blendingColors.empty()) return false;
        if (state.m_levelFlipProgress != 0.0f && state.m_levelFlipProgress != 1.0f) return false;
        // A pulse can refer to a colour that nothing has used so far. The game then creates it on the way.
        auto* effects = layer->m_effectManager;
        for (auto const& [group, pulses] : effects->m_pulseEffectMap) {
            for (auto const& pulse : pulses) {
                int const color = std::clamp(pulse.m_colorIndex, 0, kMaxColor);
                if (color == 0 || color == kBlack || color == kWhite) continue;
                if (static_cast<std::size_t>(color) >= effects->m_colorActionSpriteVector.size() || !effects->m_colorActionSpriteVector[color]) return false;
            }
        }
        return true;
    }

    /// Paints what it can. The layer's list then only has the others, until restore().
    void run(PlayLayer* layer, float deltaTime, ThreadPool& pool) {
        m_layer = layer;
        m_deltaTime = deltaTime;
        m_time = static_cast<float>(at<double>(layer, kTotalTime));
        m_count = layer->m_activeObjectsCount;
        m_objects.assign(layer->m_activeObjects.data(), layer->m_activeObjects.data() + m_count);
        m_isPainted.assign(m_count, 0);
        m_opacity.resize(m_count);
        ++m_frame;
        std::fill(layer->m_keyPulses.m_bits.begin(), layer->m_keyPulses.m_bits.end(), 0u);

        m_next.store(0, std::memory_order_relaxed);
        pool.run([](void* self, int thread) { static_cast<ObjectPainter*>(self)->look(thread); }, this);
        mixKeys();
        m_next.store(0, std::memory_order_relaxed);
        pool.run([](void* self, int) { static_cast<ObjectPainter*>(self)->paint(); }, this);

        m_stats = {m_count, 0};
        for (int i = 0; i < m_count; ++i) m_stats.painted += m_isPainted[i];
    }

    void shortenList() {
        int count = 0;
        for (int i = 0; i < m_count; ++i) {
            if (!m_isPainted[i]) m_layer->m_activeObjects[count++] = m_objects[i];
        }
        m_layer->m_activeObjectsCount = count;
        // Before its loop, the game forgets which keys it has done: it sets everything from the beginning to the end of
        // this list to 0. The loop itself only uses the beginning. With an end that is the beginning, the keys stay.
        std::memcpy(&m_bitsEnd, bitsEnd(), sizeof m_bitsEnd);
        std::memcpy(bitsEnd(), bitsEnd() - sizeof(void*), sizeof(void*));
        m_isShortened = true;
    }

    void restoreList() {
        if (!m_isShortened) return;
        m_isShortened = false;
        std::copy(m_objects.begin(), m_objects.end(), m_layer->m_activeObjects.data());
        m_layer->m_activeObjectsCount = m_count;
        std::memcpy(bitsEnd(), &m_bitsEnd, sizeof m_bitsEnd);
    }

    std::vector<int> const& keys() const { return m_keys; }
    std::vector<GameObject*> const& objects() const { return m_objects; }
    bool isPainted(int index) const { return m_isPainted[index]; }

private:
    /// The second of the three pointers that a vector consists of.
    char* bitsEnd() const { return reinterpret_cast<char*>(&m_layer->m_keyPulses.m_bits) + sizeof(void*); }

    static constexpr int kMaxColor = 1101, kBlack = 1010, kWhite = 1011;
    static constexpr int kPlainBreakableBrick = 143;
    // Values of m_enterType, m_exitType and the enter channels.
    static constexpr int kNone = -1, kDefault = -2, kInstant = -14, kCustom = -15;
    static constexpr float kFadeWidth = 70.0f;

    /// Fields of EnhancedGameObject.
    enum Field : std::size_t {
        kStartTime = 0x558, kPause = 0x55c, kPauseStart = 0x560, kPauseTotal = 0x564, kHasPauses = 0x570,
        kIsSpecial = 0x572, kFrameTime = 0x574, kFrames = 0x578, kSpeed = 0x594, kUsesSpeed = 0x598, kNeedsTrigger = 0x599,
        kSingleFrame = 0x59c, kIsOffset = 0x5a0, kIsTriggered = 0x5a1, kFrame = 0x5a8,
    };
    static constexpr std::size_t kSyncedSlot = 0x690 + kAddedSlots;  // of updateSyncedAnimation() in the virtual table

    template <class Type>
    static Type const& at(void const* object, std::size_t offset) { return *reinterpret_cast<Type const*>(static_cast<char const*>(object) + offset); }

    /// Whether EnhancedGameObject::updateSyncedAnimation() is going to return without having changed anything. At high
    /// frame rates it mostly does, as an animation shows the same picture for several frames.
    bool keepsPicture(GameObject* object) const {
        if (at<std::uintptr_t>(at<void*>(object, 0), kSyncedSlot) != geode::base::get() + address::kUpdateSyncedAnimation) return false;
        bool const needsTrigger = at<bool>(object, kNeedsTrigger), hasPauses = at<bool>(object, kHasPauses);
        float const start = at<float>(object, kStartTime);
        if (needsTrigger && !at<bool>(object, kIsTriggered)) return true;
        if (needsTrigger && start == 0.0f) return false;
        float time = m_time + start;
        bool isPausing = false;
        if (hasPauses) {
            time = time + at<float>(object, kPauseTotal);
            float const pause = at<float>(object, kPause);
            if (pause > 0.0f) {
                if (!(time - (pause + at<float>(object, kPauseStart)) < 0.0f)) return false;
                isPausing = true;
            }
        }
        int const frames = at<short>(object, kFrames) + (hasPauses || needsTrigger ? 1 : 0);
        if (frames <= 0) return false;
        int frame = static_cast<int>(std::max(0.0f, floorf(time / at<float>(object, kFrameTime))));
        if (int const single = at<int>(object, kSingleFrame); single > 0) {
            if (at<bool>(object, kIsOffset)) {
                frame += single;
            } else if (!needsTrigger) {
                frame = single - 1;
            }
        }
        frame = frame % frames + 1;
        if (at<bool>(object, kUsesSpeed) && at<float>(object, kSpeed) < 0.0f) frame = frames - frame + 1;
        int const current = at<int>(object, kFrame);
        if ((frame == current || isPausing) && !at<bool>(object, kIsSpecial)) return true;
        // Invisible ones don't change their picture either.
        return !object->m_blackChildOpacityLocked && object->_realOpacity == 0 &&
            (!object->m_colorSprite || object->m_colorSprite->getOpacity() == 0) && !object->m_isDisabled2 && current > 0;
    }

    static constexpr int kLighter = 1012;  // a detail colour that depends on the object's main colour

    /// Where a key turns up first: twice the object's index, plus one for the detail colour.
    struct KeyUse {
        std::uint32_t frame = 0;
        int first = 0;
    };
    struct alignas(64) Thread {
        std::vector<KeyUse> uses;
        std::vector<int> keys;
    };

    void look(int thread) {
        auto& [uses, keys] = m_threads[thread];
        std::size_t const keyCount = m_layer->m_keyColors.size();
        if (uses.size() < keyCount) uses.resize(keyCount);
        // A thread can come back to a job that it has already left. It then finds nothing to do.
        if (m_threadFrame[thread] != m_frame) keys.clear();
        m_threadFrame[thread] = m_frame;
        auto const use = [&](int key, int order) {
            if (key < 0 || static_cast<std::size_t>(key) >= keyCount || uses[key].frame == m_frame) return;
            uses[key] = {m_frame, order};
            keys.push_back(key);
        };
        for (int begin; (begin = m_next.fetch_add(kChunk, std::memory_order_relaxed)) < m_count;) {
            int const end = std::min(begin + kChunk, m_count);
            for (int i = begin; i < end; ++i) {
                if (i + 3 < end) prefetch(m_objects[i + 3]);
                GameObject* const object = m_objects[i];
                if (object->m_mainColorKeyIndex > 0) {
                    use(object->m_mainColorKeyIndex, i * 2);
                    if (object->m_colorSprite) use(object->m_detailColorKeyIndex, i * 2 + 1);
                }
                m_isPainted[i] = canPaint(object, m_opacity[i]);
            }
        }
    }

    void mixKeys() {
        std::size_t const keyCount = m_layer->m_keyColors.size();
        if (m_uses.size() < keyCount) m_uses.resize(keyCount);
        m_isMixed.assign(keyCount, 0);
        m_keys.clear();
        for (int thread = 0; thread <= kMaxThreads; ++thread) {
            if (m_threadFrame[thread] != m_frame) continue;
            for (int key : m_threads[thread].keys) {
                int const first = m_threads[thread].uses[key].first;
                if (m_uses[key].frame != m_frame) {
                    m_uses[key] = {m_frame, first};
                    m_keys.push_back(key);
                } else {
                    m_uses[key].first = std::min(m_uses[key].first, first);
                }
            }
        }
        std::sort(m_keys.begin(), m_keys.end(), [this](int a, int b) { return m_uses[a].first < m_uses[b].first; });
        for (int key : m_keys) {
            GameObject* const object = m_objects[m_uses[key].first / 2];
            bool const isMain = m_uses[key].first % 2 == 0;
            // This one needs the object's main colour, which it may not have yet. The game does the objects with it.
            if (!isMain && object->m_activeDetailColorID == kLighter) continue;
            m_layer->m_keyColors[key] = object->colorForMode(isMain ? object->m_activeMainColorID : object->m_activeDetailColorID, isMain);
            m_layer->m_keyOpacities[key] = opacityOf(object, isMain);
            m_layer->m_keyPulses.m_bits[key >> 5] |= 1u << (key & 31);  // done for this frame, for the game too
            m_isMixed[key] = 1;
        }
    }

    void paint() {
        for (int begin; (begin = m_next.fetch_add(kChunk, std::memory_order_relaxed)) < m_count;) {
            int const end = std::min(begin + kChunk, m_count);
            for (int i = begin; i < end; ++i) {
                if (i + 3 < end && m_isPainted[i + 3]) prefetch(m_objects[i + 3]);
                if (m_isPainted[i]) m_isPainted[i] = paint(m_objects[i], m_opacity[i]);
            }
        }
    }

    static void prefetch(void const* object) {
        for (int offset : {0, 0x140, 0x200, 0x280, 0x300, 0x340, 0x380, 0x3c0, 0x400, 0x440, 0x480, 0x4c0, 0x500}) {
            _mm_prefetch(static_cast<char const*>(object) + offset, _MM_HINT_T0);
        }
    }

    static float opacityOf(GameObject* object, bool isMain) {
        float result = 1.0f;
        if ((isMain ? object->m_activeMainColorID : object->m_activeDetailColorID) > 0) {
            auto const opacity = static_cast<std::uint8_t>(static_cast<int>((isMain ? object->m_mainActionSprite : object->m_detailActionSprite)->m_opacity));
            if (opacity < 250) result = static_cast<float>(opacity) * 0.004f;
        }
        if (object->m_opacityGroupCount > 0) result = result * object->groupOpacityMod();
        return result;
    }

    /// Only looks at the object.
    bool canPaint(GameObject* object, std::uint8_t& opacity) const {
        if (!object->m_isActivated || !m_isPlain(object) || object->m_particle) return false;
        if (object->m_hasAnimatedChild || object->m_unk3F8 || object->m_customGlowColor || object->m_isInvisibleBlock) return false;
        if (object->m_usesAudioScale && !object->m_hasNoAudioScale) return false;
        if (object->m_objectID == kPlainBreakableBrick || object->m_objectType == GameObjectType::Collectible) return false;
        if (object->getHasSyncedAnimation() && !keepsPicture(object)) return false;

        auto& state = m_layer->m_gameState;
        float const cameraX = state.m_cameraPosition.x, cameraWidth = m_layer->m_cameraWidth;
        float const x = static_cast<float>(object->m_positionX);
        bool const isRight = object->m_enterType != kNone || (object->m_exitType == kNone && x > m_layer->m_halfCameraWidth + cameraX);
        int const storedType = isRight ? object->m_enterType : object->m_exitType;
        int currentType = storedType;
        int enterType = (isRight ? state.m_enterChannelMap : state.m_exitChannelMap)[object->m_enterChannel];
        if (object->m_isUIObject) currentType = enterType = kInstant;
        if (enterType == kCustom) return false;

        // Whether applyEnterEffect() would find that the object has arrived.
        if (storedType != kNone && !(enterType == kInstant && storedType != kInstant)) return false;
        float const entered = isRight ? cameraWidth + cameraX - x : x - cameraX;
        if (!object->m_ignoreEnter && cocos2d::clampf(entered / kFadeWidth, 0.0f, 1.0f) != 1.0f) return false;

        opacity = 255;
        bool const neverFades = object->m_ignoreFade || enterType == kInstant ||
            (object->m_intrinsicDontFade && !(object->m_isSolidColorBlock && object->m_baseOrDetailBlending) &&
             (currentType == kNone || currentType == kDefault) && enterType == kDefault);
        if (!neverFades) {
            float const distance = isRight ? cameraX + cameraWidth - (x - object->m_fadeMargin) : x + object->m_fadeMargin - cameraX;
            opacity = static_cast<std::uint8_t>(static_cast<int>(cocos2d::clampf(distance / kFadeWidth, 0.0f, 1.0f) * 255.0f));
        }
        return true;
    }

    bool hasMixed(int key) const { return key >= 0 && static_cast<std::size_t>(key) < m_isMixed.size() && m_isMixed[key]; }

    /// Does what the game does, in its order. Either everything or nothing.
    bool paint(GameObject* object, std::uint8_t opacity) const {
        int const mainKey = object->m_mainColorKeyIndex, detailKey = object->m_detailColorKeyIndex;
        if (mainKey > 0) {
            if (!hasMixed(mainKey) || (object->m_colorSprite && !hasMixed(detailKey))) return false;
            object->updateMainColor(m_layer->m_keyColors[mainKey]);
            object->m_baseColor->m_opacity = m_layer->m_keyOpacities[mainKey];
            if (object->m_colorSprite) {
                object->updateSecondaryColor(m_layer->m_keyColors[detailKey]);
                object->m_detailColor->m_opacity = m_layer->m_keyOpacities[detailKey];
            }
        } else {
            object->updateMainColor(object->colorForMode(object->m_activeMainColorID, true));
            object->m_baseColor->m_opacity = opacityOf(object, true);
            if (object->m_colorSprite && (object->m_activeDetailColorID != 0 || object->m_groupCount != 0)) {
                object->updateSecondaryColor(object->colorForMode(object->m_activeDetailColorID, false));
                object->m_detailColor->m_opacity = opacityOf(object, false);
            }
        }
        shouldDeactivate(object) = false;  // "deactivate"; all that activateObject() does with an active object
        if (object->getHasRotateAction()) static_cast<EnhancedGameObject*>(object)->updateRotateAction(m_deltaTime);
        object->setOpacity(opacity);

        // applyEnterEffect() for an object that has arrived.
        cocos2d::CCPoint const home(static_cast<float>(object->m_positionX), static_cast<float>(object->m_positionY));
        if (object->m_obPosition.x != home.x || object->m_obPosition.y != home.y) object->setPosition(home);
        if (object->m_unk3E8) {
            object->m_unk3E8 = false;
            if (!object->m_usesAudioScale || object->m_hasNoAudioScale) {
                object->setRScaleX(1.0f);
                object->setRScaleY(1.0f);
            }
        }
        return true;
    }

    IsPlainObject m_isPlain;
    PlayLayer* m_layer = nullptr;
    float m_deltaTime = 0, m_time = 0;
    void* m_bitsEnd = nullptr;
    std::vector<GameObject*> m_objects;
    std::vector<std::uint8_t> m_isPainted, m_opacity, m_isMixed;
    std::vector<KeyUse> m_uses;
    std::vector<int> m_keys;
    std::uint32_t m_threadFrame[kMaxThreads + 1] = {};
    Thread m_threads[kMaxThreads + 1];
    alignas(64) std::atomic<int> m_next{0};
    alignas(64) int m_count = 0;
    std::uint32_t m_frame = 0;
    bool m_isShortened = false;
    Stats m_stats;
};

}  // namespace ruby
