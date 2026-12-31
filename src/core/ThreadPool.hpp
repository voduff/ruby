#pragma once
// A small fork/join pool for work that is only a few hundred microseconds long.
//
// Two things matter at that size:
//  - Waking a sleeping thread can take longer than the work itself. Workers therefore spin for a moment after a job, and
//    wake() lets the game wake them early in the frame, before there is anything to do.
//  - The caller must never wait for a thread that hasn't even started. run() closes the job as soon as the caller finds
//    no work left, and then only waits for workers that are really inside of it.
#include <atomic>
#include <cstdint>
#include <memory>
#include <thread>
#include <vector>
#include <immintrin.h>

namespace ruby {

class ThreadPool {
public:
    using Job = void (*)(void* context, int thread);

    ~ThreadPool() { stop(); }

    /// @param prepare called by every worker before anything else
    void start(int workers, void (*prepare)() = nullptr) {
        if (workers == size()) return;
        stop();
        m_prepare = prepare;
        m_quit.store(false);
        for (int i = 0; i < workers; ++i) m_threads.emplace_back([this, i] { work(i + 1); });
    }

    void stop() {
        m_quit.store(true);
        wake();
        for (auto& thread : m_threads) thread.join();
        m_threads.clear();
    }

    int size() const { return static_cast<int>(m_threads.size()); }

    /// Makes sleeping workers spin, so that they are ready when run() comes.
    void wake() {
        m_signal.fetch_add(1);
        if (m_sleeping.load() > 0) m_signal.notify_all();
    }

    /// Runs the job on the caller (as thread 0) and on every worker that arrives in time.
    /// The job has to share out its work by itself, and return when there is none left.
    void run(Job job, void* context) {
        begin(job, context);
        finish();
    }

    /// The same in two parts: the workers start, and the caller can do something else before it joins in.
    void begin(Job job, void* context) {
        m_job = job;
        m_context = context;
        m_open.store(true);
        wake();
    }
    void finish() {
        m_job(m_context, 0);
        m_open.store(false);
        while (m_inside.load() != 0) _mm_pause();
    }

private:
    static constexpr int kSpins = 20000;  // roughly half a millisecond to a millisecond

    void work(int thread) {
        if (m_prepare) m_prepare();
        std::uint32_t seen = m_signal.load();
        while (!m_quit.load()) {
            // Either the caller sees this thread inside, or this thread sees that the job is closed.
            m_inside.fetch_add(1);
            if (m_open.load()) m_job(m_context, thread);
            m_inside.fetch_sub(1);

            int spins = 0;
            while (m_signal.load(std::memory_order_relaxed) == seen && ++spins < kSpins) _mm_pause();
            if (spins >= kSpins) {
                m_sleeping.fetch_add(1);
                m_signal.wait(seen);
                m_sleeping.fetch_sub(1);
            }
            seen = m_signal.load();
        }
    }

    std::vector<std::thread> m_threads;
    void (*m_prepare)() = nullptr;
    Job m_job = nullptr;
    void* m_context = nullptr;
    alignas(64) std::atomic<std::uint32_t> m_signal{0};
    alignas(64) std::atomic<int> m_inside{0};
    alignas(64) std::atomic<bool> m_open{false};
    std::atomic<bool> m_quit{false};
    std::atomic<int> m_sleeping{0};
};

}  // namespace ruby
