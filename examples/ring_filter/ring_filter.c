// SPDX-License-Identifier: Apache-2.0
// A guest's filter loop, eight taps at a time, without rewriting the lifted function.
//
// Titles run sound through circular FIR filters, one tap at a time: load a coefficient, load a sample, step the index back, wrap it, multiply and add. Lifted, one tap is some 40
// instructions with a NaN test and a poll. In the reference port the analysis of the microphone (513, 513 and 1,025 taps for every sample, on a low-priority sound thread) filled
// its core for as long as a loud note lasted, and the frame rate fell from 60 to between 30 and 50. chulinx found the cause (longshot-oberon issue 84).
//
// Two things to copy:
//   - the sum itself: from the newest sample down to the ring's start, then down from its end, each run with reversed loads;
//   - where the call goes. A patch puts it in front of the loop. It does all the taps but the last and leaves the counter, the index and the sum as the loop has them there. The loop
//     then does the last tap: every register and flag it leaves behind is its own, nobody has to work out which of them are read later, and switched off the call does nothing.
// The order of the additions differs, so the last bits do, too: at most one step of the 16-bit result. Fine for sound, not for a value the title compares for equality.
//
//   gcc -O2 -mavx2 -mfma ring_filter.c -lm && ./a.out
#include <immintrin.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

// the sum over k < n of coef[k] * ring[(at - k) mod taps]
static float ring_dot(const float *coef, const float *ring, uint32_t at, uint32_t taps, uint32_t n) {
    const __m256i back = _mm256_setr_epi32(7, 6, 5, 4, 3, 2, 1, 0);
    __m256 a = _mm256_setzero_ps(), b = a, c = a, d = a;      // (four sums: a fused multiply-add takes five cycles, and two begin in each)
    float rest = 0;
    for (uint32_t k = 0; k < n; at = taps - 1) {
        uint32_t run = at + 1 < n - k ? at + 1 : n - k;
        const float *r = ring + at + 1, *q = coef + k;        // (r: behind the newest sample of the run)
        k += run;
#define EIGHT(sum, i) sum = _mm256_fmadd_ps(_mm256_permutevar8x32_ps(_mm256_loadu_ps(r - 8 - (i)), back), _mm256_loadu_ps(q + (i)), sum)
        for (; run >= 32; run -= 32, r -= 32, q += 32) { EIGHT(a, 0); EIGHT(b, 8); EIGHT(c, 16); EIGHT(d, 24); }
        for (; run >= 8; run -= 8, r -= 8, q += 8) EIGHT(a, 0);
        for (; run; run--, r--, q++) rest = fmaf(r[-1], *q, rest);
    }
    a = _mm256_add_ps(_mm256_add_ps(a, b), _mm256_add_ps(c, d));
    float e[8];
    _mm256_storeu_ps(e, a);
    return ((e[0] + e[1]) + (e[2] + e[3])) + ((e[4] + e[5]) + (e[6] + e[7])) + rest;
}

typedef struct { uint64_t count, at, last; uint32_t sum; } Regs;       // (the loop's registers: tap counter, ring index, address of the sample read last, the sum's bits)

// what the patch inserts in front of the loop
static void all_but_the_last(const float *coef, const float *ring, Regs *r, uint32_t taps) {
    if (r->count || r->at >= taps || r->sum) return;                    // (not as expected: the loop does it all)
    const float f = ring_dot(coef, ring, (uint32_t)r->at, taps, taps - 1);
    memcpy(&r->sum, &f, 4);
    r->count = taps - 1;
    r->at = r->at + 1 == taps ? 0 : r->at + 1;
}
// the guest's loop, as a lifter writes it
static void loop(const float *coef, const float *ring, Regs *r, uint32_t taps) {
    do {
        const uint32_t i = r->at < taps ? (uint32_t)r->at : 0;
        float s; memcpy(&s, &r->sum, 4);
        s = fmaf(ring[i], coef[r->count], s), memcpy(&r->sum, &s, 4);
        r->last = i, r->at = r->at ? r->at - 1 : taps - 1;
    } while (++r->count != taps);
}

int main(void) {
    static float coef[1025], ring[1025];
    uint32_t seed = 1; long bad = 0, runs = 0; double worst = 0;
    for (int round = 0; round < 12; round++) {
        const uint32_t taps = round & 1 ? 1025 : 513;
        for (uint32_t k = 0; k < taps; k++) {
            const double x = (double)k - taps / 2, f = 0.01 + 0.01 * round;
            coef[k] = (float)((x != 0 ? sin(2 * M_PI * f * x) / (M_PI * x) : 2 * f) * (0.54 - 0.46 * cos(2 * M_PI * k / (taps - 1))));
            ring[k] = (float)(int16_t)((seed = seed * 1103515245u + 12345u) >> 16) / 32768.0f;
        }
        for (uint32_t at = 0; at < taps; at++, runs++) {
            Regs a = {0, at, 0, 0}, b = a;
            loop(coef, ring, &a, taps);
            all_but_the_last(coef, ring, &b, taps), loop(coef, ring, &b, taps);
            float x, y; memcpy(&x, &a.sum, 4), memcpy(&y, &b.sum, 4);
            const double d = fabs((double)x - y) * 32768;
            worst = d > worst ? d : worst;
            bad += a.count != b.count || a.at != b.at || a.last != b.last || d > 0.5;
        }
    }
    struct timespec t[3]; volatile uint32_t keep = 0;
    for (int which = 0; which < 2; which++) {
        clock_gettime(CLOCK_MONOTONIC, &t[which]);
        for (int i = 0; i < 20000; i++) { Regs r = {0, (uint64_t)i % 1025, 0, 0}; if (which) all_but_the_last(coef, ring, &r, 1025); loop(coef, ring, &r, 1025); keep += r.sum; }
    }
    clock_gettime(CLOCK_MONOTONIC, &t[2]);
#define NS(i) ((t[i + 1].tv_sec - t[i].tv_sec) * 1e9 + (double)(t[i + 1].tv_nsec - t[i].tv_nsec)) / 20000
    printf("%ld runs, %ld wrong, at most %.3f of a 16-bit step apart; 1,025 taps in %.0f ns, one by one %.0f\n", runs, bad, worst, NS(1), NS(0));
    return bad != 0;
}
