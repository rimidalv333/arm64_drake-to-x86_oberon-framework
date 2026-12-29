/* SPDX-License-Identifier: Apache-2.0
   Does a lifted function still do the same after the lifter changed? (docs/04-lift.md 4.8)

   Both forms of a function run from the same random registers and the same random memory, thousands of times. Compared: every call it makes, with all a callee may see; the registers
   it must keep or return; the memory; the page marks. Nothing of the title runs: a call is answered from a hash of what the callee would see, so both forms get the same answers as long
   as they behave the same. Loops are cut by a budget. A crash in both is the same behaviour, too.

   For a real port: build the old and the new lift of a list of functions as two shared libraries, load both, look the functions up by name, and use the same driver. 1.6 million runs over 644 hot
   functions took minutes on a PC and found a fault no play session would have pinned down. Take functions that hold every kind of instruction once, then the hot ones.

   The example: one small function as a first lifter writes it (every register in the context, flags as four values) and as a better one does (locals, a compare the compiler understands).
     cc -O1 -fwrapv lift_diff.c -o lift_diff && ./lift_diff            (-DPLANT puts a mistake into the new form: the test must find it) */
#define _GNU_SOURCE
#include <setjmp.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct { uint64_t x[32]; uint64_t v[32][2]; uint8_t n, z, c, f; } Ctx;      /* (x[31] is the stack pointer; f is the V flag) */
enum { WINDOW = 1 << 16 };
static uint8_t memory[2 * WINDOW];                                                 /* (guest memory: addresses are taken modulo the window) */
#define MEM(T, a) (*(T *)(memory + ((a) & (WINDOW - 1))))

/* ---- the world around the function ---- */
static jmp_buf out;
static long budget;
static uint64_t hash;
static struct { uint64_t id, seen; } calls[256];
static int ncalls;
static uint8_t marked[WINDOW >> 12];
static uint64_t mix(uint64_t h, uint64_t v) { h = (h ^ v) * 0x9E3779B97F4A7C15ull; return h ^ h >> 29; }
static uint64_t likely(uint64_t r) {                                                /* (values that make functions take interesting ways) */
    switch (r & 7) {
    case 0: return 0;
    case 1: return r >> 8 & 0xff;
    case 2: return r >> 8 & 0xffffffff;
    case 3: return ~0ull;
    case 4: { float a = (float)(int32_t)(r >> 40) / 65536.f; uint32_t u; memcpy(&u, &a, 4); return u; }
    default: return 0x10000 + (r >> 8 & 0xfff8);                                  /* (looks like a pointer) */
    }
}
static void budget_down(void) { if (--budget < 0) longjmp(out, 1); }
static void mark(uint64_t a, unsigned n) { marked[(a & (WINDOW - 1)) >> 12] = 1, marked[((a + n - 1) & (WINDOW - 1)) >> 12] = 1; }
static void guest_call(Ctx *c, uint64_t id) {                                       /* (in place of every callee) */
    uint64_t h = mix(hash, id);
    for (int i = 0; i < 9; i++) h = mix(h, c->x[i]);                               /* arguments, and the place for a returned struct */
    for (int i = 19; i < 32; i++) h = mix(h, c->x[i]);                             /* what a callee keeps, and the stack */
    for (int i = 0; i < 8; i++) h = mix(mix(h, c->v[i][0]), c->v[i][1]);
    if (ncalls < 256) calls[ncalls].id = id, calls[ncalls].seen = h;
    ncalls++, hash = h;
    for (int i = 0; i < 19; i++) c->x[i] = likely(mix(h, 100 + i));                /* the answer; everything a callee may destroy gets a new value */
    for (int i = 0; i < 32; i++) { if (i < 8 || i > 15) c->v[i][0] = likely(mix(h, 200 + i)); c->v[i][1] = likely(mix(h, 300 + i)); }
    c->n = h & 1, c->z = h >> 1 & 1, c->c = h >> 2 & 1, c->f = h >> 3 & 1;
    budget_down();
}

/* ---- the function, twice. for (i = 0; i < count; i++) if (p[i] < limit) sum += p[i], else call(p + i); p[count] = sum ---- */
static void old_form(Ctx *c) {
    c->x[31] -= 32;
    MEM(uint64_t, c->x[31]) = c->x[19], mark(c->x[31], 8);
    MEM(uint64_t, c->x[31] + 8) = c->x[20], mark(c->x[31] + 8, 8);
    MEM(uint64_t, c->x[31] + 16) = c->x[21], mark(c->x[31] + 16, 8);
    c->x[19] = c->x[0], c->x[20] = (uint32_t)c->x[1], c->x[21] = (uint32_t)c->x[2];  /* p, count, limit */
    c->x[8] = 0, c->x[9] = 0;                                                          /* i, sum */
L1: {   /* CMP w8, w20 */
        const uint32_t a = (uint32_t)c->x[8], b = (uint32_t)c->x[20], r = a - b;
        c->n = r >> 31, c->z = r == 0, c->c = a >= b, c->f = ((a ^ b) & (a ^ r)) >> 31;
    }
    if (c->n == c->f) goto L3;                                                          /* B.GE */
    budget_down();
    c->x[10] = MEM(uint32_t, c->x[19] + c->x[8] * 4);
    {   const uint32_t a = (uint32_t)c->x[10], b = (uint32_t)c->x[21], r = a - b;
        c->n = r >> 31, c->z = r == 0, c->c = a >= b, c->f = ((a ^ b) & (a ^ r)) >> 31;
    }
    if (c->n == c->f) goto L2;
    c->x[9] = (uint32_t)(c->x[9] + c->x[10]);
    c->x[8] = (uint32_t)(c->x[8] + 1);
    goto L1;
L2: MEM(uint64_t, c->x[31] + 24) = c->x[8] << 32 | c->x[9], mark(c->x[31] + 24, 8);
    c->x[0] = c->x[19] + c->x[8] * 4;
    guest_call(c, 0x1000);
    c->x[8] = (uint32_t)((MEM(uint64_t, c->x[31] + 24) >> 32) + 1);
    c->x[9] = (uint32_t)MEM(uint64_t, c->x[31] + 24);
    goto L1;
L3: MEM(uint32_t, c->x[19] + c->x[20] * 4) = (uint32_t)c->x[9], mark(c->x[19] + c->x[20] * 4, 4);
    c->x[0] = c->x[9];
    c->x[19] = MEM(uint64_t, c->x[31]), c->x[20] = MEM(uint64_t, c->x[31] + 8), c->x[21] = MEM(uint64_t, c->x[31] + 16);
    c->x[31] += 32;
}
static void new_form(Ctx *c) {                                                          /* (registers as locals; written back only where a callee or the caller can look) */
    uint64_t sp = c->x[31] - 32, x19 = c->x[0];
    const uint32_t count = (uint32_t)c->x[1], limit = (uint32_t)c->x[2];
    uint32_t i = 0, sum = 0;
    MEM(uint64_t, sp) = c->x[19], MEM(uint64_t, sp + 8) = c->x[20], MEM(uint64_t, sp + 16) = c->x[21], mark(sp, 24);   /* (one mark for three stores) */
    while ((int32_t)i < (int32_t)count) {                                                /* (N ^ V, as the compiler likes it) */
        budget_down();
        const uint32_t v = MEM(uint32_t, x19 + (uint64_t)i * 4);
#ifdef PLANT
        if (v < limit) {                                                                /* (unsigned: wrong for negative values only) */
#else
        if ((int32_t)v < (int32_t)limit) {
#endif
            sum += v;
        } else {
            MEM(uint64_t, sp + 24) = (uint64_t)i << 32 | sum, mark(sp + 24, 8);
            c->x[0] = x19 + (uint64_t)i * 4, c->x[8] = i, c->x[9] = sum, c->x[10] = v;
            c->x[19] = x19, c->x[20] = count, c->x[21] = limit, c->x[31] = sp;
            guest_call(c, 0x1000);
            i = (uint32_t)(MEM(uint64_t, sp + 24) >> 32), sum = (uint32_t)MEM(uint64_t, sp + 24);
        }
        i++;
    }
    MEM(uint32_t, x19 + (uint64_t)count * 4) = sum, mark(x19 + (uint64_t)count * 4, 4);
    c->x[0] = sum;
    c->x[19] = MEM(uint64_t, sp), c->x[20] = MEM(uint64_t, sp + 8), c->x[21] = MEM(uint64_t, sp + 16), c->x[31] = sp + 32;
}

/* ---- the driver ---- */
typedef struct { Ctx c; int end, ncalls; uint64_t hash; uint8_t memory[WINDOW], marked[WINDOW >> 12]; } Result;
static volatile int faulted;
static sigjmp_buf fault;
static void on_fault(int s) { faulted = s; siglongjmp(fault, 1); }
static void run(void (*f)(Ctx *), const Ctx *start, const uint8_t *image, uint64_t seed, Result *r) {
    memcpy(memory, image, WINDOW), memset(marked, 0, sizeof marked);
    r->c = *start, hash = seed, ncalls = 0, budget = 400, faulted = 0;
    if (sigsetjmp(fault, 1)) r->end = 100 + faulted;
    else if ((r->end = setjmp(out)) == 0) f(&r->c);
    r->ncalls = ncalls, r->hash = hash;
    memcpy(r->memory, memory, WINDOW), memcpy(r->marked, marked, sizeof marked);
}
static uint64_t R(void) { static uint64_t s = 88172645463325252ull; s ^= s << 13; s ^= s >> 7; s ^= s << 17; return s * 0x2545F4914F6CDD1Dull; }
int main(void) {
    static uint8_t image[WINDOW];
    static Result a, b;
    const int kinds[] = {SIGSEGV, SIGBUS, SIGFPE, SIGILL};
    for (int i = 0; i < 4; i++) signal(kinds[i], on_fault);
    long runs = 0, wrong = 0, called = 0, cut = 0;
    for (int t = 0; t < 40000; t++) {
        if (t % 500 == 0) for (int i = 0; i < WINDOW / 8; i++) ((uint64_t *)image)[i] = likely(R()) | likely(R()) << 32;
        Ctx c;
        for (int i = 0; i < 31; i++) c.x[i] = likely(R());
        for (int i = 0; i < 32; i++) c.v[i][0] = likely(R()), c.v[i][1] = likely(R());
        c.x[31] = 0x18000, c.n = c.z = c.c = c.f = 0;
        if (R() & 1) c.x[0] = 0x10000 + (R() & 0x7ffc);
        if (R() & 1) c.x[1] = R() % 12;                                                   /* (a sensible count, half the time) */
        const uint64_t seed = R();
        run(old_form, &c, image, seed, &a), run(new_form, &c, image, seed, &b);
        runs++, called += a.ncalls, cut += a.end == 1;
        const char *why = NULL;
        if (a.end != b.end) why = "ends another way";
        else if (a.ncalls != b.ncalls || a.hash != b.hash) why = "calls something else, or with something else";
        else if (a.end == 0) {
            for (int i = 0; i < 32 && !why; i++)
                if ((i == 0 || i >= 19) && a.c.x[i] != b.c.x[i]) why = "another register";  /* (x1 to x18 are nobody's after a return) */
            if (!why && memcmp(a.memory, b.memory, WINDOW)) why = "other memory";
            for (size_t i = 0; i < sizeof a.marked && !why; i++) if (a.marked[i] && !b.marked[i]) why = "a page mark is missing";
        }
        if (why && wrong++ < 3) printf("run %d (seed %#llx): %s\n", t, (unsigned long long)seed, why);
    }
    printf("%ld runs, %ld calls answered, %ld cut by the budget: %ld differ\n", runs, called, cut, wrong);
    return wrong != 0;
}
