// SPDX-License-Identifier: Apache-2.0
//   g++ -std=c++20 -O2 page_windows_test.cpp && ./a.out
#include <cstdio>
#include <random>
#include "page_windows.h"
using namespace guest_pages;
static int bad;
#define CHECK(x) do { if (!(x)) { bad++; std::printf("FAILED line %d: %s\n", __LINE__, #x); } } while (0)
int main() {
    Windows w{{4, 5, 6, 15}};                                          // (as in guest_pages.glsl)
    std::vector<uint64_t> table(w.miss() + 1, 0);
    const uint64_t zeros = 0x7000000000ull;                           // (the device address of a page of zeros)
    for (auto& e : table) e = zeros;
    struct Pool { uint64_t guest, size, device; } pools[] = {{0x400000000ull, 6ull << 30, 0x100000000ull}, {0x5ff000000ull, 32u << 20, 0x900000000ull}, {0xf00000000ull, 256u << 20, 0xb00000000ull}};
    pools[0].size = 0x5ff000000ull - pools[0].guest;                  // (one behind the other, the second across a 4 GB line)
    for (const Pool& p : pools) { CHECK(w.covers(p.guest, p.size)); map(table, w, p.guest, p.size, p.device); }
    std::mt19937_64 r(1);
    for (int i = 0; i < 3000000; i++) {                                // (addresses in EVERY 4 GB step, also where nothing is)
        const uint64_t a = r() % (80ull << 30);
        uint64_t want = zeros + (a & 0xfff);
        for (const Pool& p : pools) if (a >= p.guest && a < p.guest + p.size) want = p.device + (a - p.guest);
        const uint64_t got = table[w.entry(a)] + (a & 0xfff);
        if (got != want) { std::printf("address %#llx: %#llx instead of %#llx\n", (unsigned long long)a, (unsigned long long)got, (unsigned long long)want); return 1; }
    }
    CHECK(!w.covers(0x1000000000ull, 4096));                          // (64 GB: where another platform's heap was)
    CHECK(!w.covers(0x6fffff000ull, 8192));                           // (begins inside, ends outside)
    Windows open{{4}};
    CHECK(open.open_for(0x4f0000000ull, 1ull << 30, 2) && open.high.size() == 2 && !open.open_for(0x900000000ull, 4096, 2));
    std::printf("page windows: %s, table %llu MB\n", bad ? "FAILED" : "ok", (unsigned long long)(w.table_bytes() >> 20));
    return bad != 0;
}
