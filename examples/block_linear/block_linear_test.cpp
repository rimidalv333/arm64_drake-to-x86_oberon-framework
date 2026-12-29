// SPDX-License-Identifier: Apache-2.0
//   g++ -std=c++20 -O2 -mavx2 block_linear_test.cpp && ./a.out
#include <chrono>
#include <cstdio>
#include <random>
#include <vector>
#include "block_linear.h"
using namespace block_linear;
int main() {
    std::mt19937 r(1);
    for (int t = 0; t < 400; t++) {
        Surface s{1 + (uint32_t)r() % 700, 1 + (uint32_t)r() % 700, 1 + (uint32_t)r() % 3, 1 + (uint32_t)r() % 9, 1u << r() % 5};
        if (r() % 3 == 0) s.block_w = s.block_h = 4 + r() % 5, s.bytes_per_block = 16;
        if (r() % 4 == 0) s.packaged_h = (int)(r() % 6);
        std::vector<uint8_t> store(layer_stride(s)), seen(store.size());
        for (auto& b : store) b = (uint8_t)r();
        uint64_t end = 0;
        for (uint32_t l = 0; l < s.levels; l++) {
            const Level lv = level_of(s, l);
            if (lv.offset != end || lv.offset + lv.size > store.size()) { std::puts("levels overlap or leave the layer"); return 1; }
            end = lv.offset + lv.size;
            std::vector<uint8_t> out((size_t)lv.width_bytes * lv.rows);
            unswizzle(store.data() + lv.offset, lv, 0, lv.rows, out.data(), lv.width_bytes);
            for (uint32_t y = 0; y < lv.rows; y++)
                for (uint32_t x = 0; x < lv.width_bytes; x++) {
                    const uint64_t at = lv.offset + offset_of(x, y, lv.width_bytes, lv.h);
                    if (at >= end || seen[at]++) { std::puts("two texels in one place, or outside the level"); return 1; }
                    if (out[(size_t)y * lv.width_bytes + x] != store[at]) { std::puts("the fast way and the formula differ"); return 1; }
                }
        }
    }
    alignas(32) uint8_t a[512], b[512], c[512];
    for (auto& x : a) x = (uint8_t)r();
    gob_to_rows(a, b, 64), rows_to_gob(b, 64, c);
    if (std::memcmp(a, c, 512)) { std::puts("a GOB does not come back"); return 1; }
    const Surface big{4096, 4096, 1, 1, 4};
    const Level lv = level_of(big, 0);
    std::vector<uint8_t> store(lv.size, 7), out((size_t)lv.width_bytes * lv.rows);
    const auto t0 = std::chrono::steady_clock::now();
    unswizzle(store.data(), lv, 0, lv.rows, out.data(), lv.width_bytes);
    const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
    std::printf("block linear: ok, %.1f GB/s on one core\n", (double)lv.size / 1e6 / ms);
}
