# 5. The host layer: an OS at SDK level

Cut at the SDK's public functions, not at the kernel. A title imports 500 to 1,000 of them; the reference port answers 536 natively, 212 more are generated stubs, the rest of the SDK runs lifted (containers, math, formatting, the parts of `libc++` it carries).

## 5.1 Binding

| Kind | When | How |
|---|---|---|
| **replace** | the function talks to the OS | `HOST(mangled_name)`: import *and* SDK-internal definition become a tail call to `void host_x(Ctx *c)`. The guest body is not lifted |
| **entry hook** | same result, faster (`memcpy`, `memset`, `memcmp`, `strlen`, decompressors) | first line of the lifted function: `if (entry_x(c)) return;`. May decline |
| **stub** | not needed yet | logs its first call with LR, returns 0. That log is the work list |
| **patch** | the title's own code | edit of the lifted text by pattern (chapter 4.9) |

A host function reads arguments by AAPCS64 from the context: `x0`-`x7`, `v0`-`v7`, `x8` for returned structs, stack arguments at `[x31]`. It returns in `x0` / `v0` and must not change `x19`-`x28`, SP, or the low halves of `v8`-`v15`.

**Guard against half a replacement.** If you own a mutex type, own *every* function that touches it, including the variants newer SDKs added (`...WithoutInvocationFrame`, `Try...`, `...ForDebug`). One left lifted writes the SDK's own structure and never wakes your waiter: threads that sleep for ever at the first load screen.

## 5.2 Finding host objects from guest objects

Titles hold 130,000 live objects from their start and add 8,000 an area. Every call begins with "which host object belongs to guest address A?". It is the hottest code of the host.

```
1. index in the guest struct  an unused word of the struct (nesting count, padding) holds a 20-bit number i
                              obj = blocks[i >> 10] + (i & 1023);  valid if obj->key == A && obj->kind == MUTEX
2. per-thread cache           16,384 entries, 4 ways a 64-byte line, mixing hash (power-of-two strides are common)
3. shared table               open addressing; beside the keys one LIVE byte a slot, so probes and rehashes
                              never touch the objects themselves
```

- Objects live in blocks of 1,024, **one cache line each, never freed**, only recycled: a stale pointer in a cache is checked by `key` and `kind`, not by a global generation (a global one was invalidated by 25 short-lived objects a frame and always missed).
- A copied, zeroed or re-initialised guest struct fails the check in 1 and falls through to 2 and 3, which number it again.
- Rehash without the live bytes held the lock for 106 ms at 524,288 slots.
- **Finalized objects have to leave the table.** They stay for a while, because the next object at the same address takes them over. Left in until the table is half full, they were 58,000 to 75,000 after five minutes of play, 320 bytes each: 4 MB a minute without end, and the lock held for 5 ms at each doubling. Take one out when a slow sweep meets it for the second time, and move up what lies behind it (`examples/object_table/`, with lookups that take no lock).
- Effect: 1.3 → 0.14 ms a frame of look-ups on the critical path.
- Actors lock the same mutexes in the same order frame after frame: keep "the one locked after me last time" in the object and prefetch its line and the guest's.

## 5.3 Mutex and condition variable

```c
typedef struct { _Atomic uint64_t owner; uint32_t count; _Atomic uint32_t waiting; Thread *_Atomic reserved; SrwLock lk; Futex f; } Mutex;

lock:    if (owner == me) { count++; return; }
         if (CAS(owner, 0, me)) { count = 1; return; }                  /* the usual case: one locked instruction */
         spin 20 µs (frame-critical threads) / 5 µs (others) with pause, retrying
         waiting++ (seq_cst); under lk: retry the CAS; sleep on the futex
unlock:  if (--count) return;
         exchange(owner, 0) (seq_cst);  if (waiting) wake one
```

- No lost wake-up: the sleeper raises `waiting`, then tries the CAS; the unlocker clears `owner`, then reads `waiting`. Both sequentially consistent, so one of them sees the other.
- **Hand-over.** The guest's kernel gives a mutex to its waiter; x86 threads barge. A title that signals its worker, unlocks and locks again at once relies on the hand-over: with barging, one start in four hung. A condition signal therefore *reserves* the mutex for the thread it wakes, others wait until that one had it.
- **Condition signal without waiters** must cost nothing: ~2,500 a frame. The waiter counts itself in *before* it gives up the mutex; a signal that reads 0 returns at once.
- A condition wait checks a generation number, not a flag: `gen` read under `cv->lk`, `signal` adds to `gen`.
- Reader-writer lock in one 32-bit word: bit 31 writer, bit 30 somebody sleeps, bits 0-29 readers. Readers do not enter while a sleeper is marked, or a writer starves.

**Sleeping:** `_umtx_op(UMTX_OP_WAIT_UINT_PRIVATE / UMTX_OP_WAKE_PRIVATE)` is the console's futex. 7 to 8 µs until the woken thread runs: hence the spin in front.

## 5.4 Events and multi-wait

- An event is `{state, manual_reset, generation}`. Auto-reset: exactly one waiter takes it. `Clear` on an auto-reset event is legal and used.
- Multi-wait: holders form lists in guest memory that the title links and unlinks at any time. Keep a table "guest address → number of holders that watch it". A change of an object nobody watches wakes nobody: without this, three idle network threads were woken 8,500 times a second each, 57 % of all context switches.
- Timer events: one service thread with a heap of deadlines.
- **Vsync:** a thread that sleeps until 1.5 ms before the next refresh of the *real* screen (59.94 Hz), then spins. It signals the event and counts. The title's present wait reads that count.

## 5.5 Threads

| Guest | Host |
|---|---|
| stack given by the title | keep it for guest SP. The host thread gets **its own** stack: 8 to 16 MB reserved, only the top backed, growing by a fault handler on an alternate signal stack. Fully backed stacks of 96 threads were 1.7 GB |
| priority 0-31 (lower is better) | one host priority for all; only known background walkers go lower. A full mapping starved the workers |
| ideal core, affinity mask | report them back exactly as given: engines key per-core arenas on "current core number" |
| TLS block, thread region | 4 KB block with TP in the middle, 0x200-byte region with the fields inline SDK code reads |
| FPCR.FZ | MXCSR's FTZ and DAZ, set at thread start, fiber switch and after each `MSR FPCR` |
| name | cut to 15 characters by the host OS: compare prefixes |

**Virtual cores.** Some engines rely on "threads of one core never run at the same time". If yours does (per-core data without locks), let a guest thread hold one of N tokens while it runs guest code and give it up in every blocking call. Costs: queues for tokens, 2.6 s of starvation were seen during loads. Try without first.

**Yield.** The guest's yield hands over the *virtual* core to an equal thread. On the host it is nothing, or one `pause`. A real `sched_yield` there burned over a core in the kernel.

**Short sleeps** (`Sleep(20 µs)` in idle job workers): let at most one or two threads poll, put the others to sleep on the queue's word. Better: find the loop in the lifted code and wait on the word it looks at. Barrier loops of the job system: spin 60 µs, then futex. 44 → 46.6 fps in one place.

## 5.6 Memory calls

- `SetHeapSize(6.9 GB)` and address regions **reserve**; back units of 64 KB at first touch (fault → commit → retry), or eagerly for what the kernel or the GPU will touch without a fault (file reads, GPU imports).
- Give back whole units on unmap and *keep* up to 256 MB of them for the next commits (64 MB while memory is short).
- New memory must read as zero: zero it through a private mapping **before** it is mapped at its guest address, or another guest thread sees garbage for some microseconds.
- Report the console's own memory numbers (total, used): titles size pools by them.
- A commit that finds nothing waits up to 10 s, first asking renderer, heap and page cache to give back. The title's own allocation failing is the end of the title.

## 5.7 Files

- Read straight from the title's image on disk with positioned reads on worker threads; 1 to 4 MB pieces, no user-space cache: the SSD answers 64 KB in 0.5 ms.
- Normalise paths: `//`, `./`, case as the original file system has it.
- **All writes go through one writer thread**: a write call costs up to 60 ms whatever its size, `fwrite` cuts into 4 KB pieces (60 ms each), a rename on the data partition can hold up all file access for a second.
- Save data: whole file to a temporary name, `fsync`, rename, on commit.

## 5.8 Audio

Render at the API level: the title builds a graph of voices → sub-mixes → effects → final mix → device sink.

```
every 5 ms (240 samples at 48 kHz):
  voices:   decode (PCM16, ADPCM: 14 samples in 8 bytes, Opus) → resample by rate × pitch → biquads → volume ramp → mix buffers
  submixes: effects in their order (delay, I3DL2-style reverb, biquad, limiter, aux = a round trip through the title's code)
  final mix → device: 6 channels; fold down: L = FL + 0.707·C + 0.707·SL, same for R
  hand over to the output thread: ring of 3 to 4 blocks
```
- Volumes ramp over a block, never step. Released buffers are reported by pointer identity, in order.
- AVX2 for the mixing loops; no allocation, no lock a game thread can hold for long.
- The output call blocks for a block's length: that is the clock. Never render on it.
- **The microphone.** The title's own analysis runs each sample through filters of hundreds of taps. Lifted, one second of sound took 247 ms for 1,025 taps on a PC, and filled a low-priority core on the console: 30 to 50 fps for as long as a loud note lasts. Do all taps but the last in front of the loop and let the lifted loop do the last one, so its registers and flags stay right: 7.7 ms (`examples/ring_filter/`). A pattern for any hot loop that a patch should leave otherwise alone.

## 5.9 Video

Hardware decoder API → open decoders (dav1d, FFmpeg). Decode **8 pictures ahead** on a thread of its own: one slow picture otherwise stops the title's movie thread, and with it the frame. If a picture has to be dropped, the title's frame counter must follow the picture that is shown: cutscenes wait for the last frame's number.

## 5.10 Input

One controller style, reported consistently. Map by position. Six-axis: the pad's gyro is off after each open. Clamp deadbands to what the title expects (it applies its own). Vibration: guest sends amplitude/frequency pairs for two bands; map to the voice coils' audio port as two tones a hand, or to the two motor bytes.
