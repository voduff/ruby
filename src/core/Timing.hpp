#pragma once
// Test builds only (cmake -DRUBY_TIMING=ON): how long the steps of a frame take, in the log every 500 frames.
#ifdef RUBY_TIMING
#include <Geode/Geode.hpp>

#include <map>
#include <string>

namespace ruby::timing {
inline double now() {
    static double const scale = [] { LARGE_INTEGER f; QueryPerformanceFrequency(&f); return 1000.0 / f.QuadPart; }();
    LARGE_INTEGER c;
    QueryPerformanceCounter(&c);
    return c.QuadPart * scale;
}
inline std::map<std::string, double> totals;
inline int frames = 0;
inline double mark = 0;
struct Scope {
    char const* name;
    double start = now();
    ~Scope() { totals[name] += now() - start; }
};
inline void since(char const* name) { double const t = now(); totals[name] += t - mark; mark = t; }
inline void endFrame() {
    if (++frames < 500) return;
    std::string text;
    for (auto& [name, total] : totals) text += fmt::format("{} {:.3f} | ", name, total / frames), total = 0;
    geode::log::info("timing: {}", text);
    frames = 0;
}
}  // namespace ruby::timing
#define RUBY_TIME(name) ruby::timing::Scope timing_##__LINE__{name}
#define RUBY_MARK() ruby::timing::mark = ruby::timing::now()
#define RUBY_SINCE(name) ruby::timing::since(name)
#define RUBY_FRAME() ruby::timing::endFrame()
#else
#define RUBY_TIME(name)
#define RUBY_MARK()
#define RUBY_SINCE(name)
#define RUBY_FRAME()
#endif
