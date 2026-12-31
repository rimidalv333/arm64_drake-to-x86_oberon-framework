// SPDX-License-Identifier: Apache-2.0
// The host's objects (mutexes, events) found by their guest address: an open-addressing table that is read without a lock and does not grow with every hour of play.
//
// The guest makes and finalizes objects at ever new addresses. A finalized one has to stay in the table for a while: the next one at the same address (an object on a stack, every
// frame) takes it over, and a probe must not end there. Left in for good, each keeps its slot and its object until the table is half full and is made anew at twice the size. The
// reference title finalized 58,000 to 75,000 in five minutes of play, 320 bytes each: 4 MB a minute, for as long as one played, and 5 ms under the lock at each new table.
//
// Here each new object looks at a few slots. A finalized one that is met for the second time is taken out, and what lies behind it moves up into the hole, so that no probe ends too
// early. A reader without the lock may miss an object that moves just then. It never finds a wrong one, because objects are never freed and it checks the key; a miss is asked again
// under the lock.
//
//   gcc -O2 -pthread object_table.c && ./a.out           with -DKEEP_FINALIZED: as it was, and the test complains
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct Object {
    _Atomic uint64_t key;
    _Atomic int kind;        // 0: finalized
    struct Object *next;     // (while it waits to be used again)
    long made_at;
} Object;
enum { EMPTY, LIVE, DEAD, DEAD_SEEN };                       // a byte a slot, so that a look at a slot does not touch its object
typedef struct { uint64_t cap; _Atomic(Object *) *slot; uint8_t *state; } Table;

static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static _Atomic(Table *) table;                               // (outgrown ones stay: a reader may still be in one. Free them a minute and many objects later)
static uint64_t used, dead, sweep_at;
static long made, objects;
static Object *waiting_first, *waiting_last, *spare;

static uint64_t home(uint64_t key, uint64_t cap) { return (key * 0x9E3779B97F4A7C15ull >> 20) & (cap - 1); }

static void retire(Object *o) {                              // used again only after many others: somebody may still hold it
    o->next = NULL, o->made_at = made;
    if (waiting_last) waiting_last->next = o; else waiting_first = o;
    waiting_last = o;
    while (waiting_first && made - waiting_first->made_at > 2000) {
        Object *w = waiting_first;
        if (!(waiting_first = w->next)) waiting_last = NULL;
        w->next = spare, spare = w;
    }
}

static void take_out(Table *t, uint64_t i) {                 // the entry of slot i, without leaving a hole that ends a probe
    const uint64_t m = t->cap - 1;
    for (uint64_t j = (i + 1) & m; t->slot[j]; j = (j + 1) & m) {
        Object *o = t->slot[j];
        if (((j - home(o->key, t->cap)) & m) < ((j - i) & m)) continue;   // its own probe begins behind the hole
        t->slot[i] = o; t->state[i] = t->state[j]; i = j;
    }
    t->slot[i] = NULL; t->state[i] = EMPTY; used--;
}

static void sweep(Table *t) {
#ifndef KEEP_FINALIZED
    if (dead < 256) return;
    for (int n = 0; n < 64; n++) {
        const uint64_t i = sweep_at = (sweep_at - 1) & (t->cap - 1);
        if (t->state[i] == DEAD) t->state[i] = DEAD_SEEN;
        else if (t->state[i] == DEAD_SEEN) {
            Object *o = t->slot[i];
            take_out(t, i), dead--, retire(o);
            sweep_at = (i + 1) & (t->cap - 1);               // what moved in is looked at, too
        }
    }
#endif
}

static Table *grown(Table *old) {
    Table *t = malloc(sizeof *t);
    t->cap = old ? old->cap * 2 : 1024, t->slot = calloc(t->cap, sizeof *t->slot), t->state = calloc(t->cap, 1), used = dead = sweep_at = 0;
    for (uint64_t i = 0; old && i < old->cap; i++) {
        Object *o = old->slot[i];
        if (!o) continue;
        if (old->state[i] != LIVE) { retire(o); continue; }
        uint64_t j = home(o->key, t->cap);
        while (t->slot[j]) j = (j + 1) & (t->cap - 1);
        t->slot[j] = o; t->state[j] = LIVE; used++;
    }
    return table = t;
}

static Object *find(uint64_t key, int kind) {                // without the lock
    const Table *t = table;
    for (uint64_t i = home(key, t->cap), n = 0; n < t->cap; i = (i + 1) & (t->cap - 1), n++) {
        Object *o = t->slot[i];
        if (!o) return NULL;
        if (o->key == key && o->kind == kind) return o;
    }
    return NULL;
}
static uint64_t slot_of(Table *t, uint64_t key) {            // under the lock: its slot, live or finalized
    for (uint64_t i = home(key, t->cap); t->slot[i]; i = (i + 1) & (t->cap - 1))
        if (t->slot[i]->key == key) return i;
    return ~0ull;
}

static Object *get(uint64_t key, int kind) {                 // found, or made
    Object *o = find(key, kind);
    if (o) return o;
    pthread_mutex_lock(&lock);
    Table *t = table;
    uint64_t i = slot_of(t, key);
    if (i != ~0ull) {
        o = t->slot[i];
        if (t->state[i] != LIVE) dead--;
        o->kind = kind; t->state[i] = LIVE;
    } else {
        sweep(t);
        if (used * 2 >= t->cap) t = grown(t);
        if ((o = spare)) spare = o->next; else o = calloc(1, sizeof *o), objects++;
        o->key = key; o->kind = kind; made++;
        for (i = home(key, t->cap); t->state[i] == LIVE; i = (i + 1) & (t->cap - 1)) {}
        if (t->slot[i]) dead--, retire(t->slot[i]); else used++;
        t->state[i] = LIVE; t->slot[i] = o;
    }
    pthread_mutex_unlock(&lock);
    return o;
}
static void finalize(uint64_t key) {
    pthread_mutex_lock(&lock);
    Table *t = table;
    const uint64_t i = slot_of(t, key);
    if (i != ~0ull && t->state[i] == LIVE) { t->slot[i]->kind = 0; t->state[i] = DEAD; dead++; }
    pthread_mutex_unlock(&lock);
}

// ---- the test: 6,000 live objects, half a million made and finalized around them, and readers that ask all the time
enum { N = 6000, STAY = 500 };
static uint64_t keys[N], next_key = 0x100000;
static _Atomic int stop; static _Atomic long wrong;
static uint32_t rnd(uint64_t *s, uint32_t n) { *s ^= *s << 13, *s ^= *s >> 7, *s ^= *s << 17; return (uint32_t)(*s >> 20) % n; }
static uint64_t new_key(uint64_t *s) { return next_key += 8 + 8 * rnd(s, 40); }
static void *reader(void *a) {
    uint64_t s = (uintptr_t)a * 77 + 1;
    while (!stop) { const uint64_t k = keys[rnd(&s, STAY)]; Object *o = get(k, 1); if (o->key != k || o->kind != 1) wrong++; }
    return NULL;
}
int main(void) {
    uint64_t s = 5;
    grown(NULL);
    for (int i = 0; i < N; i++) get(keys[i] = new_key(&s), 1);
    pthread_t t[2];
    for (long i = 0; i < 2; i++) pthread_create(&t[i], NULL, reader, (void *)i);
    for (int k = 0; k < 500000; k++) {
        const int i = STAY + (int)rnd(&s, N - STAY);
        finalize(keys[i]);
        if (find(keys[i], 1)) wrong++;
        const uint64_t key = keys[i] = new_key(&s);
        if (get(key, 1)->key != key) wrong++;
        get(0x80000 + rnd(&s, 20) * 0x40, 2), finalize(0x80000 + rnd(&s, 20) * 0x40);   // (objects on a stack)
    }
    stop = 1;
    for (int i = 0; i < 2; i++) pthread_join(t[i], NULL);
    for (int i = 0; i < N; i++) if (!find(keys[i], 1)) wrong++;
    const Table *e = table;
    printf("%ld made, %d alive: %ld objects, %llu slots, %ld wrong\n", made, N, objects, (unsigned long long)e->cap, (long)wrong);
    return wrong || objects > 3 * N || e->cap > 32768;
}
