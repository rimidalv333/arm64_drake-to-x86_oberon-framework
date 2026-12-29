#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Instruction forms against an emulator: the C a lifter writes for a form, run on random states beside the instruction itself.
    pip install unicorn;  python3 a64_forms_test.py [states=20000] [--words: check the instruction words with clang]
Add a line to FORMS for each form you lift: the instruction, its word, and the C with X(n), W(n) (writes clear the upper half), V(n), S(n), D(n), F (the flags). Registers 1 to 3 are the operands, 0 the result.
The first difference of a form is printed with its operands: that is usually enough to see the rule that was missed. (docs/04-lift.md 4.8; reference/a64-to-zen2.md)"""
import ctypes, os, random, struct, subprocess, sys, tempfile, threading

FORMS = [
    ("adds x0, x1, x2", 0xab020020, "X(0) = adds64(X(1), X(2), F);"),
    ("adds w0, w1, w2", 0x2b020020, "X(0) = adds32(W(1), W(2), F);"),
    ("subs x0, x1, x2", 0xeb020020, "X(0) = subs64(X(1), X(2), F);"),
    ("subs w0, w1, w2", 0x6b020020, "X(0) = subs32(W(1), W(2), F);"),
    ("adcs x0, x1, x2", 0xba020020, "X(0) = adcs64(X(1), X(2), F);"),
    ("sbcs x0, x1, x2", 0xfa020020, "X(0) = sbcs64(X(1), X(2), F);"),
    ("ccmp x1, x2, #5, gt", 0xfa42c025, "ccmp64(cond_gt(F), X(1), X(2), 5, F);"),
    ("csel x0, x1, x2, hi", 0x9a828020, "X(0) = cond_hi(F) ? X(1) : X(2);"),
    ("csneg x0, x1, x2, ge", 0xda82a420, "X(0) = cond_ge(F) ? X(1) : 0 - X(2);"),
    ("udiv x0, x1, x2", 0x9ac20820, "X(0) = udiv64(X(1), X(2));"),
    ("sdiv x0, x1, x2", 0x9ac20c20, "X(0) = sdiv64(X(1), X(2));"),
    ("sdiv w0, w1, w2", 0x1ac20c20, "X(0) = sdiv32(W(1), W(2));"),
    ("umulh x0, x1, x2", 0x9bc27c20, "X(0) = umulh64(X(1), X(2));"),
    ("smulh x0, x1, x2", 0x9b427c20, "X(0) = smulh64(X(1), X(2));"),
    ("ror x0, x1, #13", 0x93c13420, "X(0) = ror64(X(1), 13);"),
    ("lsl x0, x1, x2", 0x9ac22020, "X(0) = lslv64(X(1), X(2));"),
    ("asr x0, x1, x2", 0x9ac22820, "X(0) = asrv64(X(1), X(2));"),
    ("extr x0, x1, x2, #21", 0x93c25420, "X(0) = extr64(X(1), X(2), 21);"),
    ("clz x0, x1", 0xdac01020, "X(0) = clz64(X(1));"),
    ("cls x0, x1", 0xdac01420, "X(0) = cls64(X(1));"),
    ("rbit x0, x1", 0xdac00020, "X(0) = rbit64(X(1));"),
    ("ubfx x0, x1, #7, #20", 0xd3476820, "X(0) = ubfm64(X(1), 7, 26);"),
    ("ubfiz x0, x1, #7, #20", 0xd3794c20, "X(0) = ubfm64(X(1), 57, 19);"),
    ("sbfx x0, x1, #7, #20", 0x93476820, "X(0) = sbfm64(X(1), 7, 26);"),
    ("sbfiz x0, x1, #7, #20", 0x93794c20, "X(0) = sbfm64(X(1), 57, 19);"),
    ("bfxil x0, x1, #7, #20", 0xb3476820, "X(0) = bfm64(X(0), X(1), 7, 26);"),
    ("bfi x0, x1, #7, #20", 0xb3794c20, "X(0) = bfm64(X(0), X(1), 57, 19);"),
    ("fadd v0.4s, v1.4s, v2.4s", 0x4e22d420, "P(0) = fadd4s(P(1), P(2));"),
    ("fsub v0.4s, v1.4s, v2.4s", 0x4ea2d420, "P(0) = fsub4s(P(1), P(2));"),
    ("fmul v0.4s, v1.4s, v2.4s", 0x6e22dc20, "P(0) = fmul4s(P(1), P(2));"),
    ("fdiv v0.4s, v1.4s, v2.4s", 0x6e22fc20, "P(0) = fdiv4s(P(1), P(2));"),
    ("fmla v0.4s, v1.4s, v2.4s", 0x4e22cc20, "P(0) = fmla4s(P(0), P(1), P(2));"),
    ("fmla v0.4s, v1.4s, v2.s[3]", 0x4fa21820, "P(0) = fmla4s(P(0), P(1), _mm_shuffle_ps(P(2), P(2), 0xff));"),
    ("fmin v0.4s, v1.4s, v2.4s", 0x4ea2f420, "P(0) = fmin4s(P(1), P(2));"),
    ("fmax v0.4s, v1.4s, v2.4s", 0x4e22f420, "P(0) = fmax4s(P(1), P(2));"),
    ("fmaxnm v0.4s, v1.4s, v2.4s", 0x4e22c420, "P(0) = fmaxnm4s(P(1), P(2));"),
    ("fminnm v0.4s, v1.4s, v2.4s", 0x4ea2c420, "P(0) = fminnm4s(P(1), P(2));"),
    ("fcmp s1, s2", 0x1e222020, "fcmp1s(S(1), S(2), F);"),
    ("fcvtzs v0.4s, v1.4s", 0x4ea1b820, "V(0) = fcvtzs4s(P(1));"),
    ("fcvtzs x0, d1", 0x9e780020, "X(0) = fcvtzs_x_d(D(1));"),
    ("fcvtzu x0, d1", 0x9e790020, "X(0) = fcvtzu_x_d(D(1));"),
    ("fcvtzu w0, s1", 0x1e390020, "X(0) = fcvtzu_w_s(S(1));"),
    ("fcvtms w0, s1", 0x1e300020, "X(0) = fcvtms_w_s(S(1));"),
    ("ucvtf d0, x1", 0x9e630020, "V(0) = _mm_castpd_si128(_mm_set_sd(ucvtf_d_x(X(1))));"),
    ("frecpe s0, s1", 0x5ea1d820, "V(0) = _mm_cvtsi32_si128((int)frecpe1s(bits32(S(1))));"),
    ("tbl v0.16b, {v1.16b}, v2.16b", 0x4e020020, "V(0) = tbl1(V(1), V(2));"),
    ("tbl v0.16b, {v1.16b, v2.16b}, v3.16b", 0x4e032020, "V(0) = tbl2(V(1), V(2), V(3));"),
    ("ext v0.16b, v1.16b, v2.16b, #5", 0x6e022820, "V(0) = _mm_alignr_epi8(V(2), V(1), 5);"),
    ("cnt v0.16b, v1.16b", 0x4e205820, "V(0) = cnt16b(V(1));"),
    ("addp v0.4s, v1.4s, v2.4s", 0x4ea2bc20, "V(0) = addp4s(V(1), V(2));"),
    ("uzp1 v0.4s, v1.4s, v2.4s", 0x4e821820, "V(0) = uzp1_4s(V(1), V(2));"),
    ("trn2 v0.4s, v1.4s, v2.4s", 0x4e826820, "V(0) = trn2_4s(V(1), V(2));"),
    ("sshl v0.4s, v1.4s, v2.4s", 0x4ea24420, "V(0) = sshl4s(V(1), V(2));"),
    ("sqdmulh v0.8h, v1.8h, v2.8h", 0x4e62b420, "V(0) = sqdmulh8h(V(1), V(2));"),
    ("sqrdmulh v0.8h, v1.8h, v2.8h", 0x6e62b420, "V(0) = sqrdmulh8h(V(1), V(2));"),
    ("uqxtn v0.4h, v1.4s", 0x2e614820, "V(0) = uqxtn4h(V(1));"),
    ("cmhi v0.4s, v1.4s, v2.4s", 0x6ea23420, "V(0) = cmhi4s(V(1), V(2));"),
    ("umull v0.4s, v1.4h, v2.4h", 0x2e62c020, "V(0) = umull4s(V(1), V(2));"),
    ("uaddlv h0, v1.16b", 0x6e303820, "V(0) = _mm_cvtsi32_si128((int)uaddlv16b(V(1)));"),
]

HEAD = """#include "a64_forms.h"
typedef struct { uint64_t x[4]; __m128i v[4]; Flags f; } State;
#define X(n) c->x[n]
#define W(n) ((uint32_t)c->x[n])
#define V(n) c->v[n]
#define P(n) (*(__m128*)&c->v[n])
#define S(n) (_mm_cvtss_f32(P(n)))
#define D(n) (_mm_cvtsd_f64(_mm_castsi128_pd(c->v[n])))
#define F (&c->f)
"""
ADD = "void add(uint64_t* p, int n) { Exclusive e; for (int i = 0; i < n; i++) while (stlxr64(p, ldaxr64(p, &e) + 1, &e)) {} }\n"     # (a guest's counter loop, LDAXR/STLXR)
FLOATS = [0x00000000, 0x80000000, 0x3f800000, 0xbf800000, 0x7f800000, 0xff800000, 0x7fc00000, 0xffc12345, 0x7f800001, 0xff912345, 0x00000001, 0x807fffff, 0x00800000, 0x7f7fffff, 0x4f000000, 0xcf000000,
          0x4effffff, 0x4f800000, 0x5f000000, 0x3effffff, 0x00200000, 0x001fffff]
WORDS = [0, 1, 2, 63, 64, 0x7fffffff, 0x80000000, 0xffffffff, 1 << 63, (1 << 63) - 1, (1 << 64) - 1]


def value(r):
    k = r.random()
    if k < 0.35:
        return r.choice(WORDS) + r.choice((0, 0, 1, -1)) & (1 << 64) - 1
    if k < 0.6:
        return struct.unpack("<Q", struct.pack("<d", r.choice((0.0, -0.0, 0.5, -1.5, 2.0**31, 2.0**63, 2.0**64, -2.0**63, 1e300, float("inf"), float("nan"), r.uniform(-1e6, 1e6)))))[0]
    return r.getrandbits(64) >> r.randrange(64)


def lane(r):
    k = r.random()
    if k < 0.45:
        return r.choice(FLOATS)
    if k < 0.75:
        return struct.unpack("<I", struct.pack("<f", r.uniform(-4, 4) * 2.0 ** r.randrange(-40, 40)))[0]
    return r.getrandbits(32) if k < 0.9 else r.randrange(-40, 40) & 0xffffffff


def main():
    from unicorn import Uc, UC_ARCH_ARM64, UC_MODE_ARM
    from unicorn import arm64_const as k
    states = int(next((a for a in sys.argv[1:] if a.isdigit()), 20000))
    if "--words" in sys.argv:
        with tempfile.TemporaryDirectory() as d:
            open(d + "/t.s", "w").write("".join(".arch armv8.2-a+crypto\n%s\n" % a for a, _, _ in FORMS))
            subprocess.check_call(["clang", "--target=aarch64-linux-gnu", "-c", d + "/t.s", "-o", d + "/t.o"])
            blob = open(d + "/t.o", "rb").read()
            words = struct.pack("<%dI" % len(FORMS), *(w for _, w, _ in FORMS))
            if words not in blob:
                at = blob.find(words[:4])
                for i, (a, w, _) in enumerate(FORMS):
                    have = struct.unpack_from("<I", blob, at + 4 * i)[0]
                    if have != w:
                        sys.exit("%s is 0x%08x, not 0x%08x" % (a, have, w))
            print("words: all %d as clang makes them" % len(FORMS))
    here = os.path.dirname(os.path.abspath(__file__))
    with tempfile.TemporaryDirectory() as d:
        open(d + "/f.c", "w").write(HEAD + "".join("void t%d(State* restrict c) { %s }\n" % (i, body) for i, (_, _, body) in enumerate(FORMS)) + ADD)
        cc = next((c for c in (os.environ.get("CC"), "clang", "gcc", "cc") if c and not subprocess.call("command -v %s >/dev/null" % c, shell=True)), "cc")
        cc_ok = subprocess.call([cc, "-O2", "-shared", "-fPIC", "-mavx2", "-mfma", "-mbmi", "-mbmi2", "-mlzcnt", "-ffp-contract=off", "-fno-strict-aliasing", "-I", here, d + "/f.c", "-o", d + "/f.so"])
        if cc_ok:
            sys.exit("the forms do not compile")
        lib = ctypes.CDLL(d + "/f.so")
        uc = Uc(UC_ARCH_ARM64, UC_MODE_ARM)
        uc.mem_map(0x1000, 0x1000)
        uc.mem_write(0x1000, struct.pack("<%dI" % len(FORMS), *(w for _, w, _ in FORMS)))
        uc.reg_write(k.UC_ARM64_REG_CPACR_EL1, 3 << 20)
        xs = [getattr(k, "UC_ARM64_REG_X%d" % i) for i in range(4)]
        vs = [getattr(k, "UC_ARM64_REG_V%d" % i) for i in range(4)]
        raw = (ctypes.c_uint8 * (32 + 64 + 32))()
        base = ctypes.addressof(raw) + 15 & ~15
        r, bad = random.Random(1), 0
        each = max(1, states // len(FORMS))
        for i, (name, _, _) in enumerate(FORMS):
            fn = getattr(lib, "t%d" % i)
            for _ in range(each):
                x = [value(r) for _ in range(4)]
                lanes = [[lane(r) for _ in range(4)] for _ in range(4)]
                for j in range(4):                              # (equal and opposite operands: -0 beside +0, a - a, the same value twice)
                    if r.random() < 0.25:
                        lanes[2][j] = lanes[1][j] ^ r.choice((0, 0x80000000))
                if r.random() < 0.1:
                    x[2] = x[1]
                v = [sum(q << 32 * j for j, q in enumerate(row)) for row in lanes]
                if name.startswith(("ucvtf", "fcvtz", "fcvtm")) and r.random() < 0.5:
                    v[1] = v[1] >> 64 << 64 | value(r)
                nzcv = r.randrange(16)
                state = struct.pack("<4Q", *x) + b"".join(q.to_bytes(16, "little") for q in v) + bytes((nzcv >> 3, nzcv >> 2 & 1, nzcv >> 1 & 1, nzcv & 1))
                ctypes.memmove(base, state, len(state))
                fn(ctypes.c_void_p(base))
                got = ctypes.string_at(base, len(state))
                for reg, q in zip(xs, x): uc.reg_write(reg, q)
                for reg, q in zip(vs, v): uc.reg_write(reg, q)
                uc.reg_write(k.UC_ARM64_REG_NZCV, nzcv << 28)
                uc.emu_start(0x1000 + 4 * i, 0x1004 + 4 * i)
                flags = uc.reg_read(k.UC_ARM64_REG_NZCV) >> 28
                want = struct.pack("<4Q", *(uc.reg_read(q) for q in xs)) + b"".join(uc.reg_read(q).to_bytes(16, "little") for q in vs) + bytes((flags >> 3, flags >> 2 & 1, flags >> 1 & 1, flags & 1))
                if got != want:
                    bad += 1
                    print("%s\n    x1 %016x x2 %016x nzcv %x\n    v1 %032x v2 %032x v3 %032x v0 %032x" % (name, x[1], x[2], nzcv, v[1], v[2], v[3], v[0]))
                    print("    x0 %016x, should be %016x; v0 %032x, should be %032x; nzcv %s, should be %s" % (
                        struct.unpack_from("<Q", got)[0], struct.unpack_from("<Q", want)[0], int.from_bytes(got[32:48], "little"), int.from_bytes(want[32:48], "little"), got[96:100].hex(), want[96:100].hex()))
                    break
        sum_of = ctypes.c_uint64(0)
        many = [threading.Thread(target=lib.add, args=(ctypes.byref(sum_of), 200000)) for _ in range(4)]
        [t.start() for t in many], [t.join() for t in many]
        if sum_of.value != 800000:
            bad += 1
            print("exclusives: 4 threads counted %d, not 800000" % sum_of.value)
    print("a64 forms: %d forms, %d states each, %s" % (len(FORMS), each, "%d differ" % bad if bad else "all as the emulator has them"))
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
