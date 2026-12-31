#pragma once
// Hands finished frames to the system on a thread of their own.
//
// SwapBuffers() waits for the system for a good part of a short frame. It doesn't need the OpenGL context, though, only
// the window. So another thread can wait, while the game goes on with the physics of the next frame. Nothing may be
// drawn until the swap is over: wait() has to be called before that.
#include <atomic>
#include <thread>
#include <immintrin.h>

namespace ruby {

class SwapThread {
public:
    using Swap = void (*)(void* window);

    void begin(Swap swap, void* window, void (*prepare)()) {
        if (!m_thread.joinable()) {
            m_thread = std::thread([this, prepare] {
                prepare();
                work();
            });
        }
        m_swap = swap;
        m_window = window;
        m_isPending = true;
        m_requests.fetch_add(1);
        m_requests.notify_one();
    }

    void wait() {
        if (!m_isPending) return;
        m_isPending = false;
        while (m_done.load(std::memory_order_acquire) != m_requests.load(std::memory_order_relaxed)) _mm_pause();
    }

private:
    void work() {
        std::uint32_t seen = 0;
        while (true) {
            // The next frame is less than a millisecond away if this is used at all.
            for (int spins = 0; m_requests.load(std::memory_order_acquire) == seen; ++spins) {
                if (spins < 20000) {
                    _mm_pause();
                } else {
                    m_requests.wait(seen);
                }
            }
            seen = m_requests.load(std::memory_order_acquire);
            m_swap(m_window);
            m_done.store(seen, std::memory_order_release);
        }
    }

    std::thread m_thread;
    Swap m_swap = nullptr;
    void* m_window = nullptr;
    bool m_isPending = false;
    alignas(64) std::atomic<std::uint32_t> m_requests{0};
    alignas(64) std::atomic<std::uint32_t> m_done{0};
};

}  // namespace ruby
