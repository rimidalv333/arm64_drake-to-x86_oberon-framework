// SPDX-License-Identifier: Apache-2.0
// AArch64 instruction forms on Zen 2 (AVX2, FMA3, BMI2, F16C): the ones a lifter gets wrong first, each held against an emulator by a64_forms_test.py (reference/a64-to-zen2.md).
// Integers as uint64_t, vectors as __m128i / __m128. Results are bit exact, NaNs included, for FPCR = 0 (no flush to zero, no default NaN, round to nearest).
#pragma once
#include <immintrin.h>
#include <math.h>
#include <stdint.h>
#include <string.h>

#define A64 static inline __attribute__((always_inline))
typedef struct { uint8_t n, z, c, v; } Flags;

// ---- integer: flags. Written so that clang sees a comparison in a later "b.lt" and makes cmp + jl of it
A64 uint64_t adds64(uint64_t a, uint64_t b, Flags* f) { const uint64_t r = a + b; f->n = r >> 63, f->z = !r, f->c = r < a, f->v = ((a ^ r) & (b ^ r)) >> 63; return r; }
A64 uint32_t adds32(uint32_t a, uint32_t b, Flags* f) { const uint32_t r = a + b; f->n = r >> 31, f->z = !r, f->c = r < a, f->v = ((a ^ r) & (b ^ r)) >> 31; return r; }
A64 uint64_t subs64(uint64_t a, uint64_t b, Flags* f) { const uint64_t r = a - b; f->n = r >> 63, f->z = a == b, f->c = a >= b, f->v = f->n ^ ((int64_t)a < (int64_t)b); return r; }   // (C is "no borrow")
A64 uint32_t subs32(uint32_t a, uint32_t b, Flags* f) { const uint32_t r = a - b; f->n = r >> 31, f->z = a == b, f->c = a >= b, f->v = f->n ^ ((int32_t)a < (int32_t)b); return r; }
A64 uint64_t adcs64(uint64_t a, uint64_t b, Flags* f) {
    const unsigned __int128 t = (unsigned __int128)a + b + f->c;                                                                 // (add, adc)
    const uint64_t r = (uint64_t)t;
    f->n = r >> 63, f->z = !r, f->c = (uint8_t)(t >> 64), f->v = ((a ^ r) & (b ^ r)) >> 63;
    return r;
}
A64 uint64_t sbcs64(uint64_t a, uint64_t b, Flags* f) { return adcs64(a, ~b, f); }
A64 void ccmp64(int cond, uint64_t a, uint64_t b, unsigned nzcv, Flags* f) {
    if (cond) subs64(a, b, f);
    else f->n = nzcv >> 3 & 1, f->z = nzcv >> 2 & 1, f->c = nzcv >> 1 & 1, f->v = nzcv & 1;
}
A64 int cond_ge(const Flags* f) { return f->n == f->v; }
A64 int cond_gt(const Flags* f) { return !f->z && f->n == f->v; }
A64 int cond_hi(const Flags* f) { return f->c && !f->z; }

// ---- integer: the rest
A64 uint64_t udiv64(uint64_t a, uint64_t b) { return b ? a / b : 0; }
A64 uint64_t sdiv64(uint64_t a, uint64_t b) { return !b ? 0 : b == ~0ull ? 0 - a : (uint64_t)((int64_t)a / (int64_t)b); }      // (INT64_MIN / -1 traps on the host)
A64 uint32_t sdiv32(uint32_t a, uint32_t b) { return !b ? 0 : b == ~0u ? 0 - a : (uint32_t)((int32_t)a / (int32_t)b); }
A64 uint64_t umulh64(uint64_t a, uint64_t b) { return (uint64_t)((unsigned __int128)a * b >> 64); }
A64 uint64_t smulh64(uint64_t a, uint64_t b) { return (uint64_t)((__int128)(int64_t)a * (int64_t)b >> 64); }
A64 uint64_t ror64(uint64_t a, unsigned n) { return n &= 63, a >> n | a << (-n & 63); }
A64 uint64_t lslv64(uint64_t a, uint64_t n) { return a << (n & 63); }
A64 uint64_t asrv64(uint64_t a, uint64_t n) { return (uint64_t)((int64_t)a >> (n & 63)); }
A64 uint64_t extr64(uint64_t hi, uint64_t lo, unsigned n) { return n ? lo >> n | hi << (64 - n) : lo; }
A64 uint64_t clz64(uint64_t a) { return _lzcnt_u64(a); }
A64 uint64_t cls64(uint64_t a) { return _lzcnt_u64(a ^ (uint64_t)((int64_t)a >> 1)) - 1; }
A64 uint64_t rbit64(uint64_t a) {                                                                                               // (rev + bits in a byte by pshufb: 5 instructions; scalar masks: 15)
    const __m128i lo = _mm_setr_epi8(0, 8, 4, 12, 2, 10, 6, 14, 1, 9, 5, 13, 3, 11, 7, 15), m = _mm_set1_epi8(15);
    const __m128i v = _mm_cvtsi64_si128((long long)__builtin_bswap64(a));
    return (uint64_t)_mm_cvtsi128_si64(_mm_or_si128(_mm_slli_epi32(_mm_shuffle_epi8(lo, _mm_and_si128(v, m)), 4), _mm_shuffle_epi8(lo, _mm_and_si128(_mm_srli_epi32(v, 4), m))));
}
// UBFM / SBFM / BFM, which all of lsl, lsr, asr, ubfx, sbfx, ubfiz, bfi, bfxil, uxtb, sxtw are: r = immr, s = imms (constants in a lifter: this folds to one or two instructions)
A64 uint64_t ubfm64(uint64_t a, unsigned r, unsigned s) { return s >= r ? _bzhi_u64(a >> r, s - r + 1) : _bzhi_u64(a, s + 1) << (64 - r); }
A64 uint64_t sbfm64(uint64_t a, unsigned r, unsigned s) { return s >= r ? (uint64_t)((int64_t)(a << (63 - s)) >> (63 - s + r)) : (uint64_t)((int64_t)(a << (63 - s)) >> (63 - s)) << (64 - r); }
A64 uint64_t bfm64(uint64_t d, uint64_t a, unsigned r, unsigned s) {
    const uint64_t m = s >= r ? _bzhi_u64(~0ull, s - r + 1) : _bzhi_u64(~0ull, s + 1) << (64 - r);
    return (d & ~m) | ((s >= r ? a >> r : a << (64 - r)) & m);
}

// ---- exclusives: LDXR notes what it read, STXR is a compare and swap against that. (ABA passes. No guest has been seen to depend on it)
typedef struct { uint64_t at, value; int valid; } Exclusive;
A64 uint64_t ldaxr64(const uint64_t* p, Exclusive* e) { const uint64_t v = __atomic_load_n(p, __ATOMIC_ACQUIRE); *e = (Exclusive){(uint64_t)(uintptr_t)p, v, 1}; return v; }
A64 uint32_t stlxr64(uint64_t* p, uint64_t v, Exclusive* e) {
    uint64_t want = e->value;
    const int ok = e->valid && e->at == (uint64_t)(uintptr_t)p && __atomic_compare_exchange_n(p, &want, v, 0, __ATOMIC_SEQ_CST, __ATOMIC_RELAXED);
    e->valid = 0;
    return !ok;                                                                                                                 // (0: stored)
}

// ---- floats: NaNs. The guest: the first signalling operand, quieted; else the first quiet one; made from numbers (inf - inf): 0x7fc00000. The host: its first operand if that is a NaN, whichever
// kind, else the second; made from numbers: 0xffc00000. So the host's result stands unless a lane of it is a NaN, which one test finds
A64 uint32_t bits32(float a) { uint32_t b; memcpy(&b, &a, 4); return b; }
A64 float float32(uint32_t a) { float b; memcpy(&b, &a, 4); return b; }
A64 int is_nan32(uint32_t a) { return (a << 1) > 0xff000000u; }
A64 int is_snan32(uint32_t a) { return is_nan32(a) && !(a & 0x400000); }
static uint32_t nan2(uint32_t a, uint32_t b) { return is_snan32(a) ? a | 0x400000 : is_snan32(b) ? b | 0x400000 : is_nan32(a) ? a : is_nan32(b) ? b : 0x7fc00000u; }
static uint32_t nan3(uint32_t add, uint32_t a, uint32_t b) {                                                                    // (fmadd: the addend is asked first; inf * 0 beside a quiet addend is the default NaN)
    const int inf_zero = ((a << 1) == 0xff000000u && !(b << 1)) || ((b << 1) == 0xff000000u && !(a << 1));
    if (is_snan32(add) || is_snan32(a) || is_snan32(b)) return is_snan32(add) ? add | 0x400000 : nan2(a, b);
    return inf_zero ? 0x7fc00000u : is_nan32(add) ? add : nan2(a, b);
}
static __attribute__((noinline, cold)) __m128 lanes2(__m128 r, __m128 a, __m128 b) {
    uint32_t x[4], y[4], z[4];
    _mm_storeu_ps((float*)x, a), _mm_storeu_ps((float*)y, b), _mm_storeu_ps((float*)z, r);
    for (int i = 0; i < 4; i++) if (is_nan32(z[i])) z[i] = nan2(x[i], y[i]);
    return _mm_loadu_ps((const float*)z);
}
A64 __m128 nans2(__m128 r, __m128 a, __m128 b) { return __builtin_expect(_mm_movemask_ps(_mm_cmpunord_ps(r, r)), 0) ? lanes2(r, a, b) : r; }
A64 __m128 fadd4s(__m128 a, __m128 b) { return nans2(_mm_add_ps(a, b), a, b); }
A64 __m128 fsub4s(__m128 a, __m128 b) { return nans2(_mm_sub_ps(a, b), a, b); }
A64 __m128 fmul4s(__m128 a, __m128 b) { return nans2(_mm_mul_ps(a, b), a, b); }
A64 __m128 fdiv4s(__m128 a, __m128 b) { return nans2(_mm_div_ps(a, b), a, b); }
static __attribute__((noinline, cold)) __m128 lanes3(__m128 r, __m128 d, __m128 a, __m128 b) {
    uint32_t x[4], y[4], z[4], w[4];
    _mm_storeu_ps((float*)x, a), _mm_storeu_ps((float*)y, b), _mm_storeu_ps((float*)z, r), _mm_storeu_ps((float*)w, d);
    for (int i = 0; i < 4; i++) if (is_nan32(z[i])) z[i] = nan3(w[i], x[i], y[i]);
    return _mm_loadu_ps((const float*)z);
}
A64 __m128 fmla4s(__m128 d, __m128 a, __m128 b) {                                                                               // (d + a * b with one rounding; by element: b = _mm_shuffle_ps(m, m, i * 0x55))
    const __m128 r = _mm_fmadd_ps(a, b, d);
    return __builtin_expect(_mm_movemask_ps(_mm_cmpunord_ps(r, r)), 0) ? lanes3(r, d, a, b) : r;
}
// min and max: minps gives its SECOND operand for a NaN and for two zeros. Both orders, joined: min or-ed, max and-ed, is right for -0 and +0
A64 __m128 fmin4s(__m128 a, __m128 b) {
    const __m128 r = _mm_or_ps(_mm_min_ps(a, b), _mm_min_ps(b, a)), u = _mm_cmpunord_ps(a, b);
    return __builtin_expect(_mm_movemask_ps(u), 0) ? lanes2(_mm_blendv_ps(r, _mm_castsi128_ps(_mm_set1_epi32(0x7fc00000)), u), a, b) : r;
}
A64 __m128 fmax4s(__m128 a, __m128 b) {
    const __m128 r = _mm_and_ps(_mm_max_ps(a, b), _mm_max_ps(b, a)), u = _mm_cmpunord_ps(a, b);
    return __builtin_expect(_mm_movemask_ps(u), 0) ? lanes2(_mm_blendv_ps(r, _mm_castsi128_ps(_mm_set1_epi32(0x7fc00000)), u), a, b) : r;
}
static uint32_t maxnm1(uint32_t a, uint32_t b, int min) {                                                                       // (…NM: a quiet NaN beside a number is left out)
    if (is_nan32(a) && !is_snan32(a) && !is_nan32(b)) return b;
    if (is_nan32(b) && !is_snan32(b) && !is_nan32(a)) return a;
    if (is_nan32(a) || is_nan32(b)) return nan2(a, b);
    const float x = float32(a), y = float32(b);
    return x == y ? (min ? a | b : a & b) : (min ? x < y : x > y) ? a : b;
}
static __attribute__((noinline, cold)) __m128 lanesnm(__m128 a, __m128 b, int min) {
    uint32_t x[4], y[4];
    _mm_storeu_ps((float*)x, a), _mm_storeu_ps((float*)y, b);
    for (int i = 0; i < 4; i++) x[i] = maxnm1(x[i], y[i], min);
    return _mm_loadu_ps((const float*)x);
}
A64 __m128 fmaxnm4s(__m128 a, __m128 b) { return __builtin_expect(_mm_movemask_ps(_mm_cmpunord_ps(a, b)), 0) ? lanesnm(a, b, 0) : _mm_and_ps(_mm_max_ps(a, b), _mm_max_ps(b, a)); }
A64 __m128 fminnm4s(__m128 a, __m128 b) { return __builtin_expect(_mm_movemask_ps(_mm_cmpunord_ps(a, b)), 0) ? lanesnm(a, b, 1) : _mm_or_ps(_mm_min_ps(a, b), _mm_min_ps(b, a)); }
A64 void fcmp1s(float a, float b, Flags* f) { *f = a < b ? (Flags){1, 0, 0, 0} : a == b ? (Flags){0, 1, 1, 0} : a > b ? (Flags){0, 0, 1, 0} : (Flags){0, 0, 1, 1}; }

// ---- conversions saturate, and a NaN is 0; cvttps2dq gives 0x80000000 for all of these
A64 __m128i fcvtzs4s(__m128 a) {
    const __m128i r = _mm_cvttps_epi32(a), big = _mm_castps_si128(_mm_cmpge_ps(a, _mm_set1_ps(2147483648.0f)));                 // (too large: 0x80000000 ^ ~0 = 0x7fffffff)
    return _mm_and_si128(_mm_xor_si128(r, big), _mm_castps_si128(_mm_cmpord_ps(a, a)));
}
A64 uint64_t fcvtzs_x_d(double a) { return a != a ? 0 : a >= 9223372036854775808.0 ? 0x7fffffffffffffffull : (uint64_t)_mm_cvttsd_si64(_mm_set_sd(a)); }
A64 uint64_t fcvtzu_x_d(double a) { return !(a > 0) ? 0 : a >= 18446744073709551616.0 ? ~0ull : a >= 9223372036854775808.0 ? (uint64_t)_mm_cvttsd_si64(_mm_set_sd(a - 9223372036854775808.0)) ^ 1ull << 63 : (uint64_t)_mm_cvttsd_si64(_mm_set_sd(a)); }
A64 uint32_t fcvtzu_w_s(float a) { return !(a > 0) ? 0 : a >= 4294967296.0f ? ~0u : (uint32_t)_mm_cvttss_si64(_mm_set_ss(a)); }
A64 uint32_t fcvtms_w_s(float a) { return (uint32_t)_mm_cvtsi128_si32(fcvtzs4s(_mm_floor_ps(_mm_set_ss(a)))); }                  // (floor, then as above)
A64 double ucvtf_d_x(uint64_t a) { return (double)a; }                                                                          // (clang's sequence rounds once: right)

// ---- reciprocal estimates: the architecture's own table, not rcpps. (In a hot loop: 256 entries of 16 bits by m >> 15, for the numbers with an exponent of 1 to 252)
static uint32_t frecpe1s(uint32_t a) {
    const uint32_t sign = a & 0x80000000u; const int e = a >> 23 & 255; uint32_t m = a & 0x7fffff;
    if (is_nan32(a)) return a | 0x400000;
    if (e == 255) return sign;                                                                                                  // (1 / inf)
    if (!(a << 1)) return sign | 0x7f800000u;
    if ((a & 0x7fffffff) < 0x200000) return sign | 0x7f800000u;                                                                 // (too small: overflow, rounded to nearest)
    int ex = e;
    if (!e) { ex = 0; if (!(m & 0x400000)) m <<= 1, ex = -1; m = m << 1 & 0x7fffff; }
    const uint32_t d = 256 + (m >> 15);                                                                                          // (the 9-bit operand, 256 to 511)
    const uint32_t q = (1u << 19) / (d * 2 + 1), est = (q + 1) >> 1;                                                              // (256 to 511)
    int re = 253 - ex; uint32_t frac = (est & 255) << 15;
    if (re == 0) frac = 0x400000 | frac >> 1;
    else if (re == -1) frac = 0x200000 | frac >> 2, re = 0;
    return sign | (uint32_t)re << 23 | frac;
}

// ---- vectors
A64 __m128i tbl1(__m128i t, __m128i i) { return _mm_shuffle_epi8(t, _mm_adds_epu8(i, _mm_set1_epi8(0x70))); }                    // (an index of 16 and up: 0. pshufb wants its bit 7 set for that)
A64 __m128i tbl2(__m128i t, __m128i u, __m128i i) {
    const __m128i up = _mm_sub_epi8(i, _mm_set1_epi8(16));
    return _mm_or_si128(tbl1(t, i), tbl1(u, _mm_or_si128(up, _mm_cmpeq_epi8(_mm_min_epu8(i, _mm_set1_epi8(15)), i))));           // (below 16: not of the second)
}
A64 __m128i cnt16b(__m128i a) {
    const __m128i t = _mm_setr_epi8(0, 1, 1, 2, 1, 2, 2, 3, 1, 2, 2, 3, 2, 3, 3, 4), m = _mm_set1_epi8(15);
    return _mm_add_epi8(_mm_shuffle_epi8(t, _mm_and_si128(a, m)), _mm_shuffle_epi8(t, _mm_and_si128(_mm_srli_epi16(a, 4), m)));
}
A64 __m128i addp4s(__m128i a, __m128i b) { return _mm_hadd_epi32(a, b); }
A64 __m128i uzp1_4s(__m128i a, __m128i b) { return _mm_castps_si128(_mm_shuffle_ps(_mm_castsi128_ps(a), _mm_castsi128_ps(b), 0x88)); }
A64 __m128i trn2_4s(__m128i a, __m128i b) { return _mm_blend_epi32(_mm_shuffle_epi32(a, 0xf5), b, 0xa); }
A64 __m128i sshl4s(__m128i a, __m128i n) {                                                                                       // (by a register: the low BYTE of each lane, signed. Negative: right; far: 0, or the sign)
    const __m128i s = _mm_srai_epi32(_mm_slli_epi32(n, 24), 24);
    return _mm_blendv_epi8(_mm_sllv_epi32(a, s), _mm_srav_epi32(a, _mm_sub_epi32(_mm_setzero_si128(), s)), _mm_srai_epi32(s, 31));
}
A64 __m128i sqdmulh8h(__m128i a, __m128i b) {                                                                                    // (2ab >> 16, saturated: only -1 * -1 needs it)
    const __m128i m = _mm_set1_epi16((short)0x8000), r = _mm_or_si128(_mm_slli_epi16(_mm_mulhi_epi16(a, b), 1), _mm_srli_epi16(_mm_mullo_epi16(a, b), 15));
    return _mm_xor_si128(r, _mm_and_si128(_mm_cmpeq_epi16(a, m), _mm_cmpeq_epi16(b, m)));
}
A64 __m128i sqrdmulh8h(__m128i a, __m128i b) { const __m128i r = _mm_mulhrs_epi16(a, b); return _mm_xor_si128(r, _mm_cmpeq_epi16(r, _mm_set1_epi16((short)0x8000))); }
A64 __m128i uqxtn4h(__m128i a) { return _mm_move_epi64(_mm_packus_epi32(_mm_min_epu32(a, _mm_set1_epi32(0xffff)), _mm_setzero_si128())); }
A64 __m128i cmhi4s(__m128i a, __m128i b) { const __m128i m = _mm_set1_epi32((int)0x80000000); return _mm_cmpgt_epi32(_mm_xor_si128(a, m), _mm_xor_si128(b, m)); }
A64 __m128i umull4s(__m128i a, __m128i b) { const __m128i l = _mm_mullo_epi16(a, b), h = _mm_mulhi_epu16(a, b); return _mm_unpacklo_epi16(l, h); }
A64 uint32_t uaddlv16b(__m128i a) { const __m128i s = _mm_sad_epu8(a, _mm_setzero_si128()); return (uint32_t)(_mm_cvtsi128_si32(s) + _mm_extract_epi16(s, 4)); }
