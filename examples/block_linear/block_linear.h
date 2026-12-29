// SPDX-License-Identifier: Apache-2.0
// The guest GPU's texture storage (docs/06-replay.md 6.4): 2D, array layers and mips; sizes as the console computes them, because the title allocates by them.
//   GOB: 64 bytes x 8 rows = 512 bytes.   Block: 1 GOB wide, H = 1 << h GOBs high.   Blocks run left to right, then down.
// Widths are in bytes and heights in rows of TEXEL BLOCKS (a BC or ASTC image of 1024 x 1024 with 4x4 blocks: 256 rows of 256 * 16 bytes).
#pragma once
#include <immintrin.h>
#include <algorithm>
#include <cstdint>
#include <cstring>

namespace block_linear {

struct Surface { uint32_t width, height, layers, levels, bytes_per_block, block_w = 1, block_h = 1; int packaged_h = -1; };   // (packaged_h: log2 GOBs from a packaged texture's layout byte)
struct Level { uint64_t offset, size; uint32_t width_bytes, rows, h; };

inline uint32_t up(uint32_t a, uint32_t b) { return (a + b - 1) / b; }
inline uint32_t mip(uint32_t v, uint32_t l) { return std::max(1u, l < 32 ? v >> l : 0u); }
inline uint32_t auto_block_height(uint32_t rows) {              // (rows * 1.5, in GOBs, rounded down to a power of two, 16 at most)
    const uint32_t gobs = (rows + rows / 2) / 8;
    return gobs >= 16 ? 4 : 31 - __builtin_clz(gobs | 1);
}
inline uint32_t level_block_height(uint32_t h, uint32_t rows) { while (h && (8u << (h - 1)) >= rows) h--; return h; }
inline Level level_of(const Surface& s, uint32_t level) {       // (inside a layer)
    const uint32_t h0 = s.packaged_h >= 0 ? (uint32_t)s.packaged_h : auto_block_height(up(s.height, s.block_h));
    Level r{};
    for (uint32_t l = 0;; l++) {
        r.width_bytes = up(mip(s.width, l), s.block_w) * s.bytes_per_block, r.rows = up(mip(s.height, l), s.block_h), r.h = level_block_height(h0, r.rows);
        r.size = (uint64_t)up(r.width_bytes, 64) * up(r.rows, 8u << r.h) * (512ull << r.h);
        if (l == level) return r;
        r.offset += r.size;
    }
}
inline uint64_t layer_stride(const Surface& s) {                // (whole blocks of level 0)
    const Level last = level_of(s, s.levels - 1), first = level_of(s, 0);
    const uint64_t block = 512ull << first.h, n = last.offset + last.size;
    return s.layers > 1 ? (n + block - 1) / block * block : n;
}
// where byte column x, row y of a level lies
inline uint64_t offset_of(uint32_t x, uint32_t y, uint32_t width_bytes, uint32_t h) {
    const uint32_t H = 1u << h, gy = y / 8;
    const uint64_t block = (uint64_t)(gy / H) * up(width_bytes, 64) + x / 64;
    return ((block << h) + gy % H) * 512 + ((x & 32) << 3 | (y & 6) << 5 | (x & 16) << 1 | (y & 1) << 4 | (x & 15));
}

// a whole GOB <-> 8 rows of 64 bytes. In a GOB, 32 bytes hold two rows of a 16-byte column, and 64 bytes a 32-byte-wide pair of rows
inline void gob_to_rows(const uint8_t* gob, uint8_t* rows, size_t pitch) {
    for (uint32_t p = 0; p < 4; p++) {                          // (rows 2p and 2p + 1)
        const __m256i a = _mm256_loadu_si256((const __m256i*)(gob + p * 64)), b = _mm256_loadu_si256((const __m256i*)(gob + p * 64 + 32));
        const __m256i c = _mm256_loadu_si256((const __m256i*)(gob + 256 + p * 64)), d = _mm256_loadu_si256((const __m256i*)(gob + 256 + p * 64 + 32));
        uint8_t *r0 = rows + 2 * p * pitch, *r1 = r0 + pitch;
        _mm256_storeu_si256((__m256i*)r0, _mm256_permute2x128_si256(a, b, 0x20)), _mm256_storeu_si256((__m256i*)(r0 + 32), _mm256_permute2x128_si256(c, d, 0x20));
        _mm256_storeu_si256((__m256i*)r1, _mm256_permute2x128_si256(a, b, 0x31)), _mm256_storeu_si256((__m256i*)(r1 + 32), _mm256_permute2x128_si256(c, d, 0x31));
    }
}
inline void rows_to_gob(const uint8_t* rows, size_t pitch, uint8_t* gob) {
    for (uint32_t p = 0; p < 4; p++) {
        const uint8_t *r0 = rows + 2 * p * pitch, *r1 = r0 + pitch;
        for (uint32_t half = 0; half < 2; half++) {
            const __m256i a = _mm256_loadu_si256((const __m256i*)(r0 + half * 32)), b = _mm256_loadu_si256((const __m256i*)(r1 + half * 32));
            uint8_t* to = gob + half * 256 + p * 64;
            _mm256_storeu_si256((__m256i*)to, _mm256_permute2x128_si256(a, b, 0x20)), _mm256_storeu_si256((__m256i*)(to + 32), _mm256_permute2x128_si256(a, b, 0x31));
        }
    }
}
// rows [y0, y1) of a level to linear memory (rows[0] is y0's). y0 a multiple of 8: a worker takes a stripe
inline void unswizzle(const uint8_t* level, const Level& l, uint32_t y0, uint32_t y1, uint8_t* out, size_t pitch) {
    for (uint32_t y = y0; y < y1; y += 8)
        for (uint32_t x = 0; x < l.width_bytes; x += 64) {
            const uint8_t* gob = level + offset_of(x, y, l.width_bytes, l.h);
            uint8_t* to = out + (size_t)(y - y0) * pitch + x;
            if (y + 8 <= y1 && x + 64 <= l.width_bytes) { gob_to_rows(gob, to, pitch); continue; }
            alignas(32) uint8_t t[512];                         // (an edge: only what is inside)
            gob_to_rows(gob, t, 64);
            for (uint32_t r = 0; r < std::min(8u, y1 - y); r++) std::memcpy(to + r * pitch, t + r * 64, std::min(64u, l.width_bytes - x));
        }
}
}   // namespace block_linear
