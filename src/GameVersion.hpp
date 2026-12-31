#pragma once
// Everything about the game that differs between its versions. Each build of Ruby is for one of them, the one that the
// SDK is set to. What isn't in here has been compared and is the same in all: the fields of objects and sprites, and
// what the functions do that Ruby replaces.
#include <Geode/Geode.hpp>

#include <cstddef>
#include <cstdint>

namespace ruby {

/// Fields of GJBaseGameLayer and PlayLayer.
enum LayerField : std::size_t {
    kZoom = 0x1a8, kAngle = 0x324, kTotalTime = 0x3c8, kCameraX = 0x50c, kCameraY = 0x510,
#if GEODE_COMP_GD_VERSION == 22081
    kEffectManager = 0x950, kBatchNodes = 0x1028, kLoadingProgress = 0x31f4, kFlashNode = 0x31f8,
    kGroups = 0xe58, kLastLinked = 0xeb8, kLastLinkedCount = 0xed0, kLastLinkedCapacity = 0xed4, kDictionary = 0x1030,
    kLeft = 0x308c, kRight = 0x3090, kBottom = 0x3094, kTop = 0x3098, kIsEditor = 0x309c, kKeepObjects = 0x3180,
    kExtraWidth = 0x3208, kExtraHeight = 0x320c, kResetsObjects = 0x3224, kCameraWidth = 0x325c, kHalfCameraWidth = 0x3268,
    kObjects = 0x3280, kCount = 0x3298, kCapacity = 0x329c, kUiObjects = 0x3548, kSections = 0x3598, kSizes = 0x3640,
    kBlendingColors = 0x3930, kKeyColors = 0x3a18, kKeyOpacities = 0x3a30, kKeyPulses = 0x3a48,
#elif GEODE_COMP_GD_VERSION == 22090
    kEffectManager = 0x9a8, kBatchNodes = 0x1148, kLoadingProgress = 0x3324, kFlashNode = 0x3328,
    kGroups = 0xeb8, kLastLinked = 0xf18, kLastLinkedCount = 0xf30, kLastLinkedCapacity = 0xf34, kDictionary = 0x1150,
    kLeft = 0x31ac, kRight = 0x31b0, kBottom = 0x31b4, kTop = 0x31b8, kIsEditor = 0x31bc, kKeepObjects = 0x32a8,
    kExtraWidth = 0x3338, kExtraHeight = 0x333c, kResetsObjects = 0x335c, kCameraWidth = 0x339c, kHalfCameraWidth = 0x33a8,
    kObjects = 0x33c0, kCount = 0x33d8, kCapacity = 0x33dc, kUiObjects = 0x3688, kSections = 0x36d8, kSizes = 0x3780,
    kBlendingColors = 0x3bc8, kKeyColors = 0x3cb0, kKeyOpacities = 0x3cc8, kKeyPulses = 0x3ce0,
#elif GEODE_COMP_GD_VERSION == 22091
    kEffectManager = 0x968, kBatchNodes = 0x1108, kLoadingProgress = 0x32e4, kFlashNode = 0x32e8,
    kGroups = 0xe78, kLastLinked = 0xed8, kLastLinkedCount = 0xef0, kLastLinkedCapacity = 0xef4, kDictionary = 0x1110,
    kLeft = 0x316c, kRight = 0x3170, kBottom = 0x3174, kTop = 0x3178, kIsEditor = 0x317c, kKeepObjects = 0x3268,
    kExtraWidth = 0x32f8, kExtraHeight = 0x32fc, kResetsObjects = 0x331c, kCameraWidth = 0x335c, kHalfCameraWidth = 0x3368,
    kObjects = 0x3380, kCount = 0x3398, kCapacity = 0x339c, kUiObjects = 0x3648, kSections = 0x3698, kSizes = 0x3740,
    kBlendingColors = 0x3b88, kKeyColors = 0x3c70, kKeyOpacities = 0x3c88, kKeyPulses = 0x3ca0,
#else
#error "Ruby has no addresses for this version of Geometry Dash. See CONTRIBUTING.md."
#endif
};

#if GEODE_COMP_GD_VERSION == 22081
/// 2.209 gave CCNode two more virtual functions. All that come after them in a virtual table have moved by this much.
constexpr std::size_t kAddedSlots = 0;
/// When GeometryDash.exe was built, as its header says.
constexpr std::uint32_t kBuildTime = 1768959392;
#else
constexpr std::size_t kAddedSlots = 0x10;
constexpr std::uint32_t kBuildTime = GEODE_COMP_GD_VERSION == 22090 ? 1791899187 : 1792203143;
#endif

/// Functions and tables of GeometryDash.exe.
namespace address {
#if GEODE_COMP_GD_VERSION == 22081
constexpr std::uintptr_t
    kGameObjectTable = 0x5563b0,
    kColorForMode = 0x1a1f90, kGetActiveColorForMode = 0x1a20c0, kGroupOpacityMod = 0x19ccb0,
    kUpdateMainColor = 0x1a1f70, kUpdateSecondaryColor = 0x1a1f80, kSetObjectColor = 0x1a0a80, kSetChildColor = 0x1a0c60,
    kSetGlowColor = 0x1a0d70, kSetColorOfChildren = 0x1a0dc0, kSetOpacity = 0x198800, kSetGlowOpacity = 0x198aa0,
    kSetPosition = 0x197b60, kSetRScaleX = 0x198510, kSetRScaleY = 0x198550,
    kUpdateRotateAction = 0x1a7310, kUpdateSyncedAnimation = 0x1a7db0,
    kColorForGroupID = 0x261b10, kColorForPulseEffect = 0x261760, kOpacityModForGroup = 0x260b80, kTransformColor = 0x0652c0;
#elif GEODE_COMP_GD_VERSION == 22090
constexpr std::uintptr_t
    kGameObjectTable = 0x7502a8,
    kColorForMode = 0x29c8d0, kGetActiveColorForMode = 0x29ca00, kGroupOpacityMod = 0x2976c0,
    kUpdateMainColor = 0x29c8b0, kUpdateSecondaryColor = 0x29c8c0, kSetObjectColor = 0x29b370, kSetChildColor = 0x29b550,
    kSetGlowColor = 0x29b660, kSetColorOfChildren = 0x29b6b0, kSetOpacity = 0x293250, kSetGlowOpacity = 0x2934f0,
    kSetPosition = 0x2926a0, kSetRScaleX = 0x293080, kSetRScaleY = 0x2930c0,
    kUpdateRotateAction = 0x2a1c30, kUpdateSyncedAnimation = 0x2a2c90,
    kColorForGroupID = 0x369900, kColorForPulseEffect = 0x369560, kOpacityModForGroup = 0x368870, kTransformColor = 0x06f370,
    // The bindings don't have these two.
    kPreUpdateVisibility = 0x33c660, kUpdateEnterEffects = 0x3120c0;
#else
constexpr std::uintptr_t
    kGameObjectTable = 0x754668,
    kColorForMode = 0x29ef40, kGetActiveColorForMode = 0x29f070, kGroupOpacityMod = 0x299d30,
    kUpdateMainColor = 0x29ef20, kUpdateSecondaryColor = 0x29ef30, kSetObjectColor = 0x29d9e0, kSetChildColor = 0x29dbc0,
    kSetGlowColor = 0x29dcd0, kSetColorOfChildren = 0x29dd20, kSetOpacity = 0x2958c0, kSetGlowOpacity = 0x295b60,
    kSetPosition = 0x294d10, kSetRScaleX = 0x2956f0, kSetRScaleY = 0x295730,
    kUpdateRotateAction = 0x2a42a0, kUpdateSyncedAnimation = 0x2a50b0,
    kColorForGroupID = 0x36c350, kColorForPulseEffect = 0x36bfb0, kOpacityModForGroup = 0x36b2c0, kTransformColor = 0x06f4e0;
#endif
}  // namespace address

/// The same for libcocos2d.dll.
namespace engine {
#if GEODE_COMP_GD_VERSION == 22081
constexpr std::uintptr_t kSwapBuffers = 0xd3490;
constexpr std::size_t kUpdateQuadSize = 95;
constexpr std::uint8_t kUpdateQuadStart[] = {0x45, 0x8d, 0x48, 0x01, 0x41, 0x8b, 0xc0, 0x44, 0x3b, 0x49, 0x4c, 0x44, 0x0f, 0x46, 0x49, 0x4c};
#else
constexpr std::uintptr_t kSwapBuffers = GEODE_COMP_GD_VERSION == 22090 ? 0xd7c90 : 0xd7bf0;
constexpr std::size_t kUpdateQuadSize = 92;
constexpr std::uint8_t kUpdateQuadStart[] = {0x41, 0x8d, 0x40, 0x01, 0x3b, 0x41, 0x4c, 0x0f, 0x46, 0x41, 0x4c, 0x89, 0x41, 0x4c, 0x0f, 0x10};
#endif
}  // namespace engine

#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Winvalid-offsetof"
/// The mark of objects that are to be taken off the screen.
inline bool& shouldDeactivate(GameObject* object) {
#if GEODE_COMP_GD_VERSION == 22081
    static_assert(offsetof(GameObject, m_unk3ee) == 0x3ee);
    return object->m_unk3ee;
#else
    static_assert(offsetof(GameObject, m_shouldDeactivate) == 0x3ee);
    return object->m_shouldDeactivate;
#endif
}
#pragma clang diagnostic pop

#if GEODE_COMP_GD_VERSION >= 22091
namespace gd = std;  // Geode 6 has no containers of its own for the game any more
#endif

/// Whether this is the version of the game that this build is for. Geode mostly takes care of that, but Geode 5 loads mods
/// for 2.209 into every version after 2.2081.
inline bool isRightGame() {
    static bool const isRight = [] {
        auto const* const game = reinterpret_cast<char const*>(geode::base::get());
        auto const* const header = reinterpret_cast<IMAGE_NT_HEADERS const*>(game + reinterpret_cast<IMAGE_DOS_HEADER const*>(game)->e_lfanew);
        return header->FileHeader.TimeDateStamp == kBuildTime;
    }();
    return isRight;
}

}  // namespace ruby
