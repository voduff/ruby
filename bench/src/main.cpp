// Benchmark and parity harness for Ruby. Controlled by environment variables:
//   RUBY_BENCH=<level file>    encoded level string to play (nothing happens without it)
//   RUBY_BENCH_OUT=<dir>       where results go
//   RUBY_BENCH_FRAMES=<n>      frames to run, default 3000
//   RUBY_BENCH_HASH=1          hash every batch node's quads each frame (slow: not for timing)
//   RUBY_BENCH_SHOTS=a,b,c     frames to save as PPM
//   RUBY_BENCH_DT=<seconds>    timestep of a frame, default 1/60
//   RUBY_BENCH_CYCLE=1         restart every 150 frames, switch Ruby off and on, leave the level, play it again, and open it
//                              in the editor
//   RUBY_BENCH_GPU=1           also measure the graphics card's time per frame, into gpu.csv
//   RUBY_BENCH_MACRO=<file>    clicks to play, one "<step> <1 or 0>" per line, in steps of 1/240 s. Dying counts then
//   RUBY_BENCH_VIDEO=<file>    write the picture of every n-th frame there, as raw RGB from the bottom up. Can be a pipe
//   RUBY_BENCH_VIDEO_EVERY=<n> default 4
//   RUBY_BENCH_VIDEO_FROM=<n>  first frame for it, default 0
//   RUBY_BENCH_PROFILE=1       sample where the main thread is, into samples.txt: frame, stage, module, offset
#include <Geode/Geode.hpp>
#include <Geode/modify/CCDirector.hpp>
#include <Geode/modify/CCScheduler.hpp>
#include <Geode/modify/CCSpriteBatchNode.hpp>
#include <Geode/modify/CCEGLView.hpp>
#include <Geode/modify/CCTextureAtlas.hpp>
#include <Geode/modify/GJBaseGameLayer.hpp>
#include <Geode/modify/MenuLayer.hpp>
#include <Geode/modify/PlayLayer.hpp>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <set>
#include <sstream>
#include <thread>

using namespace geode::prelude;

namespace {

enum Stage { kFrame, kUpdate, kVisibility, kPreVisibility, kVisit, kBatchDraw, kAtlasDraw, kBatchVisit, kSwap, kStageCount };
constexpr char const* kStageNames[] = {"frame", "update", "updateVisibility", "preUpdateVisibility", "visit", "batchDraw", "atlasDraw", "batchVisit", "swap"};

struct Bench {
    bool active = false, playing = false, done = false, hash = false, cycle = false;
    std::string level, out;
    int frames = 3000, frame = 0;
    float dt = 1.0f / 60.0f;
    std::set<int> shots;
    std::vector<std::pair<int, bool>> clicks;
    std::size_t nextClick = 0;
    std::FILE* video = nullptr;
    int videoEvery = 4, videoFrom = 0, deaths = 0;
    double t[kStageCount] = {};
    std::vector<std::array<float, kStageCount + 1>> rows;
    std::ofstream hashes;
    uint64_t frameHash = 0, quads = 0;
    std::chrono::steady_clock::time_point last;
} g;

volatile int g_stage = -1;

double ms(std::chrono::steady_clock::duration d) { return std::chrono::duration<double, std::milli>(d).count(); }

struct StageTimer {
    Stage stage;
    int outer = g_stage;
    std::chrono::steady_clock::time_point start = std::chrono::steady_clock::now();
    explicit StageTimer(Stage s) : stage(s) { g_stage = s; }
    ~StageTimer() { g_stage = outer; if (g.playing) g.t[stage] += ms(std::chrono::steady_clock::now() - start); }
};

std::string env(char const* name, std::string fallback = "") {
    char buffer[1024];
    DWORD n = GetEnvironmentVariableA(name, buffer, sizeof buffer);
    return n && n < sizeof buffer ? std::string(buffer, n) : fallback;
}

uint64_t fnv(void const* data, size_t size, uint64_t h) {
    auto* p = static_cast<uint64_t const*>(data);
    for (size_t i = 0; i < size / 8; ++i) h = (h ^ p[i]) * 0x100000001b3ull, h ^= h >> 29;
    return h;
}

struct Sample {
    int frame, stage;
    std::uintptr_t address;
};
std::vector<Sample> g_samples;
std::atomic<bool> g_isSampling{false};

void sampleMainThread(DWORD id) {
    HANDLE thread = OpenThread(THREAD_SUSPEND_RESUME | THREAD_GET_CONTEXT, FALSE, id);
    g_samples.reserve(2000000);
    g_isSampling = true;
    while (g_isSampling) {
        if (g.playing && SuspendThread(thread) != DWORD(-1)) {
            CONTEXT context{};
            context.ContextFlags = CONTEXT_CONTROL;
            bool const ok = GetThreadContext(thread, &context);
            Sample const sample{g.frame, g_stage, context.Rip};
            ResumeThread(thread);
            if (ok) g_samples.push_back(sample);
        }
        auto const until = std::chrono::steady_clock::now() + std::chrono::microseconds(150);
        while (std::chrono::steady_clock::now() < until) YieldProcessor();
    }
    g_isSampling = true;
}

void writeSamples() {
    g_isSampling = false;
    while (!g_isSampling) Sleep(1);
    std::ofstream f(g.out + "/samples.txt");
    for (auto const& s : g_samples) {
        HMODULE module = nullptr;
        char name[MAX_PATH] = "?";
        GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, reinterpret_cast<LPCSTR>(s.address), &module);
        if (module) GetModuleFileNameA(module, name, sizeof name);
        std::string file = name;
        f << s.frame << " " << s.stage << " " << file.substr(file.find_last_of("\\/") + 1) << " " << std::hex << s.address - reinterpret_cast<std::uintptr_t>(module) << std::dec << "\n";
    }
}

/// Time that the graphics card spends between two swaps, with a few frames' delay.
struct GpuTimer {
    static constexpr int kQueries = 8;
    using Gen = void(APIENTRY*)(GLsizei, GLuint*);
    using Begin = void(APIENTRY*)(GLenum, GLuint);
    using End = void(APIENTRY*)(GLenum);
    using Get = void(APIENTRY*)(GLuint, GLenum, unsigned long long*);
    static constexpr GLenum kElapsed = 0x88BF, kResult = 0x8866;
    Gen gen = nullptr;
    Begin begin;
    End end;
    Get get;
    GLuint queries[kQueries];
    int count = 0;
    std::vector<double> times;
    void onSwap() {
        if (!gen) {
            gen = reinterpret_cast<Gen>(wglGetProcAddress("glGenQueries"));
            begin = reinterpret_cast<Begin>(wglGetProcAddress("glBeginQuery"));
            end = reinterpret_cast<End>(wglGetProcAddress("glEndQuery"));
            get = reinterpret_cast<Get>(wglGetProcAddress("glGetQueryObjectui64v"));
            gen(kQueries, queries);
        } else {
            end(kElapsed);
        }
        if (count >= kQueries) {
            unsigned long long elapsed = 0;
            get(queries[count % kQueries], kResult, &elapsed);
            times.push_back(elapsed * 1e-6);
        }
        begin(kElapsed, queries[count % kQueries]);
        ++count;
    }
} g_gpu;

void screenshot(int frame) {
    GLint vp[4];
    glGetIntegerv(GL_VIEWPORT, vp);
    std::vector<unsigned char> pixels(vp[2] * vp[3] * 3);
    glPixelStorei(GL_PACK_ALIGNMENT, 1);
    glReadPixels(0, 0, vp[2], vp[3], GL_RGB, GL_UNSIGNED_BYTE, pixels.data());
    std::ofstream f(g.out + "/f" + std::to_string(frame) + ".ppm", std::ios::binary);
    f << "P6\n" << vp[2] << " " << vp[3] << "\n255\n";
    for (int y = vp[3] - 1; y >= 0; --y) f.write(reinterpret_cast<char*>(&pixels[y * vp[2] * 3]), vp[2] * 3);
}

void recordFrame() {
    static std::vector<unsigned char> pixels;
    GLint vp[4];
    glGetIntegerv(GL_VIEWPORT, vp);
    pixels.resize(vp[2] * vp[3] * 3);
    glPixelStorei(GL_PACK_ALIGNMENT, 1);
    glReadPixels(0, 0, vp[2], vp[3], GL_RGB, GL_UNSIGNED_BYTE, pixels.data());
    std::fwrite(pixels.data(), 1, pixels.size(), g.video);
}

void finish() {
    if (g.video) std::fclose(g.video);
    g.done = true;
    g.playing = false;
    if (g_isSampling) writeSamples();
    std::ofstream f(g.out + "/times.csv");
    for (auto* n : kStageNames) f << n << ",";
    f << "quads\n";
    for (auto& r : g.rows) {
        for (float v : r) f << v << ",";
        f << "\n";
    }
    f.close();
    g.hashes.close();
    if (!g_gpu.times.empty()) {
        std::ofstream gpu(g.out + "/gpu.csv");
        for (double t : g_gpu.times) gpu << t << "\n";
    }
    log::info("bench finished: {} frames", g.rows.size());
    Sleep(1500);  // the log is written by another thread
    TerminateProcess(GetCurrentProcess(), 0);
}

GJGameLevel* makeLevel() {
    std::ifstream f(g.level, std::ios::binary);
    std::stringstream s;
    s << f.rdbuf();
    std::string text = s.str();
    while (!text.empty() && isspace(static_cast<unsigned char>(text.back()))) text.pop_back();
#if GEODE_COMP_GD_VERSION == 22090
    // The bindings have the fields and the size of 2.2081, and the game would write past the end of such an object.
    auto* level = static_cast<GJGameLevel*>(::operator new(0x840));
    std::memset(static_cast<void*>(level), 0, 0x840);
    reinterpret_cast<void (*)(GJGameLevel*)>(base::get() + 0x215760)(level);
    level->init();
    level->autorelease();
    auto& type = *reinterpret_cast<GJLevelType*>(reinterpret_cast<char*>(level) + 0x4c4);
    auto& length = *reinterpret_cast<int*>(reinterpret_cast<char*>(level) + 0x3cc);
#else
    auto* level = GJGameLevel::create();
    auto& type = level->m_levelType;
    auto& length = level->m_levelLength;
#endif
    level->m_levelString = text;
    level->m_levelName = "bench";
    type = GJLevelType::Saved;
    length = 4;
    log::info("bench level: {} bytes", text.size());
    return level;
}

void startLevel() {
#if GEODE_COMP_GD_VERSION == 22081
    auto* const scene = PlayLayer::scene(makeLevel(), false, false);
#elif GEODE_COMP_GD_VERSION == 22090
    // The bindings don't have its address.
    auto* const scene = reinterpret_cast<CCScene* (*)(GJGameLevel*, bool)>(base::get() + 0x4fffb0)(makeLevel(), false);
#else
    auto* const scene = PlayLayer::scene(makeLevel(), false);
#endif
    CCDirector::get()->replaceScene(scene);
}

/// By its class, as the bindings of 2.209 don't know where the game keeps these.
template <class Type>
Type* findNode(CCNode* parent) {
    for (auto* child : CCArrayExt<CCNode*>(parent->getChildren())) {
        if (auto* found = typeinfo_cast<Type*>(child)) return found;
    }
    return nullptr;
}

void cycle(int frame) {
    auto* director = CCDirector::get();
    auto* ruby = Loader::get()->getLoadedMod("voduff.ruby");
    if (auto* layer = PlayLayer::get(); layer && frame % 150 == 149) layer->resetLevel();
    if (ruby && frame % 400 == 200) ruby->setSettingValue<bool>("enabled", false);
    if (ruby && frame % 400 == 260) ruby->setSettingValue<bool>("enabled", true);
    if (ruby && frame % 400 == 300) ruby->setSettingValue<int64_t>("threads", frame % 800 == 300 ? 3 : 0);
    if (frame == g.frames / 3) {
        log::info("bench: leaving the level");
        director->replaceScene(MenuLayer::scene(false));
    }
    if (frame == g.frames / 3 + 60) {
        log::info("bench: playing it again");
        startLevel();
    }
    if (frame == g.frames * 2 / 3) {
        log::info("bench: opening the editor");
        director->replaceScene(LevelEditorLayer::scene(makeLevel(), false));
    }
    if (auto* editor = findNode<LevelEditorLayer>(director->getRunningScene()); editor && frame > g.frames * 2 / 3 + 30) {
        if (frame == g.frames * 5 / 6) {
            log::info("bench: playing in the editor");
            findNode<EditorUI>(editor)->onPlaytest(nullptr);
        } else if (frame < g.frames * 5 / 6) {
            editor->m_objectLayer->setPositionX(editor->m_objectLayer->getPositionX() - 12.0f);
        }
    }
}

}  // namespace

$on_mod(Loaded) {
    g.level = env("RUBY_BENCH");
    g.active = !g.level.empty();
    if (!g.active) return;
    g.out = env("RUBY_BENCH_OUT", ".");
    g.frames = std::stoi(env("RUBY_BENCH_FRAMES", "3000"));
    g.hash = env("RUBY_BENCH_HASH") == "1";
    g.cycle = env("RUBY_BENCH_CYCLE") == "1";
    g.dt = std::stof(env("RUBY_BENCH_DT", "0.0166666667"));
    std::stringstream shots(env("RUBY_BENCH_SHOTS"));
    for (std::string part; std::getline(shots, part, ',');) g.shots.insert(std::stoi(part));
    if (std::ifstream macro(env("RUBY_BENCH_MACRO")); macro) {
        for (int step, down; macro >> step >> down;) g.clicks.emplace_back(step, down != 0);
    }
    if (auto const video = env("RUBY_BENCH_VIDEO"); !video.empty()) g.video = std::fopen(video.c_str(), "wb");
    g.videoEvery = std::stoi(env("RUBY_BENCH_VIDEO_EVERY", "4"));
    g.videoFrom = std::stoi(env("RUBY_BENCH_VIDEO_FROM", "0"));
    if (g.hash) g.hashes.open(g.out + "/hashes.txt");
}

class $modify(MenuLayer) {
    bool init() {
        if (!MenuLayer::init()) return false;
        static bool started = false;
        if (g.active && !started) {
            started = true;
            Loader::get()->queueInMainThread([] { startLevel(); });
        }
        return true;
    }
};

class $modify(CCScheduler) {
    void update(float dt) {
        if (g.playing) dt = g.dt;
        CCScheduler::update(dt);
    }
};

class $modify(PlayLayer) {
    void destroyPlayer(PlayerObject* player, GameObject* object) {
        if (g.active && object != m_anticheatSpike) {
            if (!g.clicks.empty() && g.playing && g.deaths++ < 5) log::info("would have died in frame {}, at x {}", g.frame, player->getPositionX());
            return;
        }
        PlayLayer::destroyPlayer(player, object);
    }
    void startGame() {
        PlayLayer::startGame();
        if (!g.active || g.playing || g.done) return;
        srand(1);
        // As fast as it can.
        CCApplication::get()->toggleVerticalSync(false);
        CCDirector::get()->setAnimationInterval(1.0 / 20000.0);
        if (env("RUBY_BENCH_PROFILE") == "1") std::thread(sampleMainThread, GetCurrentThreadId()).detach();
        g.playing = true;
        g.last = std::chrono::steady_clock::now();
        log::info("bench playing: {} objects", m_objects->count());
    }
    void updateVisibility(float dt) {
        StageTimer t(kVisibility);
        PlayLayer::updateVisibility(dt);
    }
};

class $modify(GJBaseGameLayer) {
    void update(float dt) {
        if (auto* layer = PlayLayer::get(); g.playing && layer == static_cast<GJBaseGameLayer*>(this)) {
            int const step = static_cast<int>(std::lround(layer->m_attemptTime * 240.0));
            while (g.nextClick < g.clicks.size() && g.clicks[g.nextClick].first <= step) handleButton(g.clicks[g.nextClick++].second, 1, true);
        }
        StageTimer t(kUpdate);
        GJBaseGameLayer::update(dt);
    }
#if GEODE_COMP_GD_VERSION != 22090  // the bindings don't have its address
    void preUpdateVisibility(float dt) {
        StageTimer t(kPreVisibility);
        GJBaseGameLayer::preUpdateVisibility(dt);
    }
#endif
    void visit() {
        if (g.playing && g.hash) {
            for (unsigned int n = 0; n < m_batchNodes->count(); ++n) {
                auto* node = static_cast<CCSpriteBatchNode*>(m_batchNodes->objectAtIndex(n));
                auto* data = node->m_pChildren ? node->m_pChildren->data : nullptr;
                if (g.frame == 0 && typeid(*node) != typeid(CCSpriteBatchNode)) log::info("node {} is a {}", n, typeid(*node).name());
                static int reports = 0;
                for (unsigned int i = 0; data && i < data->num && reports < 12; ++i) {
                    if (data->arr[i]) continue;
                    ++reports;
                    log::info("frame {}: node {} ({}) slot {} of {} is empty, reorder {}, visible {}, quads {}", g.frame, n, typeid(*node).name(), i, data->num, node->m_bReorderChildDirty, node->isVisible(), node->getTextureAtlas()->getTotalQuads());
                }
            }
        }
        StageTimer t(kVisit);
        GJBaseGameLayer::visit();
    }
};

class $modify(CCSpriteBatchNode) {
    void draw() {
        StageTimer t(kBatchDraw);
        CCSpriteBatchNode::draw();
    }
    // Sorting happens in here too. Ruby's preparation counts as part of the first node's visit.
    void visit() {
        StageTimer t(kBatchVisit);
        CCSpriteBatchNode::visit();
    }
};

class $modify(CCTextureAtlas) {
    void drawQuads() {
        if (g.playing) {
            g.quads += m_uTotalQuads;
            if (g.hash) g.frameHash = fnv(m_pQuads, m_uTotalQuads * sizeof(*m_pQuads), g.frameHash + m_uTotalQuads);
        }
        StageTimer t(kAtlasDraw);
        CCTextureAtlas::drawQuads();
    }
};

class $modify(CCEGLView) {
    void swapBuffers() {
        if (g.playing && g.shots.contains(g.frame)) screenshot(g.frame);
        if (g.playing && g.video && g.frame >= g.videoFrom && (g.frame - g.videoFrom) % g.videoEvery == 0) recordFrame();
        static bool const measuresGpu = env("RUBY_BENCH_GPU") == "1";
        if (g.playing && measuresGpu) g_gpu.onSwap();
        {
            StageTimer t(kSwap);
            CCEGLView::swapBuffers();
        }
        if (!g.playing) return;
        auto now = std::chrono::steady_clock::now();
        g.t[kFrame] = ms(now - g.last);
        g.last = now;
        std::array<float, kStageCount + 1> row;
        for (int i = 0; i < kStageCount; ++i) row[i] = static_cast<float>(g.t[i]), g.t[i] = 0;
        row[kStageCount] = static_cast<float>(g.quads);
        g.quads = 0;
        g.rows.push_back(row);
        if (g.hash) g.hashes << g.frame << " " << std::hex << g.frameHash << std::dec << "\n";
        g.frameHash = 0;
        if (g.cycle) cycle(g.frame);
        if (++g.frame >= g.frames) finish();
    }
};
