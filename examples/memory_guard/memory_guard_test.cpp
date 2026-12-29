// SPDX-License-Identifier: Apache-2.0
//   g++ -std=c++20 -O2 memory_guard_test.cpp && ./a.out
#include <cstdio>
#include <random>
#include "memory_guard.h"
using namespace guard;
static int bad;
#define CHECK(x) do { if (!(x)) { bad++; std::printf("FAILED line %d: %s\n", __LINE__, #x); } } while (0)

// a pool of memory, a look at it four times a second, and what the guard asks for is done two frames later
struct World {
    Guard g;
    int64_t pool, unused, ms = 0, freed_at = -1, freeing = 0;
    int drops = 0, chutes = 0;
    bool closed = false;
    World(int64_t p, int64_t u) : pool(p), unused(u) { g.measured(pool, 0); }
    void frame(int64_t taken) {
        if (taken) g.take(taken), pool -= taken;
        if (freed_at >= 0 && ms >= freed_at) pool += freeing, freeing = 0, freed_at = -1;
        if (ms % 250 < 17) { const int64_t p = g.begin_measure(); g.measured(pool, p); }
        switch (g.tick(ms)) {
        case Do::drop_unused: drops++, freeing += unused, unused = 0, freed_at = ms + 34; break;
        case Do::release_parachute: chutes++, pool += 128 * kMB; break;
        case Do::save_and_close: closed = true; break;
        default: break;
        }
        ms += 17;
    }
};
int main() {
    {   // an area is loaded: 400 MB in a few frames, from 1 GB. Nothing may happen, and new textures get small for a while
        World w(1000 * kMB, 200 * kMB);
        CHECK(w.g.room(4 * kMB) == Room::plenty);
        for (int i = 0; i < 8; i++) w.frame(50 * kMB);
        CHECK(w.g.room(4 * kMB) == Room::small_only && !w.drops && !w.closed);
    }
    {   // tighter: 700 MB free, 500 taken. What is unused goes, and that is enough
        World w(700 * kMB, 400 * kMB);
        for (int i = 0; i < 200; i++) w.frame(i < 10 ? 50 * kMB : 0);
        CHECK(w.drops >= 1 && !w.closed && w.pool > 384 * kMB);
    }
    {   // nothing unused is left: the parachute saves it
        World w(420 * kMB, 0);
        for (int i = 0; i < 400; i++) w.frame(i < 5 ? 50 * kMB : 0);
        CHECK(w.chutes == 1 && !w.closed);
    }
    {   // a real leak: the title closes itself before the console does
        World w(900 * kMB, 100 * kMB);
        int i = 0;
        for (; i < 20000 && !w.closed; i++) w.frame(1 * kMB);
        CHECK(w.closed && w.chutes == 1 && w.pool > 0);
        std::printf("a leak of 1 MB a frame: closed with %lld MB free\n", (long long)(w.pool / kMB));
    }
    {   // takings are counted at once, and never twice for good, whatever the order of looks and takings
        std::mt19937 r(3);
        Guard g;
        int64_t pool = 4000 * kMB;
        g.measured(pool, 0);
        for (int i = 0; i < 200000; i++) {
            const int64_t t = (int64_t)(r() % 8) * kMB;
            if (r() % 3) g.take(t), pool -= t;
            else if (r() % 2) pool += t;                      // (something freed: known at the next look)
            if (r() % 4 == 0) {
                const int64_t p = g.begin_measure(), seen = pool;
                if (r() % 2) g.take(kMB), pool -= kMB;        // (taken while the look runs)
                g.measured(seen, p);
                CHECK(g.free_bytes() == pool);
            }
            CHECK(g.free_bytes() <= pool);                    // (never believes in more than there is)
            if (bad > 5) return 1;
        }
    }
    std::puts(bad ? "memory_guard: FAILED" : "memory_guard: ok");
    return bad != 0;
}
