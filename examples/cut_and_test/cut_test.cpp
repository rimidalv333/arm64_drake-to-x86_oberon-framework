// SPDX-License-Identifier: Apache-2.0
// The real functions out of the real source, against a slow model that is obviously right (docs/13-testing.md 13.1).
//   python3 ../../tools/edit/cut_function.py renderer_piece.cpp piece.inc --between "struct Block" "// The best" --function pick_block --function give_back
//   g++ -std=c++20 -g -fsanitize=address,undefined -I. cut_test.cpp && ./a.out
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <random>
#include <vector>
#include "piece.inc"

int main() {
    constexpr uint64_t kSize = 1 << 20;
    std::mt19937_64 r(5);
    std::vector<Block> blocks = {{0, kSize, true}};
    std::map<uint64_t, uint64_t> model;   // (offset -> size of what is taken, as the caller believes)
    long taken = 0, refused = 0;
    for (long t = 0; t < 300000; t++) {
        if (r() % 100 < 52) {
            const uint64_t align = 256ull << r() % 5, size = (1 + r() % 60) * 256;
            const int i = pick_block(blocks, size, align);
            if (i < 0) {   // refused: is there really no room? Look at every place
                refused++;
                for (uint64_t at = 0; at + size <= kSize; at += align) {
                    auto next = model.lower_bound(at + size);
                    if (next == model.begin() || std::prev(next)->first + std::prev(next)->second <= at) { std::printf("refused %llu, but %llu is free\n", (unsigned long long)size, (unsigned long long)at); return 1; }
                }
                continue;
            }
            const Block b = blocks[i];
            if (b.offset % align || b.size < size) { std::puts("not aligned, or too small"); return 1; }
            for (const auto& [at, n] : model)
                if (b.offset < at + n && at < b.offset + b.size) { std::puts("given twice"); return 1; }
            model[b.offset] = b.size, taken++;
        } else if (!model.empty()) {
            auto it = model.begin();
            std::advance(it, r() % model.size());
            for (int i = 0; i < (int)blocks.size(); i++) if (blocks[i].offset == it->first) { give_back(blocks, i); break; }
            model.erase(it);
        }
        uint64_t sum = 0;
        for (const Block& b : blocks) { if (b.offset != sum) { std::puts("a hole in the list"); return 1; } sum += b.size; }
        if (sum != kSize) { std::puts("memory lost"); return 1; }
    }
    std::printf("%ld taken, %ld refused, nothing given twice, nothing lost\n", taken, refused);
}
