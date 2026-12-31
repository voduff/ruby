#include "EngineCheck.hpp"

#include <array>
#include <atomic>
#include <cstdint>
#include <cstring>

using namespace geode::prelude;

namespace ruby {

namespace {

// Slots of CCSprite's virtual table in libcocos2d.dll 2.2081, in bytes.
struct VirtualFunction {
    std::size_t slot;
    char const* symbol;
};
constexpr VirtualFunction kSpriteFunctions[] = {
    {0x240, "?sortAllChildren@CCSprite@cocos2d@@UEAAXXZ"},
    {0x300, "?updateTransform@CCSprite@cocos2d@@UEAAXXZ"},
    {0x308, "?nodeToParentTransform@CCNode@cocos2d@@UEAA?BUCCAffineTransform@2@XZ"},
    {0x400, "?isDirty@CCSprite@cocos2d@@UEAA_NXZ"},
    {0x408, "?setDirty@CCSprite@cocos2d@@UEAAX_N@Z"},
};

// More functions that run on the threads, without going through a virtual table.
constexpr char const* kOtherFunctions[] = {
    "?updateTransform@CCNode@cocos2d@@UEAAXXZ",
    "?updateQuad@CCTextureAtlas@cocos2d@@QEAAXPEAU_ccV3F_C4B_T2F_Quad@2@I@Z",
    "?CCAffineTransformConcat@cocos2d@@YA?AUCCAffineTransform@1@AEBU21@0@Z",
    "?sortAllChildren@CCSpriteBatchNode@cocos2d@@UEAAXXZ",
    "?sortAllChildrenNoIndex@CCNode@cocos2d@@QEAAXXZ",
    "?sortAllChildrenWithIndex@CCNode@cocos2d@@QEAAXXZ",
    "?setAtlasIndex@CCSprite@cocos2d@@QEAAXI@Z",
};

std::uint8_t const* exported(char const* symbol) {
    static HMODULE const engine = GetModuleHandleA("libcocos2d.dll");
    return reinterpret_cast<std::uint8_t const*>(GetProcAddress(engine, symbol));
}

/// The game's own classes point at small stubs, `jmp [address in the engine]`, for functions that they inherit.
std::uint8_t const* followStub(std::uint8_t const* code) {
    if (code[0] == 0xFF && code[1] == 0x25) {
        std::int32_t offset;
        std::memcpy(&offset, code + 2, sizeof offset);
        std::uint8_t const* target;
        std::memcpy(&target, code + 6 + offset, sizeof target);
        return target;
    }
    return code;
}

/// Hooks replace the first instruction by a jump out of the module. Some functions are only a jump to begin with, but
/// those lead to another function of the same module.
bool isHooked(std::uint8_t const* code, char const* module = "libcocos2d.dll") {
    auto const* const begin = reinterpret_cast<std::uint8_t const*>(GetModuleHandleA(module));
    auto const* const header = reinterpret_cast<IMAGE_NT_HEADERS const*>(begin + reinterpret_cast<IMAGE_DOS_HEADER const*>(begin)->e_lfanew);
    auto const* const end = begin + header->OptionalHeader.SizeOfImage;
    for (int jumps = 0; jumps < 4; ++jumps) {
        if (code < begin || code >= end) return true;
        if (code[0] == 0xE9) {
            std::int32_t offset;
            std::memcpy(&offset, code + 1, sizeof offset);
            code += 5 + offset;
        } else if (code[0] == 0xEB) {
            code += 2 + static_cast<std::int8_t>(code[1]);
        } else if (code[0] == 0xFF && code[1] == 0x25) {
            code = followStub(code);
        } else {
            return false;
        }
    }
    return true;
}

// Slots of GameObject's virtual table (GeometryDash.exe 2.2081, at kGameObjectTable) that painting an object goes through.
constexpr std::uintptr_t kGameObjectTable = 0x5563b0;
constexpr std::size_t kGameObjectSlots[] = {0xb8, 0xc8, 0x1d0, 0x3a0, 0x3a8, 0x4a8, 0x4f8, 0x500, 0x530, 0x538, 0x588, 0x590, 0x5c8, 0x5d0, 0x5d8, 0x5e0};
constexpr std::size_t kColorTable = 0x140, kSetOpacitySlot = 0x28;  // the second table, of CCRGBAProtocol
constexpr std::uintptr_t kSetOpacity = 0x198800;

constexpr std::uintptr_t kGameFunctions[] = {
    0x1a1f90,  // GameObject::colorForMode
    0x1a20c0,  // GameObject::getActiveColorForMode
    0x19ccb0,  // GameObject::groupOpacityMod
    0x1a1f70,  // GameObject::updateMainColor
    0x1a1f80,  // GameObject::updateSecondaryColor
    0x1a0a80,  // GameObject::setObjectColor
    0x1a0c60,  // GameObject::setChildColor
    0x1a0d70,  // GameObject::setGlowColor
    0x1a0dc0,  // setChildColor of its sprites
    0x198800,  // GameObject::setOpacity
    0x198aa0,  // GameObject::setGlowOpacity
    0x197b60,  // GameObject::setPosition
    0x198510,  // GameObject::setRScaleX
    0x198550,  // GameObject::setRScaleY
    0x1a7310,  // EnhancedGameObject::updateRotateAction
    0x1a7db0,  // EnhancedGameObject::updateSyncedAnimation
    0x261b10,  // GJEffectManager::colorForGroupID
    0x261760,  // GJEffectManager::colorForPulseEffect
    0x260b80,  // GJEffectManager::opacityModForGroup
    0x0652c0,  // GameToolbox::transformColor
};
constexpr char const* kPaintFunctions[] = {
    "?setOpacity@CCSprite@cocos2d@@UEAAXE@Z",
    "?setOpacity@CCNodeRGBA@cocos2d@@UEAAXE@Z",
    "?setColor@CCSprite@cocos2d@@UEAAXAEBU_ccColor3B@2@@Z",
    "?updateColor@CCSprite@cocos2d@@IEAAXXZ",
    "?setRotation@CCSprite@cocos2d@@UEAAXM@Z",
    "?setRotation@CCNode@cocos2d@@UEAAXM@Z",
    "?setPosition@CCSprite@cocos2d@@UEAAXAEBVCCPoint@2@@Z",
    "?setPosition@CCNode@cocos2d@@UEAAXAEBVCCPoint@2@@Z",
};

bool inheritsEngine(std::uintptr_t table) {
    for (auto const& function : kSpriteFunctions) {
        std::uint8_t const* code;
        std::memcpy(&code, reinterpret_cast<void const*>(table + function.slot), sizeof code);
        if (followStub(code) != exported(function.symbol)) return false;
    }
    return true;
}

}  // namespace

bool isEngineUntouched() {
    auto const check = [](char const* symbol) {
        auto const* code = exported(symbol);
        if (!code) {
            log::warn("not found in the engine: {}", symbol);
            return false;
        }
        if (isHooked(code)) {
            log::warn("another mod changes {}, so Ruby stays off", symbol);
            return false;
        }
        return true;
    };
    for (auto const& function : kSpriteFunctions) {
        if (!check(function.symbol)) return false;
    }
    for (auto const* symbol : kOtherFunctions) {
        if (!check(symbol)) return false;
    }
    return true;
}

namespace {

/// A level has a few dozen classes. The answer for each is kept in a table without locks: an entry is the address of the
/// class's virtual table, with the answer in its lowest bit.
using KnownClasses = std::array<std::atomic<std::uintptr_t>, 1024>;

template <class Check>
bool lookUpClass(KnownClasses& known, void const* object, Check check) {
    std::uintptr_t table;
    std::memcpy(&table, object, sizeof table);
    std::size_t index = (table >> 3) * 0x9E3779B97F4A7C15ull >> 54;
    for (std::size_t tries = 0; tries < known.size(); ++tries, index = (index + 1) % known.size()) {
        std::uintptr_t entry = known[index].load(std::memory_order_acquire);
        if (entry == 0) {
            std::uintptr_t const answer = table | static_cast<std::uintptr_t>(check(table));
            if (known[index].compare_exchange_strong(entry, answer, std::memory_order_acq_rel)) return answer & 1;
        }
        if ((entry & ~std::uintptr_t{1}) == table) return entry & 1;
    }
    return false;
}

}  // namespace

bool isPlainSprite(CCSprite* sprite) {
    static KnownClasses known{};
    return lookUpClass(known, sprite, inheritsEngine);
}

bool isPlainObject(GameObject* object) {
    static KnownClasses known{};
    return lookUpClass(known, object, [object](std::uintptr_t table) {
        std::uintptr_t const expected = base::get() + kGameObjectTable;
        for (std::size_t slot : kGameObjectSlots) {
            if (std::memcmp(reinterpret_cast<void const*>(table + slot), reinterpret_cast<void const*>(expected + slot), sizeof(void*)) != 0) return false;
        }
        std::uintptr_t colorTable, setOpacity;
        std::memcpy(&colorTable, reinterpret_cast<char const*>(object) + kColorTable, sizeof colorTable);
        std::memcpy(&setOpacity, reinterpret_cast<void const*>(colorTable + kSetOpacitySlot), sizeof setOpacity);
        return setOpacity == base::get() + kSetOpacity;
    });
}

bool isGameUntouched() {
    for (std::uintptr_t address : kGameFunctions) {
        if (isHooked(reinterpret_cast<std::uint8_t const*>(base::get() + address), nullptr)) {
            log::warn("another mod changes the game's function at {:#x}, so colours stay on one thread", address);
            return false;
        }
    }
    for (auto const* symbol : kPaintFunctions) {
        auto const* code = exported(symbol);
        if (!code || isHooked(code)) {
            log::warn("another mod changes {}, so colours stay on one thread", symbol);
            return false;
        }
    }
    return true;
}

bool patchUpdateQuad() {
    static constexpr std::uint8_t kOriginal[] = {0x45, 0x8d, 0x48, 0x01, 0x41, 0x8b, 0xc0, 0x44, 0x3b, 0x49, 0x4c, 0x44, 0x0f, 0x46, 0x49, 0x4c};
    // lea r9d, [r8+1]; if (r9d > totalQuads) totalQuads = r9d; copy the 96 bytes; if (!dirty) dirty = true; ret
    static constexpr std::uint8_t kPatched[] = {
        0x45, 0x8d, 0x48, 0x01, 0x44, 0x3b, 0x49, 0x4c, 0x76, 0x04, 0x44, 0x89, 0x49, 0x4c, 0x44, 0x89,
        0xc0, 0x4c, 0x8b, 0x49, 0x60, 0x48, 0x8d, 0x04, 0x40, 0x48, 0xc1, 0xe0, 0x05, 0x4c, 0x01, 0xc8,
        0x0f, 0x10, 0x02, 0x0f, 0x10, 0x4a, 0x10, 0x0f, 0x11, 0x00, 0x0f, 0x11, 0x48, 0x10, 0x0f, 0x10,
        0x42, 0x20, 0x0f, 0x10, 0x4a, 0x30, 0x0f, 0x11, 0x40, 0x20, 0x0f, 0x11, 0x48, 0x30, 0x0f, 0x10,
        0x42, 0x40, 0x0f, 0x10, 0x4a, 0x50, 0x0f, 0x11, 0x40, 0x40, 0x0f, 0x11, 0x48, 0x50, 0x80, 0x79,
        0x48, 0x00, 0x75, 0x04, 0xc6, 0x41, 0x48, 0x01, 0xc3,
    };
    static_assert(sizeof kPatched <= 95);  // the size of the original; another function follows
    auto* const code = const_cast<std::uint8_t*>(exported("?updateQuad@CCTextureAtlas@cocos2d@@QEAAXPEAU_ccV3F_C4B_T2F_Quad@2@I@Z"));
    if (!code || std::memcmp(code, kOriginal, sizeof kOriginal) != 0) {
        log::warn("updateQuad is not the function it should be, so colours stay on one thread");
        return false;
    }
    if (auto result = Mod::get()->patch(code, ByteVector(std::begin(kPatched), std::end(kPatched))); !result) {
        log::warn("could not patch updateQuad: {}", result.unwrapErr());
        return false;
    }
    return true;
}

bool canMoveObjects() {
    constexpr std::uintptr_t kUpdateObjectSection = 0x227f50;
    return !isHooked(reinterpret_cast<std::uint8_t const*>(base::get() + kUpdateObjectSection), nullptr);
}

void (*swapFunction())(void* window) {
    static auto* const function = [] {
        static constexpr std::uintptr_t kSwapBuffers = 0xd3490;
        static constexpr std::uint8_t kStart[] = {0x83, 0x3d}, kEnd[] = {0x48, 0xff, 0xa1, 0x50, 0x02, 0x00, 0x00};  // ends in jmp [window+0x250]
        auto* const code = reinterpret_cast<std::uint8_t const*>(GetModuleHandleA("libcocos2d.dll")) + kSwapBuffers;
        bool const isRight = std::memcmp(code, kStart, sizeof kStart) == 0 && std::memcmp(code + 0x2f, kEnd, sizeof kEnd) == 0;
        return isRight ? reinterpret_cast<void (*)(void*)>(const_cast<std::uint8_t*>(code)) : nullptr;
    }();
    return function;
}

}  // namespace ruby
