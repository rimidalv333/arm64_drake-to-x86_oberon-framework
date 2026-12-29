// SPDX-License-Identifier: Apache-2.0
// The rules that keep a title alive in one pool of 12 GB (docs/10-memory.md 10.3). Rules only: no system calls, so that a test can play every case.
//
// One low-priority thread asks the system how much is free, a few times a second (it means walking the memory map: up to 1.5 ms) and calls measured(). Whoever takes a large piece says
// so with take() BEFORE taking it: the number is never older than the last large allocation. The renderer asks room() before each new thing and tick() once a frame.
//
// Learned the hard way:
//  - An area's first frames take 400 MB. With a number that is a quarter of a second old, the guard closed the title although all was well.
//  - The parachute goes first. A guard that decides to give up at the same look at which its reserve would have saved it is worth nothing.
//  - Everything that is freed is really free only frames later (the GPU still reads it). Do not panic twice for the same shortage.
#pragma once
#include <atomic>
#include <cstdint>

namespace guard {
constexpr int64_t kMB = 1 << 20;
struct Limits {
    int64_t reserve = 768 * kMB;       // kept for the title's next large allocation; below it new things are made smaller
    int64_t emergency = 384 * kMB;     // below it: drop what is not in use
    int64_t closing = 192 * kMB;       // below it for `patience_ms` with the parachute gone: save and close
    int64_t last = 64 * kMB;           // below it at any time with the parachute gone: close now
    int64_t parachute = 128 * kMB;     // held from the start, handed back first
    int patience_ms = 2000;
};
enum class Room { plenty, small_only, none };          // what a new texture may be
enum class Do { nothing, drop_unused, release_parachute, save_and_close };

class Guard {
public:
    explicit Guard(Limits l = {}) : lim(l) {}
    // the free number of the system, on its thread. `taken_since` is what take() had counted when the walk began: those may or may not be in the number
    int64_t begin_measure() const { return pending.load(std::memory_order_acquire); }
    void measured(int64_t free_bytes, int64_t pending_at_begin) {
        free_now.store(free_bytes, std::memory_order_release);
        pending.fetch_sub(pending_at_begin, std::memory_order_acq_rel);   // (what was taken while it walked stays counted until the next walk)
    }
    void take(int64_t bytes) { pending.fetch_add(bytes, std::memory_order_acq_rel); }
    int64_t free_bytes() const { return free_now.load(std::memory_order_acquire) - pending.load(std::memory_order_acquire); }

    // may something new of this size be made, and how large?
    Room room(int64_t bytes, bool title_is_loading = false) const {
        const int64_t left = free_bytes() - bytes;
        if (left < lim.emergency) return Room::none;
        return left < lim.reserve + (title_is_loading ? lim.reserve / 2 : 0) ? Room::small_only : Room::plenty;
    }
    // once a frame, one thread
    Do tick(int64_t now_ms) {
        const int64_t f = free_bytes();
        if (f >= lim.emergency) { low_since = -1; dropped_at = -1; return Do::nothing; }
        if (f < lim.emergency && (dropped_at < 0 || now_ms - dropped_at > 500)) { dropped_at = now_ms; return Do::drop_unused; }
        if (f < lim.closing && !parachute_gone) { parachute_gone = true; low_since = -1; return Do::release_parachute; }
        if (!parachute_gone) return Do::nothing;
        if (f < lim.last) return Do::save_and_close;
        if (f >= lim.closing) { low_since = -1; return Do::nothing; }
        if (low_since < 0) low_since = now_ms;
        return now_ms - low_since >= lim.patience_ms ? Do::save_and_close : Do::nothing;
    }
    void parachute_back() { parachute_gone = false; }      // (taken again once there is plenty: reserve + twice its size)
    bool wants_parachute() const { return parachute_gone && free_bytes() > lim.reserve + 2 * lim.parachute; }
private:
    Limits lim;
    std::atomic<int64_t> free_now{0}, pending{0};
    int64_t low_since = -1, dropped_at = -1;
    bool parachute_gone = false;
};
}   // namespace guard
