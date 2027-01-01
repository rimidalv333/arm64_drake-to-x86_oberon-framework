# 13. Testing, logs, measuring

One round on the console costs 15 to 40 minutes. Everything that can be checked without it, must be, and what comes back must answer more than one question.

## 13.1 On a PC

| Kind | How | Finds |
|---|---|---|
| instruction forms | C against an emulator, random states (`examples/a64_forms/`) | semantics |
| lifted functions | old lift against new, same random memory, calls answered by a hash (`examples/lift_diff/`) | faults of an optimisation pass |
| compile check | changed files with the build's exact flags | typos, in a minute |
| trial link | new objects with yesterday's others | missing names |
| rules in small headers | every decision (evict, wait, pace, cut) is a header without Vulkan or OS | wrong logic, in ms |
| cut-out tests | a script cuts the *real* function out of the real source into a test (`examples/cut_and_test/`, `tools/edit/cut_function.py`) | code that cannot be linked alone |
| model tests | the clever version against a slow obvious one, random input, millions of rounds | rare orders |
| thread tests | writers and readers without pause; ThreadSanitizer; `sched_yield` at interesting places; a run on Arm or a model checker for real memory orders | races |
| shaders | software Vulkan (lavapipe), result against a C version (`examples/vk_compute/`) | packing, offsets, missing barriers |
| SPIR-V passes | `spirv-val` over everything written; old and new on the same input, bits compared | invalid or changed programs |
| a library of the console | its segments mapped on the PC, its imports answered by stand-ins, and a small "GPU" that runs the words it writes: signals, waits, clocks, several frames behind | wrong layouts, waits that nothing ends, lost frames. Three faults went before the console saw the first frame of chapter 11.6, and that ran at once |
| the whole title | the PC build of the same sources, under a debugger, with validation layers | most of the host, half of the renderer |

**Plant mistakes.** Break the code in several ways and see whether the test notices: of 18 planted faults 16 were found, 2 were harmless. A test that never failed proves nothing. ThreadSanitizer on the ring of `examples/recorder_ring/` found a real one that two million ordinary rounds had passed.

**Cut by markers, not by line numbers**, and fail loudly when a marker is gone.

## 13.2 On the console

- One question a run, or several that cannot disturb each other. Write down before what each result would mean.
- Same place, same walk. Compare *by number of draws*, never averages of two walks.
- Every change behind a switch in the settings file: one build answers "with" and "without".
- **Lever test:** when the player stands still for some seconds, the title toggles a setting every few seconds and logs GPU and replay time of each state, A B A B. Ten switches in two minutes, in one scene. It replaced most separate runs.
- Tests in play that check themselves: chapter 9.5.

## 13.3 Log lines that earn their place

Fixed form, one line each, read by scripts (`tools/analysis/`, patterns in JSON):
```
start: version 1.4.0 (a1b2c3d), driver 25.1-7, translator 2ad5..27, changed: OUT_1440=1 SCALE=80
vk: 120 presents, 59.8 fps; a frame: 1842 draws (12 skipped), 96 dispatches
vk: a frame's replay time (ms): submit 8.10, draw 5.20, commands 1.10, descriptors 0.60, queue submit 0.20, slot wait 0.10, present 0.05
vk: GPU time 12.40 ms a frame
vk: frame intervals (ms): 16-18 97.2 %, 18-30 2.7 %, over 30 2, over 40 0, longest 31.4
mem: 1430 MiB free, guest 5210, driver 2980, heap 1310, textures 1105, guard 0
flip: 30 s: 1798 pictures, 99.2 % for one refresh of 16.68 ms, 0.7 % for two, 0.1 % for longer (50.1 ms at most)
slow: frame 81233 41.2 ms: game 12.0, replay 35.1 (pipelines 28.4), gpu 14.2
area: loading 3.4 s, lowest free 603 MiB
```
Off by default (1 to 2 % of a frame). Never one line a frame: keep a table in memory, dump it at the end. Repeated warnings: three, then at powers of two.

The `flip:` line comes from the console's record of its flips: how long each picture *was on the screen*. Intervals between presents can look even while pictures stay for one refresh and for three.

## 13.4 Reading a log, in this order

0. How many runs are in the file? Cut it at the title's start line, and let each run speak for itself. A run with the quiet log has no frame rates, but its memory guard's lines count.
1. First line: the build you think? Which settings differ?
2. `refused`, `failed`, `emergency`, `watchdog`, `outside`, `no function`.
3. fps by draw bucket (`run_summary.py`): which bucket is under the target?
4. Who holds the frame there: replay ms, GPU ms, the rest.
5. Slow frames by reason. Around loads and menus they are expected.
6. Memory: lowest, largest piece, trend from minute 10.
7. What is *missing*: a switch that never reported "on".

## 13.5 CPU sampling without a profiler

One thread cannot read another's registers here, but a signal makes it look at itself.
```c
static void take(int sig, siginfo_t *si, void *uc) {                  /* async-signal-safe: no locks, no malloc */
    Sample *s = &ring[atomic_fetch_add(&n, 1) & MASK];
    s->t = rdtsc(); s->tid = my_tid; s->pc = PC(uc);
    for (uintptr_t *f = (uintptr_t *)BP(uc); k < 8 && in_my_stack(f); f = (uintptr_t *)f[0]) s->up[k++] = f[1];
}                                                                     /* plus the 8 outermost callers: who the thread is */
```
- A timer thread signals each interesting thread once a millisecond: 0.5 % of their time. Do not use one timer for all threads at once if you want costs, do if you want *relations*.
- `-fno-omit-frame-pointer` everywhere, the driver's archive included if you build it.
- Names from the unstripped ELF (`tools/analysis/samples.py`): self, with callers, by thread, by address inside a function (which instruction waits for memory).
- **Slices:** interrupt all guest threads in the same moment and keep the order (`timeline.py`): who works while all others wait, and in which function. That is the critical path.
- Before and after: same place, ≥ 10,000 samples of the thread, compare shares × frame time.

`examples/sampler/` is a complete small one.

## 13.6 GPU timing

- `vkCmdWriteTimestamp2` at `BOTTOM_OF_PIPE` of the pass' last command. Two at each command buffer's ends for "busy" and "idle".
- GPU clock → CPU clock: no calibrated extension. Offset = the smallest `(GPU start − CPU time of the submit call)` seen in the last seconds: a start can only be later than its submit.
- Split idle time: *nothing handed over yet* (your replay is late) against *handed over, started late* (kick thread, chapter 9.4).
- By program: a few programs in turns each frame, both ends serialised, times draws a frame. The serialisation makes sums larger than the frame: use it for ranking.
- Report every 600 presents: top ten passes, top ten programs, barriers by kind, pass breaks by cause.

## 13.7 When it got worse

1. Same with every new switch off? Then it is none of them.
2. Halve the switches. Ten need four runs, or one lever test.
3. No switch: compare source trees and *job lists* of the two builds.
4. Before a bold claim ask: what would the log show if I am right? Is it there?
5. The tool costs, too: "random freezes" once came from an unbuffered stream of the test recorder.
