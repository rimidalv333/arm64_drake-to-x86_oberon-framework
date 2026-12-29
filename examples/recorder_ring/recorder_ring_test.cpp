// SPDX-License-Identifier: Apache-2.0
//   g++ -std=c++20 -O2 -mavx2 -pthread recorder_ring_test.cpp && ./a.out
#include <chrono>
#include <cstdio>
#include <random>
#include "recorder_ring.h"
int main() {
    uint64_t seen = 0, sum = 0, want = 0, wrong = 0;
    double ns = 0;
    {
        RecorderRing ring(32 << 10);
        std::mt19937_64 r(3);
        const auto t0 = std::chrono::steady_clock::now();
        constexpr int kCalls = 1500000;
        for (int i = 0; i < kCalls; i++) {
            uint64_t data[2][64];
            const uint32_t n = (uint32_t)(r() % 4 ? r() % 8 : r() % 64), m = (uint32_t)(r() % 3 ? 0 : r() % 64);
            for (uint32_t k = 0; k < n; k++) want += data[0][k] = r();
            for (uint32_t k = 0; k < m; k++) want += data[1][k] = r();
            const uint64_t *p = n ? ring.copy(data[0], n) : nullptr, *q = m ? ring.copy(data[1], m) : nullptr;       // (two arrays for one call)
            ring.call([&, p, q, n, m, i] {
                wrong += seen++ != (uint64_t)i;
                for (uint32_t k = 0; k < n; k++) sum += p[k];
                for (uint32_t k = 0; k < m; k++) sum += q[k];
            });
            if (r() % 3000 == 0) { ring.settle(); if (seen != (uint64_t)i + 1) wrong++; }
        }
        ring.settle();
        ns = std::chrono::duration<double, std::nano>(std::chrono::steady_clock::now() - t0).count() / kCalls;
        if (seen != kCalls) wrong++;
        std::printf("ring: %llu calls, %.0f ns each with their making, full %llu times, ", (unsigned long long)seen, ns, (unsigned long long)ring.full);
        std::this_thread::sleep_for(std::chrono::milliseconds(50));                                                   // (the consumer sleeps now: the end must wake it)
    }
    std::printf("%s\n", wrong || sum != want ? "FAILED" : "in order, nothing lost");
    return wrong || sum != want;
}
