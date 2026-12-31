// Ruby: prepares the sprites of a level on several threads. See core/BatchPreparer.hpp for what is shared out and why
// the picture stays the same.
#include "EngineCheck.hpp"
#include "GameVersion.hpp"

#include <Geode/Geode.hpp>
#include <Geode/modify/CCEGLView.hpp>
#include <Geode/modify/CCScheduler.hpp>
#include <Geode/modify/CCSpriteBatchNode.hpp>
#include <Geode/modify/GJBaseGameLayer.hpp>
#include <Geode/modify/GJEffectManager.hpp>
#include <Geode/modify/PlayLayer.hpp>

#include "core/BatchPreparer.hpp"
#include "core/CacheGroup.hpp"
#include "core/ObjectPainter.hpp"
#include "core/SectionCuller.hpp"
#include "core/SwapThread.hpp"
#include "core/Timing.hpp"
#ifdef RUBY_VERIFY
#include "core/Verifier.hpp"
#endif

#include <algorithm>
#include <thread>
#include <unordered_map>

using namespace geode::prelude;

namespace {

class Renderer {
public:
    static Renderer& get() {
        static auto* renderer = new Renderer();  // never destroyed: its threads would have to end while the DLL unloads
        return *renderer;
    }

    void setEnabled(bool enabled) { m_isEnabled = enabled; }

    void setThreads(int threads) {
        m_threads = threads > 0 ? threads : automaticThreads();
        if (m_pool.size() > 0) m_pool.start(m_threads, &Renderer::stayTogether);
    }

    /// Keeps the calling thread on the processors that share the largest cache.
    static void stayTogether() {
        if (s_processors) SetThreadAffinityMask(GetCurrentThread(), s_processors);
    }

    /// Before the level is updated: the threads get ready while the game is still busy with physics. In a level with
    /// little on screen they have had nothing to do lately, and go on sleeping.
    void beginFrame() {
        if (m_isEnabled && m_busyFrames > 0 && m_pool.size() > 0) {
            --m_busyFrames;
            m_pool.wake();
        }
    }

    void beginLevel(CCArray* batchNodes, bool isFlashing) {
        m_isFlashing = isFlashing;
        ++m_frame;
        m_batchNodes = nullptr;
        if (!m_isEnabled || !batchNodes) return;
        check();
        if (m_isUsable) m_batchNodes = batchNodes;
    }

    /// Around PlayLayer::updateVisibility(). The game first collects the objects on screen and mixes the colours; from
    /// then on every object is looked at on its own.
    void beginVisibility(PlayLayer* layer, float deltaTime) {
        m_deltaTime = deltaTime;
        if (!m_isEnabled) return;
        check();
        if (m_canPaint) m_visibleLayer = layer;
    }
    /// Around preUpdateVisibility(), which finds out what is on screen.
    template <class Original>
    void cull(GJBaseGameLayer* layer, Original original) {
        if (!m_visibleLayer || m_visibleLayer != layer || !ruby::SectionCuller::canCull(layer)) return original();
#ifdef RUBY_VERIFY
        // Copying all objects takes long. In between, this is what a normal build does.
        if (++m_culledFrames % 8 == 0) return m_cullVerifier.run(layer, m_culler, m_pool, original);
#endif
        m_culler.before(layer);
        original();
        m_culler.after();
        RUBY_SINCE("1 game's view");
        m_culler.look(m_pool);
        RUBY_SINCE("2 cull");
        m_culler.apply();
        RUBY_SINCE("3 take out");
    }
    void beforeObjects() {
        if (!m_visibleLayer) return;
        PlayLayer* const layer = std::exchange(m_visibleLayer, nullptr);
        if (!ruby::ObjectPainter::canPaint(layer)) return;
        m_busyFrames = kStayAwake;
#ifdef RUBY_VERIFY
        m_paintVerifier.beforePainting(layer);
        m_painter.run(layer, m_deltaTime, m_pool);
        m_paintVerifier.afterPainting(m_painter);
#else
        RUBY_SINCE("4 mix colours");
        m_painter.run(layer, m_deltaTime, m_pool);
        m_painter.shortenList();
        RUBY_SINCE("5 paint");
#endif
    }
    void onObjectsDone() {
        RUBY_SINCE("6 game's objects");
        m_painter.restoreList();
#ifdef RUBY_VERIFY
        m_paintVerifier.compare(m_painter);
#endif
    }
    void endVisibility() {
        m_visibleLayer = nullptr;
        m_painter.restoreList();
    }

    void endLevel() {
        m_batchNodes = nullptr;
        m_preparer.finish();
#ifdef RUBY_VERIFY
        m_overlapVerifier.onEnd();
#endif
        ++m_frame;  // whatever is drawn from here on is not prepared
    }

    /// The level's layer still moves and flips objects at the start of its visit(). That is over when the first batch
    /// node is about to be drawn, and nothing changes them from there on.
    void beforeBatchNode() {
        if (!m_batchNodes) return;
        CCArray* const nodes = std::exchange(m_batchNodes, nullptr);
        m_preparer.clear();
        for (unsigned int i = 0; i < nodes->count(); ++i) {
            auto* node = static_cast<CCSpriteBatchNode*>(nodes->objectAtIndex(i));
            if (node->isVisible() && node->getTextureAtlas()->getTotalQuads() > 0) m_preparer.add(node, m_known[node].turn);
        }
        m_turn = 0;
#ifdef RUBY_VERIFY
        verify(nodes);
#else
        if (!m_preparer.isWorthwhile()) return;
        m_busyFrames = kStayAwake;
        RUBY_SINCE("8 before first node");
        m_preparer.begin(m_pool);
        // While the screen flashes, the layer draws in several passes and changes things in between.
        if (m_isFlashing) m_preparer.finish();
        RUBY_SINCE("9 start preparing");
#endif
        for (int i = 0; i < m_preparer.size(); ++i) {
            auto& known = m_known[m_preparer.node(i)];
            known.frame = m_frame;
            known.index = i;
        }
    }

    /// Makes sure that the node can be drawn, and returns whether its sprites are in place.
    bool finish(CCSpriteBatchNode* node) {
        auto const found = m_known.find(node);
        if (found == m_known.end() || found->second.frame != m_frame) return false;
        found->second.turn = ++m_turn;
        m_preparer.finish(found->second.index);
#ifdef RUBY_VERIFY
        m_overlapVerifier.onDraw(node);
#endif
        return true;
    }
    bool isPrepared(CCSpriteBatchNode* node) const {
        auto const found = m_known.find(node);
        return found != m_known.end() && found->second.frame == m_frame;
    }

    /// Whether this frame can be handed over by another thread. With vertical sync, waiting is the point: going on early
    /// would mean to read the player's input early, too.
    bool canSwapAside() const {
        return m_isEnabled && m_canSwapAside && m_busyFrames > 0 && !CCApplication::get()->getVerticalSyncEnabled() && !CCDirector::get()->isPaused();
    }
    ruby::SwapThread& swapThread() { return m_swapThread; }

    void forgetLevel() { m_known.clear(); }

private:
    static constexpr int kStayAwake = 10;  // frames

    void check() {
        // Not at startup: all mods have placed their hooks by the time there is a level.
        if (std::exchange(m_isChecked, true)) return;
        m_isUsable = ruby::isEngineUntouched();
        if (!m_isUsable) return;
        m_canPaint = ruby::isGameUntouched() && ruby::patchUpdateQuad();
        m_canSwapAside = ruby::swapFunction() != nullptr;
        if (Mod::get()->getSettingValue<bool>("one-cache")) s_processors = ruby::largestCacheGroup();
        if (s_processors) {
            stayTogether();
            m_threads = std::min(m_threads, std::max(1, ruby::countProcessors(s_processors) - 2));
            log::info("staying on the {} processors that share the largest cache", ruby::countProcessors(s_processors));
        }
        m_pool.start(m_threads, &Renderer::stayTogether);
        log::info("using {} extra threads for {}", m_threads, m_canPaint ? "sprites and colours" : "sprites");
    }

    static int automaticThreads() {
        // Half of the logical processors are usually the real cores. Measured on a 7950X3D: three helpers are slower than
        // five, seven are no faster, and eleven get in each other's way.
        int const cores = static_cast<int>(std::thread::hardware_concurrency()) / 2;
        return std::clamp(cores - 1, 1, 5);
    }

#ifdef RUBY_VERIFY
    void verify(CCArray* nodes) {
        std::vector<CCSpriteBatchNode*> drawn;
        for (unsigned int i = 0; i < nodes->count(); ++i) {
            auto* node = static_cast<CCSpriteBatchNode*>(nodes->objectAtIndex(i));
            if (node->isVisible() && node->getTextureAtlas()->getTotalQuads() > 0) drawn.push_back(node);
        }
        // Every other time with the overlap of a normal build.
        if (++m_verifiedFrames % 2 == 0) return m_overlapVerifier.begin(m_preparer, m_pool, drawn);
        m_verifier.run(m_preparer, m_pool, drawn);
        auto const& r = m_verifier.result();
        if (r.frames % 250 != 0) return;
        log::info("verify: {} frames, {} sprites, {} moved, {} nodes sorted | different: {} sprites, {} vertex arrays, {} orders, {} atlases | {} left to the engine, {} empty slots",
            r.frames, r.sprites, r.dirtySprites, r.sortedNodes, r.differentSprites, r.differentQuads, r.differentOrders, r.differentAtlases, m_preparer.stats().leftovers, r.emptySlots);
        auto const& o = m_overlapVerifier.result();
        log::info("verify overlap: {} frames, {} draws | different: {} draws, {} regions afterwards", o.frames, o.draws, o.differentDraws, o.differentRegions);
        auto const& c = m_cullVerifier.result();
        log::info("verify culling: {} frames, {} visible, {} of them linked, {} leaving | different: {} lists, {} marks, {} active, {} bounds", c.frames, c.visible, c.linked, c.leaving, c.lists, c.marks, c.active, c.bounds);
        auto const& p = m_paintVerifier.result();
        log::info("verify colours: {} frames, {} objects, {} painted by Ruby | different: {} objects, {} sprites, {} colours, {} vertices, {} keys",
            p.frames, p.objects, p.painted, p.differentObjects, p.differentSprites, p.differentColors, p.differentQuads, p.differentKeys);
    }
    ruby::Verifier m_verifier;
    ruby::OverlapVerifier m_overlapVerifier;
    int m_verifiedFrames = 0;
    ruby::PaintVerifier m_paintVerifier;
    ruby::CullVerifier m_cullVerifier;
    int m_culledFrames = 0;
#endif

    static inline KAFFINITY s_processors = 0;
    ruby::ThreadPool m_pool;
    ruby::SwapThread m_swapThread;
    ruby::BatchPreparer m_preparer{&ruby::isPlainSprite};
    ruby::ObjectPainter m_painter{&ruby::isPlainObject};
    ruby::SectionCuller m_culler;
    PlayLayer* m_visibleLayer = nullptr;
    struct Known {
        std::uint64_t frame = 0;  // in which it was prepared last
        int index = 0, turn = 0;
    };
    std::unordered_map<CCSpriteBatchNode*, Known> m_known;
    int m_turn = 0;
    bool m_isFlashing = false;
    float m_deltaTime = 0;
    CCArray* m_batchNodes = nullptr;
    std::uint64_t m_frame = 0;
    int m_busyFrames = 0;
    int m_threads = automaticThreads();
    bool m_isEnabled = true, m_isChecked = false, m_isUsable = false, m_canPaint = false, m_canSwapAside = false;
};

/// In another version of the game, the functions are elsewhere, and a hook would destroy something.
void keepOutOfWrongGame(auto& modify) {
    if (ruby::isRightGame()) return;
    for (auto& [name, hook] : modify.m_hooks) hook->setAutoEnable(false);
}

#if GEODE_COMP_GD_VERSION == 22090
// The two hooks at the end of this file that need an address which the bindings for 2.209 don't have. Geode finds its way
// from the original address to the game's function.
template <std::uintptr_t Address>
void callGame(GJBaseGameLayer* layer, float dt) { reinterpret_cast<void (*)(GJBaseGameLayer*, float)>(base::get() + Address)(layer, dt); }

void preUpdateVisibility(GJBaseGameLayer* layer, float dt) {
    Renderer::get().cull(layer, [&] { callGame<ruby::address::kPreUpdateVisibility>(layer, dt); });
}
void updateEnterEffects(GJBaseGameLayer* layer, float dt) {
    Renderer::get().onObjectsDone();
    callGame<ruby::address::kUpdateEnterEffects>(layer, dt);
}

void placeMissingHooks() {
    auto const place = [](std::uintptr_t address, auto function, char const* name) {
        if (auto result = Mod::get()->hook(reinterpret_cast<void*>(base::get() + address), function, name); !result) log::error("could not hook {}: {}", name, result.unwrapErr());
    };
    place(ruby::address::kPreUpdateVisibility, &preUpdateVisibility, "GJBaseGameLayer::preUpdateVisibility");
    place(ruby::address::kUpdateEnterEffects, &updateEnterEffects, "GJBaseGameLayer::updateEnterEffects");
}
#endif

}  // namespace

$on_mod(Loaded) {
    if (!ruby::isRightGame()) return log::error("this is not Ruby for this version of the game, so it does nothing");
#if GEODE_COMP_GD_VERSION == 22090
    placeMissingHooks();
#endif
    auto& renderer = Renderer::get();
    renderer.setEnabled(Mod::get()->getSettingValue<bool>("enabled"));
    renderer.setThreads(static_cast<int>(Mod::get()->getSettingValue<int64_t>("threads")));
    listenForSettingChanges<bool>("enabled", [](bool enabled) { Renderer::get().setEnabled(enabled); });
    listenForSettingChanges<int64_t>("threads", [](int64_t threads) { Renderer::get().setThreads(static_cast<int>(threads)); });
}

class $modify(GJBaseGameLayer) {
    static void onModify(auto& self) { keepOutOfWrongGame(self); }

    void update(float dt) {
        Renderer::get().beginFrame();
        GJBaseGameLayer::update(dt);
    }

    void visit() {
        auto& renderer = Renderer::get();
        RUBY_MARK();
        renderer.beginLevel(m_loadingProgress < 1.0f ? nullptr : m_batchNodes, m_flashNode && m_flashNode->isVisible());
        GJBaseGameLayer::visit();
        renderer.endLevel();
        RUBY_SINCE("a draw");
        RUBY_FRAME();
    }
};

class $modify(PlayLayer) {
    static void onModify(auto& self) { keepOutOfWrongGame(self); }

    void updateVisibility(float dt) {
        auto& renderer = Renderer::get();
        renderer.beginVisibility(this, dt);
        RUBY_MARK();
        PlayLayer::updateVisibility(dt);
        RUBY_SINCE("7 enter and area effects");
        renderer.endVisibility();
    }

    void onExit() {
        PlayLayer::onExit();
        Renderer::get().forgetLevel();
    }
};

// What updateVisibility() calls on its way: calculateLightBGColor() when it has collected the objects on screen and mixed
// the colours, and updateEnterEffects() right after its loop over all these objects.
class $modify(GJEffectManager) {
    static void onModify(auto& self) { keepOutOfWrongGame(self); }

    void calculateLightBGColor(ccColor3B color) {
        GJEffectManager::calculateLightBGColor(color);
        Renderer::get().beforeObjects();
    }
};

#if GEODE_COMP_GD_VERSION != 22090
class $modify(GJBaseGameLayer) {
    static void onModify(auto& self) { keepOutOfWrongGame(self); }

    void preUpdateVisibility(float dt) {
        Renderer::get().cull(this, [&] { GJBaseGameLayer::preUpdateVisibility(dt); });
    }

    void updateEnterEffects(float dt) {
        Renderer::get().onObjectsDone();
        GJBaseGameLayer::updateEnterEffects(dt);
    }
};
#endif

class $modify(CCSpriteBatchNode) {
    static void onModify(auto& self) {
        keepOutOfWrongGame(self);
        // Right around the engine's own function, so that hooks of other mods see everything as usual.
        (void)self.setHookPriority("cocos2d::CCSpriteBatchNode::draw", Priority::VeryLate);
    }

    void visit() {
        auto& renderer = Renderer::get();
        renderer.beforeBatchNode();
        renderer.finish(this);
        CCSpriteBatchNode::visit();
    }

    void draw() {
        if (!Renderer::get().isPrepared(this)) return CCSpriteBatchNode::draw();
        // All that the engine does with the children here is to place them, and that is done.
        CCArray* const children = std::exchange(m_pChildren, nullptr);
        CCSpriteBatchNode::draw();
        m_pChildren = children;
    }
};

class $modify(CCEGLView) {
    static void onModify(auto& self) {
        keepOutOfWrongGame(self);
        // The last one, when all that other mods draw on top is there.
        (void)self.setHookPriority("cocos2d::CCEGLView::swapBuffers", Priority::VeryLate);
    }

    void swapBuffers() {
        auto& renderer = Renderer::get();
        renderer.swapThread().wait();
        auto* const window = getWindow();
        if (!window || !renderer.canSwapAside()) return CCEGLView::swapBuffers();
        glFlush();  // so that the other thread finds everything drawn
        renderer.swapThread().begin(ruby::swapFunction(), window, &Renderer::stayTogether);
    }

    void toggleFullScreen(bool fullscreen, bool borderless, bool fix) {
        Renderer::get().swapThread().wait();
        CCEGLView::toggleFullScreen(fullscreen, borderless, fix);
    }

    void end() {
        Renderer::get().swapThread().wait();
        CCEGLView::end();
    }
};

// The director updates everything first, and only then clears the screen and draws.
class $modify(CCScheduler) {
    static void onModify(auto& self) {
        keepOutOfWrongGame(self);
        (void)self.setHookPriority("cocos2d::CCScheduler::update", Priority::VeryLate);
    }

    void update(float dt) {
        CCScheduler::update(dt);
        Renderer::get().swapThread().wait();
    }
};
