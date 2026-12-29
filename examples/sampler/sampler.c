/* SPDX-License-Identifier: Apache-2.0
   Who does what, and who waits for whom, without a profiler (docs/13-testing.md 13.5).

   One thread interrupts all others at the same moment, once a millisecond, with a signal. Each looks at itself in the handler: its instruction,
   then its callers along the frame pointers, always inside its own stack. All moments are kept in memory, counted and written at the end.
   tools/analysis/samples.py names the places, timeline.py shows a frame's critical path, hot_list.py picks functions to optimise.

   In a port: copy the part between the two lines of ====, call sampler_thread() in each thread that matters, sampler_mark(0) where a frame
   ends, sampler_run() from a thread of its own. Build with -fno-omit-frame-pointer. It works on the PS5 as well as on Linux: the register names
   below are the only difference.

   The demo: a "game" thread hands jobs to three workers, waits, then hands the frame to a "render" thread.
   cc -O1 -g -fno-omit-frame-pointer -fno-optimize-sibling-calls -pthread sampler.c -o sampler && ./sampler samples.txt */
#define _GNU_SOURCE
#include <pthread.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <ucontext.h>

/* ==== the sampler ==== */
#ifdef __linux__
#define REG_PC(u) ((uintptr_t)(u)->uc_mcontext.gregs[REG_RIP])
#define REG_SP_(u) ((uintptr_t)(u)->uc_mcontext.gregs[REG_RSP])
#define REG_FP(u) ((uintptr_t)(u)->uc_mcontext.gregs[REG_RBP])
#else   /* FreeBSD and what comes from it */
#define REG_PC(u) ((uintptr_t)(u)->uc_mcontext.mc_rip)
#define REG_SP_(u) ((uintptr_t)(u)->uc_mcontext.mc_rsp)
#define REG_FP(u) ((uintptr_t)(u)->uc_mcontext.mc_rbp)
#endif
enum { THREADS = 24, LEAF = 8, ROOT = 8, DEPTH = LEAF + ROOT, MARKS = 4, OUTSIDE = -1 };
typedef struct { pthread_t th; char name[32]; uintptr_t low, high; uint32_t (*at)[DEPTH]; } Seen;
static Seen seen[THREADS];
static int seen_n;                             /* (threads known) */
static volatile uint32_t moment, moments;      /* (the one being taken, how many there is room for) */
static uint32_t marks[MARKS], (*mark_at)[MARKS];
static pthread_mutex_t seen_mu = PTHREAD_MUTEX_INITIALIZER;
extern const char __executable_start[];        /* (the linker's: offsets in the file are counted from here) */

/* called once in each thread to be watched. stack_low, stack_high: the stack it runs on (what you gave the thread) */
static void sampler_thread(const char *name, void *stack_low, void *stack_high) {
    pthread_mutex_lock(&seen_mu);
    if (seen_n < THREADS) {
        Seen *s = &seen[seen_n];
        s->th = pthread_self(), s->low = (uintptr_t)stack_low, s->high = (uintptr_t)stack_high;
        snprintf(s->name, sizeof s->name, "%s", name);
        for (char *c = s->name; *c; c++) if (*c == ' ') *c = '_';
        __atomic_store_n(&seen_n, seen_n + 1, __ATOMIC_RELEASE);
    }
    pthread_mutex_unlock(&seen_mu);
}
static void sampler_mark(int which) { __atomic_fetch_add(&marks[which & (MARKS - 1)], 1, __ATOMIC_RELAXED); }

static uint32_t place_of(uintptr_t pc) {
    const uintptr_t off = pc - (uintptr_t)__executable_start;
    return off < 0xfffffff0u ? (uint32_t)off : (uint32_t)OUTSIDE;       /* (a system library's) */
}
static void on_signal(int sig, siginfo_t *si, void *context) {
    (void)sig, (void)si;
    const ucontext_t *u = (const ucontext_t *)context;
    const pthread_t me = pthread_self();
    const uint32_t k = moment;
    if (k >= moments) return;
    for (int i = 0, n = __atomic_load_n(&seen_n, __ATOMIC_ACQUIRE); i < n; i++) {
        Seen *s = &seen[i];
        if (!pthread_equal(s->th, me) || !s->at) continue;
        uint32_t *at = s->at[k], root[ROOT];
        int leaf = 0, out = 0;
        at[leaf++] = place_of(REG_PC(u));
        uintptr_t fp = REG_FP(u), sp = REG_SP_(u);
        if (sp < s->low || sp >= s->high) return;                       /* (on a stack we do not know: the place alone) */
        for (int hop = 0; hop < 96 && fp >= sp && fp + 16 <= s->high && !(fp & 7); hop++) {
            const uintptr_t next = ((const uintptr_t *)fp)[0];
            const uint32_t v = place_of(((const uintptr_t *)fp)[1]);
            if (leaf < LEAF) at[leaf++] = v;
            else root[out++ % ROOT] = v;
            if (next <= fp) break;
            fp = next;
        }
        for (int q = 0; q < ROOT; q++) at[LEAF + q] = q < out ? root[(out - 1 - q) % ROOT] : 0;
        return;
    }
}

static uint32_t (*sorting)[DEPTH];
static int by_line(const void *a, const void *b) { return memcmp(sorting[*(const uint32_t *)a], sorting[*(const uint32_t *)b], DEPTH * 4); }
static void code(FILE *f, uint32_t v) {        /* (a number under 262,144 in three characters) */
    static const char digit[] = "0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz+-";
    fputc(digit[v >> 12 & 63], f), fputc(digit[v >> 6 & 63], f), fputc(digit[v & 63], f);
}
/* samples for `ms` milliseconds and adds them to the file as place `place` */
static void sampler_run(const char *path, int place, uint32_t ms) {
    const int n = __atomic_load_n(&seen_n, __ATOMIC_ACQUIRE);
    struct sigaction sa;
    memset(&sa, 0, sizeof sa);
    sa.sa_sigaction = on_signal, sa.sa_flags = SA_SIGINFO | SA_RESTART;
    sigaction(SIGUSR2, &sa, NULL);
    for (int i = 0; i < n; i++) seen[i].at = calloc(ms, sizeof *seen[i].at);
    mark_at = calloc(ms, sizeof *mark_at);
    struct timespec t, t0;
    clock_gettime(CLOCK_MONOTONIC, &t0), t = t0;
    for (moment = 0, moments = ms; moment < ms; moment++) {
        for (int i = 0; i < n; i++) pthread_kill(seen[i].th, SIGUSR2);
        for (int m = 0; m < MARKS; m++) mark_at[moment][m] = __atomic_load_n(&marks[m], __ATOMIC_RELAXED) & 0x3ffff;
        t.tv_nsec += 1000000;
        if (t.tv_nsec >= 1000000000) t.tv_nsec -= 1000000000, t.tv_sec++;
        clock_nanosleep(CLOCK_MONOTONIC, TIMER_ABSTIME, &t, NULL);
    }
    struct timespec t1;
    clock_gettime(CLOCK_MONOTONIC, &t1);
    moments = 0;
    const struct timespec settle = {0, 20000000};
    nanosleep(&settle, NULL);                   /* (a handler may still be at the last one) */
    FILE *f = fopen(path, place <= 1 ? "w" : "a");
    if (!f) return;
    setvbuf(f, NULL, _IOFBF, 1 << 20);         /* (on the console a write call costs up to 60 ms, whatever its size) */
    fprintf(f, "# place %d\n~d %u %.1f\n", place, ms, (t1.tv_sec - t0.tv_sec) * 1e3 + (t1.tv_nsec - t0.tv_nsec) / 1e6);
    uint32_t *order = malloc(ms * sizeof *order), *line = malloc(ms * sizeof *line);
    for (int i = 0; i < n; i++) {
        uint32_t have = 0, lines = 0;
        for (uint32_t k = 0; k < ms; k++)
            if (line[k] = 0, seen[i].at[k][0]) order[have++] = k;
        sorting = seen[i].at;
        qsort(order, have, sizeof *order, by_line);
        for (uint32_t a = 0, b; a < have; a = b) {
            const uint32_t *at = seen[i].at[order[a]];
            lines++;
            for (b = a; b < have && !memcmp(at, seen[i].at[order[b]], DEPTH * 4); b++) line[order[b]] = lines;
            fprintf(f, "%u %s", b - a, seen[i].name);
            for (int k = 0; k < LEAF && at[k]; k++) fprintf(f, " 0x%x", at[k]);
            if (at[LEAF]) fputs(" |", f);
            for (int k = LEAF; k < DEPTH && at[k]; k++) fprintf(f, " 0x%x", at[k]);
            fputc('\n', f);
        }
        fprintf(f, "~t %s ", seen[i].name);
        for (uint32_t k = 0; k < ms; k++) code(f, line[k]);
        fputc('\n', f);
        free(seen[i].at), seen[i].at = NULL;
    }
    for (int m = 0; m < MARKS; m++) {
        fprintf(f, "~m %d ", m);
        for (uint32_t k = 0; k < ms; k++) code(f, mark_at[k][m]);
        fputc('\n', f);
    }
    fclose(f), free(order), free(line), free(mark_at);
}
/* ==== the demo ==== */

#define WORKERS 3
static pthread_mutex_t mu = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t work = PTHREAD_COND_INITIALIZER, done = PTHREAD_COND_INITIALIZER, frame = PTHREAD_COND_INITIALIZER, shown = PTHREAD_COND_INITIALIZER;
static int jobs, busy, frames_made, frames_drawn, over;
static volatile double sink;
__attribute__((always_inline)) static inline void burn(double ms) {
    struct timespec a, b;
    clock_gettime(CLOCK_MONOTONIC, &a);
    do { for (int i = 1; i < 2000; i++) sink += 1.0 / i; clock_gettime(CLOCK_MONOTONIC, &b); } while ((b.tv_sec - a.tv_sec) * 1e3 + (b.tv_nsec - a.tv_nsec) / 1e6 < ms);
}
__attribute__((noinline)) static void f_00001000_think(void) { burn(1.5); __asm__ volatile(""); }
__attribute__((noinline)) static void f_00002000_cull(void) { burn(1.0); __asm__ volatile(""); }
__attribute__((noinline)) static void f_00003000_animate(int long_one) { burn(long_one ? 4.0 : 0.7); __asm__ volatile(""); }
__attribute__((noinline)) static void replay_draws(void) { burn(3.0); __asm__ volatile(""); }
__attribute__((noinline)) static void wait_for(pthread_cond_t *c, const int *what, int until) {
    pthread_mutex_lock(&mu);
    while (*what != until && !over) pthread_cond_wait(c, &mu);
    pthread_mutex_unlock(&mu);
}
typedef struct { const char *name; void *(*fn)(void *); int id; } Start;
static void *begin(void *arg) {                /* (finds its own stack; a port knows the stacks it gave out) */
    const Start *s = (const Start *)arg;
    pthread_attr_t a; void *low; size_t size;
    pthread_getattr_np(pthread_self(), &a), pthread_attr_getstack(&a, &low, &size), pthread_attr_destroy(&a);
    sampler_thread(s->name, low, (char *)low + size);
    return s->fn((void *)s);
}
static void *worker(void *arg) {
    const int id = ((const Start *)arg)->id;
    pthread_mutex_lock(&mu);
    for (;;) {
        while (!jobs && !over) pthread_cond_wait(&work, &mu);
        if (over) break;
        const int job = jobs--;
        busy++;
        pthread_mutex_unlock(&mu);
        f_00003000_animate(job == WORKERS);     /* (one job is much longer: the frame waits for it) */
        pthread_mutex_lock(&mu);
        if (!--busy && !jobs) pthread_cond_broadcast(&done);
    }
    pthread_mutex_unlock(&mu);
    return (void *)(intptr_t)id;
}
static void *render(void *arg) {
    (void)arg;
    for (int n = 1; !over; n++) {
        pthread_mutex_lock(&mu);
        while (frames_made < n && !over) pthread_cond_wait(&frame, &mu);
        pthread_mutex_unlock(&mu);
        replay_draws();
        pthread_mutex_lock(&mu);
        frames_drawn = n;
        pthread_cond_broadcast(&shown);
        pthread_mutex_unlock(&mu);
    }
    return NULL;
}
static void *game(void *arg) {
    (void)arg;
    for (int n = 1; !over; n++) {
        f_00001000_think();
        pthread_mutex_lock(&mu);
        jobs = WORKERS;
        pthread_cond_broadcast(&work);
        while ((jobs || busy) && !over) pthread_cond_wait(&done, &mu);
        pthread_mutex_unlock(&mu);
        f_00002000_cull();
        wait_for(&shown, &frames_drawn, n - 1);
        pthread_mutex_lock(&mu);
        frames_made = n;
        pthread_cond_broadcast(&frame);
        pthread_mutex_unlock(&mu);
        sampler_mark(0);
    }
    return NULL;
}
int main(int argc, char **argv) {
    static const Start start[] = {{"Game", game, 0}, {"Render", render, 0}, {"Worker_1", worker, 1}, {"Worker_2", worker, 2}, {"Worker_3", worker, 3}};
    pthread_t th[5];
    for (int i = 0; i < 5; i++) pthread_create(&th[i], NULL, begin, (void *)&start[i]);
    const struct timespec warm = {0, 200000000};
    nanosleep(&warm, NULL);
    sampler_run(argc > 1 ? argv[1] : "samples.txt", 1, 2000);
    pthread_mutex_lock(&mu);
    over = 1;
    pthread_cond_broadcast(&work), pthread_cond_broadcast(&done), pthread_cond_broadcast(&frame), pthread_cond_broadcast(&shown);
    pthread_mutex_unlock(&mu);
    for (int i = 0; i < 5; i++) pthread_join(th[i], NULL);
    printf("%d frames sampled into %s\n", frames_made, argc > 1 ? argv[1] : "samples.txt");
    return 0;
}
