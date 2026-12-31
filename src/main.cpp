// Ruby: prepares the sprites of a level on several threads. See core/BatchPreparer.hpp for what is shared out and why
// the picture stays the same.
#include "EngineCheck.hpp"

#include <Geode/Geode.hpp>
#include <Geode/modify/CCSpriteBatchNode.hpp>
#include <Geode/modify/GJBaseGameLayer.hpp>
#include <Geode/modify/GJEffectManager.hpp>
#include <Geode/modify/PlayLayer.hpp>

#include "core/BatchPreparer.hpp"
#include "core/ObjectPainter.hpp"
#include "core/SectionCuller.hpp"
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
        if (m_pool.size() > 0) m_pool.start(m_threads);
    }

    /// Before the level is updated: the threads get ready while the game is still busy with physics. In a level with
    /// little on screen they have had nothing to do lately, and go on sleeping.
    void beginFrame() {
        if (m_isEnabled && m_busyFrames > 0 && m_pool.size() > 0) {
            --m_busyFrames;
            m_pool.wake();
        }
    }

    void beginLevel(CCArray* batchNodes) {
        ++m_frame;
        m_batchNodes = nullptr;
        if (!m_isEnabled || !batchNodes) return;
        check();
        if (m_isUsable) m_batchNodes = batchNodes;
    }

    /// Around PlayLayer::updateVisibility(). The game first collects the objects on screen and mixes the colours; from
    /// then on every object is looked at on its own.
    void beginVisibility(PlayLayer* layer) {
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
        m_culler.look(m_pool);
        m_culler.apply();
    }
    void beforeObjects() {
        if (!m_visibleLayer) return;
        PlayLayer* const layer = std::exchange(m_visibleLayer, nullptr);
        if (!ruby::ObjectPainter::canPaint(layer)) return;
        m_busyFrames = kStayAwake;
#ifdef RUBY_VERIFY
        m_paintVerifier.beforePainting(layer);
        m_painter.run(layer, m_pool);
        m_paintVerifier.afterPainting(m_painter);
#else
        m_painter.run(layer, m_pool);
        m_painter.shortenList();
#endif
    }
    void onObjectsDone() {
        m_painter.restoreList();
#ifdef RUBY_VERIFY
        m_paintVerifier.compare(m_painter);
#endif
    }
    void endVisibility() {
        m_visibleLayer = nullptr;
        m_painter.restoreList();
    }

    void endLevel() { m_batchNodes = nullptr; }

    /// The level's layer still moves and flips objects at the start of its visit(). That is over when the first batch
    /// node is about to be drawn, and nothing changes them from there on.
    void beforeBatchNode() {
        if (!m_batchNodes) return;
        CCArray* const nodes = std::exchange(m_batchNodes, nullptr);
        m_preparer.clear();
        for (unsigned int i = 0; i < nodes->count(); ++i) {
            auto* node = static_cast<CCSpriteBatchNode*>(nodes->objectAtIndex(i));
            if (node->isVisible() && node->getTextureAtlas()->getTotalQuads() > 0) m_preparer.add(node);
        }
#ifdef RUBY_VERIFY
        verify(nodes);
#else
        if (!m_preparer.isWorthwhile()) return;
        m_busyFrames = kStayAwake;
        m_preparer.run(m_pool);
#endif
        for (auto* node : m_preparer.prepared()) m_preparedIn[node] = m_frame;
    }

    bool isPrepared(CCSpriteBatchNode* node) const {
        if (!m_isEnabled) return false;
        auto const found = m_preparedIn.find(node);
        return found != m_preparedIn.end() && found->second == m_frame;
    }

    void forgetLevel() { m_preparedIn.clear(); }

private:
    static constexpr int kStayAwake = 10;  // frames

    void check() {
        // Not at startup: all mods have placed their hooks by the time there is a level.
        if (std::exchange(m_isChecked, true)) return;
        m_isUsable = ruby::isEngineUntouched();
        if (!m_isUsable) return;
        m_canPaint = ruby::isGameUntouched() && ruby::patchUpdateQuad();
        m_pool.start(m_threads);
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
        m_verifier.run(m_preparer, m_pool, drawn);
        auto const& r = m_verifier.result();
        if (r.frames % 250 != 0) return;
        log::info("verify: {} frames, {} sprites, {} moved, {} nodes sorted | different: {} sprites, {} vertex arrays, {} orders, {} atlases | {} left to the engine, {} empty slots",
            r.frames, r.sprites, r.dirtySprites, r.sortedNodes, r.differentSprites, r.differentQuads, r.differentOrders, r.differentAtlases, m_preparer.stats().leftovers, r.emptySlots);
        auto const& c = m_cullVerifier.result();
        log::info("verify culling: {} frames, {} visible, {} of them linked, {} leaving | different: {} lists, {} marks, {} active, {} bounds", c.frames, c.visible, c.linked, c.leaving, c.lists, c.marks, c.active, c.bounds);
        auto const& p = m_paintVerifier.result();
        log::info("verify colours: {} frames, {} objects, {} painted by Ruby | different: {} objects, {} sprites, {} colours, {} vertices, {} keys",
            p.frames, p.objects, p.painted, p.differentObjects, p.differentSprites, p.differentColors, p.differentQuads, p.differentKeys);
    }
    ruby::Verifier m_verifier;
    ruby::PaintVerifier m_paintVerifier;
    ruby::CullVerifier m_cullVerifier;
    int m_culledFrames = 0;
#endif

    ruby::ThreadPool m_pool;
    ruby::BatchPreparer m_preparer{&ruby::isPlainSprite};
    ruby::ObjectPainter m_painter{&ruby::isPlainObject};
    ruby::SectionCuller m_culler;
    PlayLayer* m_visibleLayer = nullptr;
    std::unordered_map<CCSpriteBatchNode*, std::uint64_t> m_preparedIn;
    CCArray* m_batchNodes = nullptr;
    std::uint64_t m_frame = 0;
    int m_busyFrames = 0;
    int m_threads = automaticThreads();
    bool m_isEnabled = true, m_isChecked = false, m_isUsable = false, m_canPaint = false;
};

}  // namespace

$on_mod(Loaded) {
    auto& renderer = Renderer::get();
    renderer.setEnabled(Mod::get()->getSettingValue<bool>("enabled"));
    renderer.setThreads(static_cast<int>(Mod::get()->getSettingValue<int64_t>("threads")));
    listenForSettingChanges<bool>("enabled", [](bool enabled) { Renderer::get().setEnabled(enabled); });
    listenForSettingChanges<int64_t>("threads", [](int64_t threads) { Renderer::get().setThreads(static_cast<int>(threads)); });
}

class $modify(GJBaseGameLayer) {
    void update(float dt) {
        Renderer::get().beginFrame();
        GJBaseGameLayer::update(dt);
    }

    void visit() {
        auto& renderer = Renderer::get();
        renderer.beginLevel(m_loadingProgress < 1.0f ? nullptr : m_batchNodes);
        GJBaseGameLayer::visit();
        renderer.endLevel();
    }
};

class $modify(PlayLayer) {
    void updateVisibility(float dt) {
        auto& renderer = Renderer::get();
        renderer.beginVisibility(this);
        PlayLayer::updateVisibility(dt);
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
    void calculateLightBGColor(ccColor3B color) {
        GJEffectManager::calculateLightBGColor(color);
        Renderer::get().beforeObjects();
    }
};

class $modify(GJBaseGameLayer) {
    void preUpdateVisibility(float dt) {
        Renderer::get().cull(this, [&] { GJBaseGameLayer::preUpdateVisibility(dt); });
    }

    void updateEnterEffects(float dt) {
        Renderer::get().onObjectsDone();
        GJBaseGameLayer::updateEnterEffects(dt);
    }
};

class $modify(CCSpriteBatchNode) {
    static void onModify(auto& self) {
        // Right around the engine's own function, so that hooks of other mods see everything as usual.
        (void)self.setHookPriority("cocos2d::CCSpriteBatchNode::draw", Priority::VeryLate);
    }

    void visit() {
        Renderer::get().beforeBatchNode();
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
