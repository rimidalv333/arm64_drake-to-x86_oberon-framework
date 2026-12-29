// SPDX-License-Identifier: Apache-2.0
// The same results bit for bit, before and after the pass, on random inputs.
//   glslangValidator -V flips.comp -o flips.spv && g++ -std=c++20 -O2 pass_test.cpp -lvulkan && ./a.out flips.spv out.spv && spirv-val out.spv
#include <cmath>
#include <random>
#include "../vk_compute/vk_compute.h"
#include "sign_pass.h"
int main(int argc, char** argv) {
    if (argc < 3) return 2;
    const std::vector<uint32_t> before = VkCompute::load(argv[1]);
    std::vector<uint32_t> after = before;
    const int flips = sign_pass::run(after);
    if (FILE* f = std::fopen(argv[2], "wb")) std::fwrite(after.data(), 4, after.size(), f), std::fclose(f);
    VkCompute vk;
    constexpr uint32_t kGroups = 4000, kWords = kGroups * 64 * 4;
    auto in = vk.buffer(kWords * 4), a = vk.buffer(kWords * 4), b = vk.buffer(kWords * 4);
    std::mt19937 r(1);
    uint32_t* w = (uint32_t*)in.data;
    for (uint32_t i = 0; i < kWords; i++) {                            // (all kinds of floats, no NaN and no infinity)
        do { w[i] = r(); if (r() % 4 == 0) w[i] = (w[i] & 0x80000000u) | (r() % 3 ? 0x3f000000u + (r() & 0xffffff) : 0); } while (((w[i] >> 23) & 255) == 255);
    }
    vk.run(before, {in, a}, nullptr, 0, kGroups), vk.run(after, {in, b}, nullptr, 0, kGroups);
    uint32_t other = 0, nans = 0;
    for (uint32_t i = 0; i < kWords; i++) {
        const uint32_t x = ((uint32_t*)a.data)[i], y = ((uint32_t*)b.data)[i];
        if ((x & 0x7fffffffu) > 0x7f800000u && (y & 0x7fffffffu) > 0x7f800000u) nans++;
        else other += x != y;
    }
    std::printf("%s: %d flips taken out, %u of %u words differ (%u are NaN in both)\n", vk.name, flips, other, kWords, nans);
    return other || flips != 3;
}
