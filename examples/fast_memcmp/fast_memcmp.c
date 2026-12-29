/* SPDX-License-Identifier: Apache-2.0
   memcmp in whole registers at every size, without a loop over bytes. The PS5's own compares byte by byte (a vectorised one was measured 5 to 6 times faster there), and a renderer compares its state for every draw (docs/05-host.md 5.1).

   What does not fill a register is compared with the first and the last register's worth, which overlap in the middle. So nothing is read past either end, and a short compare has no loop at all:
       32 bytes and more   128 a step with one branch, then 32 a step, then the last 32
       16 to 31, 8 to 15   the first 16 (8) and the last 16 (8)
       4 to 7, 1 to 3      both ends packed into one 64-bit word
   The result is the difference of the first unequal bytes, as from a loop over bytes: code that uses more than the sign keeps working.

   Bind it to the names memcmp and bcmp of the whole executable with hidden symbols, so that the driver and every library linked in use it too:
       __attribute__((visibility("hidden"), alias("fast_memcmp"))) int memcmp(const void *, const void *, size_t);
   Compile this file with -fno-builtin: a compiler may turn comparisons into a call to memcmp, and then the function calls itself.

     cc -O2 -mavx2 -fno-builtin -DTEST fast_memcmp.c && ./a.out      */
#include <immintrin.h>
#include <stddef.h>
#include <stdint.h>

static inline uint64_t load8(const uint8_t *p) { uint64_t v; __builtin_memcpy(&v, p, 8); return v; }
static inline uint64_t load4(const uint8_t *p) { uint32_t v; __builtin_memcpy(&v, p, 4); return v; }
static inline uint64_t both_ends(const uint8_t *p, size_t n) {  /* 1 to 7 bytes as one word, the first byte lowest */
    return n >= 4 ? load4(p) | load4(p + n - 4) << 32 : (uint64_t)p[0] | (uint64_t)p[n / 2] << 8 | (uint64_t)p[n - 1] << 16;
}
static inline int by_word(uint64_t x, uint64_t y) {             /* little-endian: the lowest bit that differs is in the first byte that differs */
    if (x == y) return 0;
    const int shift = __builtin_ctzll(x ^ y) & 56;
    return (int)(x >> shift & 255) - (int)(y >> shift & 255);
}
static inline uint32_t unequal16(const uint8_t *a, const uint8_t *b) {      /* one bit for each unequal byte */
    return 0xffffu ^ (uint32_t)_mm_movemask_epi8(_mm_cmpeq_epi8(_mm_loadu_si128((const __m128i *)a), _mm_loadu_si128((const __m128i *)b)));
}
static inline __m256i xor32(const uint8_t *a, const uint8_t *b) { return _mm256_xor_si256(_mm256_loadu_si256((const __m256i *)a), _mm256_loadu_si256((const __m256i *)b)); }

static int compare_long(const uint8_t *a, const uint8_t *b, size_t n) {
    const size_t last = n - 32;
    size_t at = 0;
    while (n - at >= 128) {
        const __m256i lo = _mm256_or_si256(xor32(a + at, b + at), xor32(a + at + 32, b + at + 32));
        const __m256i hi = _mm256_or_si256(xor32(a + at + 64, b + at + 64), xor32(a + at + 96, b + at + 96));
        const __m256i any = _mm256_or_si256(lo, hi);
        if (!_mm256_testz_si256(any, any)) break;               /* (the steps of 32 below find which) */
        at += 128;
    }
    for (;;) {
        if (at > last) at = last;
        const __m256i d = xor32(a + at, b + at);
        if (!_mm256_testz_si256(d, d)) {
            const uint32_t equal = (uint32_t)_mm256_movemask_epi8(_mm256_cmpeq_epi8(d, _mm256_setzero_si256()));
            at += (size_t)__builtin_ctz(~equal);
            return (int)a[at] - (int)b[at];
        }
        if (at == last) return 0;
        at += 32;
    }
}

int fast_memcmp(const void *pa, const void *pb, size_t n) {
    const uint8_t *a = pa, *b = pb;
    if (n >= 32) return compare_long(a, b, n);
    if (n >= 16) {
        const uint32_t m = unequal16(a, b) | unequal16(a + n - 16, b + n - 16) << (n - 16);
        const int k = m ? __builtin_ctz(m) : 0;
        return (int)a[k] - (int)b[k];
    }
    if (n >= 8) {
        const int head = by_word(load8(a), load8(b));
        return head ? head : by_word(load8(a + n - 8), load8(b + n - 8));
    }
    return n ? by_word(both_ends(a, n), both_ends(b, n)) : 0;
}

#ifdef TEST
#include <stdio.h>
#include <stdlib.h>
#include <sys/mman.h>
#define PAGE 4096
static int plain(const uint8_t *a, const uint8_t *b, size_t n) { for (size_t i = 0; i < n; i++) if (a[i] != b[i]) return (int)a[i] - (int)b[i]; return 0; }
int main(void) {
    /* two pages with a page nobody may read before and behind each. The buffers touch one end or the other: a byte too far is a crash */
    uint8_t *m = mmap(0, 5 * PAGE, PROT_NONE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    mprotect(m + PAGE, PAGE, PROT_READ | PROT_WRITE), mprotect(m + 3 * PAGE, PAGE, PROT_READ | PROT_WRITE);
    long bad = 0;
    for (long t = 0; t < 2000000; t++) {
        const size_t n = (size_t)(rand() % (t & 1 ? 600 : 40)), at = t & 2 ? 0 : PAGE - n;
        uint8_t *a = m + PAGE + at, *b = m + 3 * PAGE + at;
        for (size_t i = 0; i < n; i += 1 + (size_t)(rand() % 40)) a[i] = (uint8_t)rand();
        for (size_t i = 0; i < n; i++) b[i] = a[i];
        for (int k = n ? rand() % 3 : 0; k > 0; k--) b[(size_t)rand() % n] ^= (uint8_t)(1 << rand() % 8);
        bad += fast_memcmp(a, b, n) != plain(a, b, n);
    }
    printf("fast_memcmp: %ld wrong answers\n", bad);
    return bad != 0;
}
#endif
