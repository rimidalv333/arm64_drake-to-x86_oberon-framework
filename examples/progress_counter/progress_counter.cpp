// SPDX-License-Identifier: Apache-2.0
// A count of finished GPU work that breaks for ever, and one that cannot (reference/radv-gfx1013.md, section 3).
//
// The driver numbers its submissions with 64 bits. The GPU writes the number of the last one it finished into a word of 32 bits. To know how far the GPU is, 64 bits are made of
// those 32 with the help of the newest submission's number:   done = submitted - (uint32_t)(submitted - word)
//
// WRONG: read `submitted`, then the word. If the thread loses its core between the two, others submit and the GPU finishes: the word is now AHEAD of the number held. The
// difference wraps, `done` becomes about 2^64, and since the highest value seen is kept, every later submission counts as finished the moment it is made. Memory is reused while the GPU
// reads it: a wrong frame now and then, a picture that shakes, a page fault. Only after minutes, never twice the same.
// RIGHT: read the word first and `submitted` after it. `submitted` is set before the work is handed over, so it is never behind the word.
//
// In a prebuilt driver: the linker's --wrap=<function> puts a corrected copy in front of the driver's own. Look into the disassembly whether callers inside the driver go through it.
//
//   g++ -std=c++20 -O2 -pthread progress_counter.cpp && ./a.out
#include <atomic>
#include <cstdint>
#include <cstdio>
#include <random>
#include <thread>

struct Queue {
    std::atomic<uint64_t> submitted{0};
    std::atomic<uint32_t> word{0};             // (written by the GPU)
    std::atomic<uint64_t> best{0};             // (the highest seen: what the renderer asks)

    void keep(uint64_t done) {
        uint64_t b = best.load(std::memory_order_acquire);
        while (done > b && !best.compare_exchange_weak(b, done, std::memory_order_acq_rel)) {}
    }
    template <class Pause> void poll_wrong(Pause pause) {
        const uint64_t s = submitted.load(std::memory_order_acquire);
        pause();                               // (what the scheduler does now and then)
        const uint32_t w = word.load(std::memory_order_acquire);
        keep(s - (uint32_t)((uint32_t)s - w));
    }
    template <class Pause> void poll_right(Pause pause) {
        const uint32_t w = word.load(std::memory_order_acquire);
        pause();
        const uint64_t s = submitted.load(std::memory_order_acquire);
        keep(s - (uint32_t)((uint32_t)s - w));
    }
};

// a submitter, a GPU a little behind it, and a thread that asks. Returns how often the answer was past what had been submitted
template <bool Right> static uint64_t run(uint64_t frames) {
    Queue q;
    q.submitted = q.word = 0xfffffff0u;        // (close to where 32 bits end: that crossing has to work, too)
    q.best = 0xfffffff0u;
    std::atomic<bool> stop{false};
    uint64_t wrong = 0;
    std::thread gpu([&] {
        while (!stop) {
            const uint64_t s = q.submitted.load(std::memory_order_acquire);
            if (q.word.load(std::memory_order_relaxed) != (uint32_t)s) q.word.store((uint32_t)s, std::memory_order_release);
            std::this_thread::yield();
        }
    });
    std::thread ask([&] {
        std::mt19937 r(7);
        const auto pause = [&] { if (r() % 64 == 0) std::this_thread::sleep_for(std::chrono::microseconds(30)); };
        while (!stop) {
            if constexpr (Right) q.poll_right(pause);
            else q.poll_wrong(pause);
            const uint64_t b = q.best.load(std::memory_order_acquire);
            if (b > q.submitted.load(std::memory_order_acquire)) wrong++;
        }
    });
    for (uint64_t i = 0; i < frames; i++) {
        q.submitted.fetch_add(1, std::memory_order_acq_rel);
        std::this_thread::sleep_for(std::chrono::microseconds(20));
    }
    stop = true;
    gpu.join(), ask.join();
    return wrong;
}

int main() {
    const uint64_t a = run<false>(6000), b = run<true>(6000);
    std::printf("the wrong order: %llu answers past the newest submission; the right one: %llu\n", (unsigned long long)a, (unsigned long long)b);
    if (!a) std::puts("(the wrong order went well this time: that is what makes it hard to find)");
    return b != 0;
}
