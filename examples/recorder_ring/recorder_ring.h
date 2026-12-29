// SPDX-License-Identifier: Apache-2.0
// Driver calls as packets for a second thread (docs/06-replay.md 6.3): the replay thread resolves, the recorder calls the driver.
//
//   ring.call([cb, n] { vkCmdDraw(cb, n, 1, 0, 0); });                                        a call with values
//   const T* p = ring.copy(array, n);  ring.call([cb, p, n] { vkCmdBind...(cb, n, p); });     what a call points to goes into the ring, too, and lives until the NEXT call has been made
//   ring.publish();                                                                           at the end of a part; every ~16 KB it happens by itself. Not for each packet
//   ring.settle();                                                                            waits until everything has run (before the producer touches what the recorder uses)
//
// One producer, one consumer, on neighbouring cores of ONE core complex. The ring goes round in 256 KB: small enough to stay in their shared 4 MB L3 among everything else, large enough that the
// producer does not wait for every hiccup. Measured on Zen 2 with 4 MB: 8 MB, every line comes from memory; 64 KB, the two chase each other and take a third more time.
// head and tail lie on lines of their own, and each side keeps a copy of the other's and looks again only when it seems to be out of room or of work.
//
// The mistake to avoid (this file had it; the thread sanitizer found it): the consumer may give room back only up to the end of the last CALL it made. Copied data lies in front of its call; given back when
// the consumer merely passed it, it is overwritten while the call that points to it still waits. Build with -DGIVE_BACK_DATA to see the test fail.
#pragma once
#include <immintrin.h>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <new>
#include <thread>
#include <type_traits>
#include <utility>

class RecorderRing {
public:
    explicit RecorderRing(size_t bytes = 256 << 10) : size(bytes), buf((uint8_t*)std::aligned_alloc(64, bytes)), consumer([this] { run(); }) {}
    ~RecorderRing() { room(0, kEnd); publish(); consumer.join(); std::free(buf); }

    template <class T> T* copy(const T* from, size_t n) {
        static_assert(std::is_trivially_copyable_v<T> && alignof(T) <= 16);
        T* to = (T*)room(sizeof(T) * n, kData);
        std::memcpy(to, from, sizeof(T) * n);
        return to;
    }
    template <class F> void call(F&& f) {
        using C = std::decay_t<F>;
        static_assert(std::is_trivially_destructible_v<C> && alignof(C) <= 16);
        uint8_t* at = room(sizeof(C), kCall);
        new (at) C(std::forward<F>(f));
        ((Packet*)at - 1)->run = [](void* c) { (*(C*)c)(); };
        last_call = made;
        if (made - told >= (16 << 10)) publish();
    }
    void publish() {
        if (made == told) return;
        told = made;
        tail.store(made, std::memory_order_release);
        tail.notify_one();                                      // (a futex wake only if somebody sleeps there)
    }
    void settle() {
        publish();
        for (int i = 0; head.load(std::memory_order_acquire) < last_call; i++) if (i < 2000) _mm_pause(); else std::this_thread::yield();
    }
    uint64_t full = 0;                                          // (how often the producer had to wait: for the log)

private:
    enum Kind : uint32_t { kCall = 1, kData, kWrap, kEnd };
    struct alignas(16) Packet { void (*run)(void*); uint32_t kind, bytes; };
    // Positions count up for ever; the place is position % size. A block is a header of 16 bytes and its contents, never cut at the end of the ring
    uint8_t* room(size_t n, Kind kind) {
        n = ((n + 15) & ~size_t(15)) + sizeof(Packet);
        if (n > size / 4 || made + n - last_call > size / 2) std::abort();       // (a larger thing: settle, then make the call directly. The data of one call must fit beside everything unread)
        const size_t left = size - made % size;
        if (left < n) { wait_for(left); *(Packet*)(buf + made % size) = {nullptr, kWrap, (uint32_t)left}; made += left; }
        wait_for(n);
        uint8_t* at = buf + made % size;
        *(Packet*)at = {nullptr, kind, (uint32_t)n};
        made += n;
        return at + sizeof(Packet);
    }
    void wait_for(size_t n) {
        if (made + n - seen_head <= size) return;
        seen_head = head.load(std::memory_order_acquire);
        if (made + n - seen_head <= size) return;
        full++;
        publish();                                              // (or the consumer waits for us, and we for it)
        while (made + n - (seen_head = head.load(std::memory_order_acquire)) > size) _mm_pause();
    }
    void run() {
        uint64_t at = 0, done = 0, said = 0;                    // done: the end of the last call made
        for (;;) {
            uint64_t t = tail.load(std::memory_order_acquire);
            for (int i = 0; t == at && i < 4000; i++) _mm_pause(), t = tail.load(std::memory_order_acquire);     // (some 20 to 200 us, then asleep)
            if (t == at) { tail.wait(at, std::memory_order_acquire); continue; }
            while (at != t) {
                Packet* p = (Packet*)(buf + at % size);
                const uint32_t kind = p->kind;
                at += p->bytes;
                if (kind == kEnd) return;
                if (kind == kCall) p->run(p + 1), done = at;
#ifdef GIVE_BACK_DATA
                done = at;
#endif
                if (done - said >= 4096) head.store(said = done, std::memory_order_release);                      // (every few KB: the producer's line is left alone meanwhile)
            }
            if (done != said) head.store(said = done, std::memory_order_release);
        }
    }
    const size_t size;
    uint8_t* const buf;
    uint64_t made = 0, told = 0, seen_head = 0, last_call = 0;  // (the producer's own)
    alignas(64) std::atomic<uint64_t> tail{0};
    alignas(64) std::atomic<uint64_t> head{0};
    alignas(64) std::thread consumer;
};
