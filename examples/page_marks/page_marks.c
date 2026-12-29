/* SPDX-License-Identifier: Apache-2.0
   Which pages did the CPU write since the last look? (docs/04-lift.md 4.4)

   The renderer keeps copies of guest memory (textures, converted buffers) and must know what changed. Taking write rights away and catching the fault costs 26 to 43 us a page on
   the PS5. So every lifted store marks its page: a byte a page, a byte for each group of 256 pages, and only pages the GPU can read at all (a bit each).

   mark(): what a lifted store runs. The page's byte is written without a test, the group's only if it is not set yet (many cores share that line, and a load of it is cheap).
   take(): the renderer's look. It clears a group's byte before it reads the pages' bytes, and a page's before it reads the data.

   Why the page's byte is not tested first: stores become visible in their order on x86, so a mark that is seen means the data is there. With a test, the data could still wait in the
   writer's store buffer while the writer has already read "is marked" and gone on. The renderer clears that mark, reads old data, and nobody ever tells it again.

   The same happens with the group's byte, where the test is worth having: a page's mark still waits, the group's byte was read as set, the renderer clears the group and finds no mark
   in it. The mark appears afterwards in a group that nobody looks at. So a group is looked at again in the next two looks behind a hand-over (the title's submit: the writers' stores
   are out then). -DTEST_PAGE_FIRST and -DAGAIN=0 build the two wrong forms: they lose a few writes in thousands of hand-overs, not in every run, and each one is a texture that stays wrong.

     cc -O2 -pthread page_marks.c -o page_marks && ./page_marks [seconds]          */
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#ifndef AGAIN
#define AGAIN 2
#endif
enum { PAGE_BITS = 12, PAGES = 1 << 16, GROUP = 256, WRITERS = 3 };
static uint8_t page_mark[PAGES], group_mark[PAGES / GROUP], gpu_reads[PAGES / 8];
static uint64_t *memory;                                    /* (guest memory, address 0 is its first byte) */

static inline void mark(uint64_t addr) {
    const uint32_t p = (uint32_t)(addr >> PAGE_BITS);
    if (!(gpu_reads[p >> 3] >> (p & 7) & 1)) return;
#ifdef TEST_PAGE_FIRST                                       /* (wrong, to see it fail) */
    if (!__atomic_load_n(&page_mark[p], __ATOMIC_RELAXED))
#endif
        __atomic_store_n(&page_mark[p], 1, __ATOMIC_RELEASE);
    if (!__atomic_load_n(&group_mark[p / GROUP], __ATOMIC_RELAXED)) __atomic_store_n(&group_mark[p / GROUP], 1, __ATOMIC_RELEASE);
}
static inline void guest_store64(uint64_t addr, uint64_t v) {   /* (a lifted STR) */
    __atomic_store_n(&memory[addr >> 3], v, __ATOMIC_RELAXED);
    mark(addr);
}
/* the marked pages into out, their marks cleared; returns how many. handed_over: the first look behind a hand-over */
static uint32_t take(uint32_t *out, int handed_over) {
    static uint8_t again[PAGES / GROUP];                                   /* (looks behind a hand-over this group still gets) */
    uint32_t n = 0;
    for (uint32_t g = 0; g < PAGES / GROUP; g++) {
        const int marked = __atomic_load_n(&group_mark[g], __ATOMIC_ACQUIRE);
        if (!marked && !(handed_over && again[g])) continue;
        if (marked) __atomic_exchange_n(&group_mark[g], 0, __ATOMIC_SEQ_CST), again[g] = AGAIN;
        else again[g]--;
        for (uint32_t p = g * GROUP; p < (g + 1) * GROUP; p += 8) {
            uint64_t eight;
            memcpy(&eight, &page_mark[p], 8);
            if (!eight) continue;
            for (uint32_t q = p; q < p + 8; q++)
                if (page_mark[q] && __atomic_exchange_n(&page_mark[q], 0, __ATOMIC_SEQ_CST)) out[n++] = q;
        }
    }
    return n;
}

/* ---- the test: writers write and hand over; a renderer looks without pause, and must know every value once they have handed over ---- */
static uint64_t known[PAGES][WRITERS];                       /* (the renderer's copy) */
static pthread_barrier_t begin, end;
static volatile int over;
static uint8_t junk[WRITERS][64 << 20];
static uint32_t rnd(uint64_t *s, uint32_t n) { *s ^= *s << 13, *s ^= *s >> 7, *s ^= *s << 17; return (uint32_t)(*s >> 20) % n; }
static void *writer(void *arg) {
    const int me = (int)(intptr_t)arg;
    uint64_t s = 0x9E3779B97F4A7C15ull * (me + 1), v = 0;
    for (;;) {
        pthread_barrier_wait(&begin);
        if (over) return NULL;
        const uint32_t where = rnd(&s, PAGES - 600);
        for (int i = 0, n = 100 + rnd(&s, 2000); i < n; i++) {
            if (rnd(&s, 3) == 0) junk[me][rnd(&s, sizeof junk[me])]++;     /* (stores that miss the caches: what comes behind them waits in the core) */
            guest_store64(((uint64_t)(where + rnd(&s, 500)) << PAGE_BITS) + 64 * me, ++v);
        }
        pthread_barrier_wait(&end);
    }
}
static void look(int handed_over) {
    static uint32_t pages[PAGES];
    const uint32_t n = take(pages, handed_over);
    for (uint32_t i = 0; i < n; i++)
        for (int w = 0; w < WRITERS; w++) known[pages[i]][w] = __atomic_load_n(&memory[((uint64_t)pages[i] << (PAGE_BITS - 3)) + 8 * w], __ATOMIC_RELAXED);
}
int main(int argc, char **argv) {
    const double secs = argc > 1 ? atof(argv[1]) : 2;
    memory = calloc((size_t)PAGES << PAGE_BITS, 1);
    memset(gpu_reads, 0xff, sizeof gpu_reads);
    pthread_barrier_init(&begin, NULL, WRITERS + 1), pthread_barrier_init(&end, NULL, WRITERS + 1);
    pthread_t th[WRITERS];
    for (int i = 0; i < WRITERS; i++) pthread_create(&th[i], NULL, writer, (void *)(intptr_t)i);
    struct timespec a, b;
    clock_gettime(CLOCK_MONOTONIC, &a);
    uint64_t rounds = 0, missed = 0;
    do {
        pthread_barrier_wait(&begin);
        for (int i = 0; i < 40; i++) look(0);                /* (while they write) */
        pthread_barrier_wait(&end);                          /* (handed over) */
        look(1);
        for (uint32_t p = 0; p < PAGES; p++)
            for (int w = 0; w < WRITERS; w++) missed += known[p][w] != memory[((uint64_t)p << (PAGE_BITS - 3)) + 8 * w];
        rounds++;
        clock_gettime(CLOCK_MONOTONIC, &b);
    } while ((b.tv_sec - a.tv_sec) + (b.tv_nsec - a.tv_nsec) / 1e9 < secs);
    over = 1;
    pthread_barrier_wait(&begin);
    for (int i = 0; i < WRITERS; i++) pthread_join(th[i], NULL);
    printf("%llu hand-overs, %llu values the renderer did not get\n", (unsigned long long)rounds, (unsigned long long)missed);
    return missed != 0;
}
