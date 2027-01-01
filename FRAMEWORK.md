<!-- Docs and reference of arm64_drake-to-x86_oberon-framework in one file (Apache-2.0), made by tools/docs/bundle.py. Change the chapters, not this. -->

---

<!-- file: AGENTS.md -->
# Start here if you are an AI

Framework for turning an ARM64 title of the NS2 generation (**guest**, SoC "Drake": 8 × Cortex-A78C, Ampere) into a native x86-64 program for the **base PS5** (**host**, SoC "Oberon": 8 × Zen 2, GFX10.1.3), at a native 60 Hz. Code is lifted to C ahead of time, the OS is answered at SDK level, graphics calls are recorded and replayed as Vulkan through RADV. All measured numbers come from one finished port, the *reference title*.

It holds knowledge, tables, tools and small tested code. It does not hold a title, a lifter or a renderer.

## What to read for which task
Read what the task needs (42,000 words in all). `reference/` is for looking things up, `docs/` explains.

| Task | Read | Skill |
|---|---|---|
| How it all fits together | docs/00, docs/02 | |
| Can this title be ported? | docs/03, docs/02 2.5 | `assess-title` |
| Lift, jump tables, first boot | docs/04 | `bring-up-lift` |
| One instruction form | reference/a64-to-zen2.md, `examples/a64_forms/` | `add-instruction` |
| OS function, hang, sound, files | docs/05, reference/sdk-surface.md | `bring-up-host` |
| Graphics call, state, format, texture storage | reference/gga-to-vulkan.md, docs/06 | `implement-gga-call` |
| Shader wrong, slow or refused | reference/guest-shaders.md, docs/07 | `debug-shader` |
| Wrong picture, cause unknown | docs/14 first (14.8: by picture) | `fix-wrong-picture` |
| Crash, GPU hang, freeze | docs/14, reference/radv-gfx1013.md | `hunt-crash` |
| Below 60 fps, stutter | docs/09, **docs/15 before proposing anything** | `speed-up-frame` |
| Stages take turns, waits | docs/09 9.4 | `overlap-frames` |
| GPU time, barriers, passes | reference/radv-gfx1013.md, docs/09 9.7 | `profile-gpu` |
| Memory, blurry textures, closes | docs/10 | `keep-memory-safe` |
| Console calls, threads, display, pad | reference/console-calls.md, docs/08 | |
| Upscalers (Sony's QSSR too), HDR, frame generation, movies | docs/11 | |
| Build, link, compiler profile | docs/12 | `carry-profile` |
| A log from the console, sampling, GPU timing | docs/13 | `read-run-log` |
| Any change to the code | docs/17 | `make-safe-change` |
| Plan a whole port | docs/16 | |
| Work with the human, hand over | docs/19 | `write-handover` |
| A word you do not know | docs/18 | |

Skills are `skills/<name>/SKILL.md`: short procedures. If your program does not load them by itself, open the file and follow it. `FRAMEWORK.md` holds docs and reference in one file for chats without folders: do not read both.

## Numbers to keep in mind
**CPU.** 3.2 GHz. Title: logical CPUs 0-12, 0-7 on CCX0, 8-12 on CCX1, 4 MB L3 each, not shared. Miss 146 to 171 ns. Two arithmetic vector pipes. No AVX-512, no VNNI, `pdep/pext` slow. Priorities 256 … 767, lower wins, strictly.
**System calls.** `clock_gettime` 0.8 µs, `mprotect` 26-43 µs, `munmap` 40-54 µs, fault + commit 35 µs, file write up to 60 ms, 64 KB read 0.5 ms.
**GPU.** 36 CUs at 2.23 GHz, 32 KB instruction cache a WGP, 4 MB L2, coherent back ends. No mesh stages, ASTC, D24, DCC, VRS, INT8 dot product. NGG hangs: `RADV_DEBUG=nongg`. Any write in a barrier's source access flushes L2.
**Memory.** 12,016 MiB direct for the title. Reserve 768 MB. Texture arrays ≤ 1,536 texels, single textures ≤ 2,048. `.bss` ≤ 176 MB, TLS alignment ≤ 32. Units of 64 KB, imports of 2 MB, 2 MB lines for heaps.
**Frame.** 16.68 ms at 59.94 Hz. Title, replay and GPU must *each* fit and overlap. Replay 4.4 µs a draw is excellent, 8 is where a correct renderer starts.

## Assumptions that are wrong here
- Desktop Zen 2 figures for FPU and L3. Linux costs for clocks, files and `nice`.
- The driver's own idea of the GPU (GFX10.3). Its L2 flushes are needed. Its "completed" counter is right.
- Task and mesh storage tables follow at 0x610/0x710 (they are at 0x670/0x770). Mesh draws start at 0. A negative viewport height needs a flipped front face.
- `minps` is `FMIN`. `V` by the xor formula is as fast. Exclusives need a lock.
- A PC profile shows what is hot on the console.

## How to work
1. **Look it up:** symptom in docs/14, idea in docs/15, table in reference/.
2. **Run something:** an instruction against the emulator, a shader in software Vulkan, a rule in a header with a test. Code that never ran is a guess.
3. **Evidence in files, summaries in your head:** logs through `tools/analysis/`, never whole. Never open a lifted C file whole.
4. **Work in a copy,** install in one step with a backup (`tools/edit/safe_install.py`). Delete nothing.
5. **One change, one switch, one log line, one number** that shows it works.
6. **One run on the console answers several questions:** 15 to 40 minutes of the human's time each.
7. **Files under the translator's stamp are frozen** (docs/07 7.4). Improvements go behind the cache.
8. **No experiments that can take a console down:** texture limits, reserves, `.bss`, `param.json` (docs/10).
9. **Say what is measured, concluded, guessed.** Answer briefly: result, evidence, next step.

Scope: the framework starts at a decrypted dump of the user's own copy and a console that runs homebrew. Getting either is not covered. A title's code, shaders and data stay on the user's machine.

## Adding to this framework
Symptom → cause → fix (docs/14), idea → why not (docs/15), a row in a reference table, a number with its origin, an example with a test. Generic words: guest, title, GGA. Then `python3 tools/docs/bundle.py . FRAMEWORK.md && bash tests/run_all.sh`.

---

<!-- file: docs/00-architecture.md -->
# 0. Architecture

How a finished port is built and how it runs: processes, address space, threads and cores, data flow, one frame. Every later chapter zooms into one box of this one.

## 0.1 Two halves

**On the PC, once (ahead of time)**

```
decrypted dump ─► loader (at build time)                       fixed addresses, RELA + RELR relocations, imports bound
      │               └─► image.bin  (4 modules, one flat image from 0x80000000)
      ├─► function discovery ─► lifter ─► ~70 C files, 1.4 GB ─► clang -march=znver2 ─► objects      chapter 4
      ├─► import table ─► host functions, generated stubs                                            chapter 5
      └─► shader archives ─► list of every program (stages, environment)                             chapter 7
                                                   objects + renderer + RADV archive ─► lld ─► ELF ─► eboot.bin
```

**On the console**

```
 CCX0  CPUs 0-7   mask 0x00ff                CCX1  CPUs 8-12   mask 0x1f00
┌──────────────────────────────┐  records   ┌───────────────┐ packets ┌───────────────┐  DCBs  ┌──────────┐
│ guest main thread            │ ─────────► │ replay        │ ──────► │ recorder      │ ─────► │ Oberon   │
│ guest presentation thread    │  8-byte    │ core 5 0xc00  │ 256 KB  │ core 4 0x300  │        │ gfx1013  │
│ 5 job workers, audio, loader │  aligned   │ state, handles│ ring    │ vkCmd* → PM4  │        │ 36 CUs   │
│   lifted C + host layer      │            │ → VkObjects   │         │ submit, kick  │        │          │
└──────────────────────────────┘            └───────────────┘         └───────────────┘        └──────────┘
         ▲      guest memory, imported into Vulkan in place (no copies)       │ present ─► flip thread
         └────────────────────────────────────────────────────────────────────┘
```

Three asynchronous stages plus the GPU. A stage never calls into the next one, it only leaves work in a queue.

## 0.2 Address space of the title

| Host address | What | Notes |
|---|---|---|
| low | executable, `.bss` (≤ 176 MB) | flexible memory, paid at load time |
| `0x10_0000_0000` + guest address | **guest window**, 64 GB reserved in 16 GB pieces | the largest reservation granted at a hint was 16 GB. The constant is folded into every lifted load and store |
| ↳ guest `0x8000_0000` | lifted modules' data, guest code addresses (never executed, only looked up) | all code below 4 GB: function table indexes by 32 bits |
| ↳ guest `0x4_0000_0000` | guest heap | 16 GB mark on this platform, 64 GB in the PC build: nothing may assume it |
| ↳ guest `0xF_4000_0000` … `0x10_0000_0000` | address regions handed out from the top down | GPU resources land here: shaders' pointer windows must cover it (chapter 7) |
| `0x20_0000_0000` (128 GB) | host heap, 16 GB reserved | |
| `0x40_0000_0000` (256 GB) | driver's device memory | |

An access from lifted code is `*(T *)(0x1000000000 + addr)`: no translation, no bounds check. Commit granularity is **64 KB**, direct memory is taken in blocks of 64 MB so that a run of units is one mapping.

## 0.3 Threads

| Thread | CPUs | Priority | Work |
|---|---|---|---|
| guest main, presentation, job workers, others | `0x00ff` (+ `0x1000`) | 700, the default; background ones lower | lifted code, host layer calls, GGA recording |
| **replay** | `0x0c00`, one physical core alone | 636 (default − 64) | walks the op stream, resolves state, writes packets |
| recorder | `0x0300` | 636 | decodes packets, calls the driver |
| submit | `0x0300` | 636 | `vkQueueSubmit2`: blocks 3 to 10 ms a frame inside the kernel driver, so nobody may wait behind it |
| kick (made by the driver) | all but the replay's | 636, raised by hand | `sceAgcSuspendPoint`: without it submitted work starts up to a refresh late |
| flip | off the replay's core | 636 | waits for the present fence, queues the flip |
| audio | `0x00ff` | above guest | 5 ms blocks |
| pipeline and texture workers | all but `0x0f00` in play, 12 CPUs in preparation | below guest | compile, unswizzle, decode |
| memory guard | `0x10ff` | 700, 604 only while memory is short | walks the memory map every 200 ms |
| writer | any | low | every file write of the title |

Lower number = served first, strictly. Two rules behind the table: the replay's core is shared with **nobody**, and producer/consumer pairs (replay → recorder) sit in **one** CCX, because a cache line that crosses CCX costs several times an L3 hit.

## 0.4 What moves between the stages

| From → to | Form | Size a frame (2,000 draws) |
|---|---|---|
| guest → recording | `{u32 op, u32 size}` + payload, 8-byte aligned, in host segments owned by the guest's command buffer object | 1 to 3 MB |
| recording → replay | list of recordings per submit, by pointer; dirty page list; captured pages | a few KB + 0 to 2 MB |
| replay → recorder | packets `{thunk, next, size}` + deep copies of all arrays the call points to | 1 to 2 MB through a ring that wraps at **256 KB** |
| recorder → GPU | about 9 command buffers, cut at pass ends, after 512 to 1,024 draws or by expected GPU time | |
| GPU → guest | results written into guest memory in place; a copy right after the writer for what the CPU reads | tens of KB |

## 0.5 One frame at 60 Hz

Two guest frames are in flight, as on the original console.

```
ms      0          4          8          12         16.7
guest   │ frame N: simulate, cull, record ............ ▼ hand over N
replay  │ frame N-1: resolve 2,000 draws × 4.4 µs ......│ idle 7
recorder│   N-1: vkCmd* ................................│
GPU     │ N-2 tail │ N-1: shadows │ gbuffer/forward │ post │ UI ▼ flip
```

The guest's frame loop on its own console: wait for fence N-2 → short block of work that needs the GPU idle → signal "N-1 may start" → go on with N. The port keeps exactly that order (chapter 9.4): the replay plays the role of the GPU's front end. Every place where the host is stricter than the console costs whole milliseconds, every place where it is laxer shows as a flash.

Budgets that hold 60 at 2,000 to 3,500 draws: longest guest chain ≤ 14 ms, replay ≤ 15 ms, GPU ≤ 14 ms. They overlap; their sum does not matter.

## 0.6 Where a new title differs

Same: lifter, runtime, most of the host layer, recorder, replay core, shader back end, platform layer.
New for each title: function discovery's odd corners, SDK functions not met before, GGA ops and formats not met before, the frame loop's exact events, patches, the shader census, hot list and profile.
Expect 80 % reuse in lines and 20 % in time.

---

<!-- file: docs/01-guest.md -->
# 1. The guest: NS2

What the code, the OS and the graphics API of an NS2 title assume. Only what a port has to reproduce. The chip is "Drake" (T239).

## 1.1 CPU

8 × Cortex-A78C, 6 for the title, 998 MHz docked. 64 KB + 64 KB L1, 256 KB L2 a core, 4 MB L3. ARMv8.2-A plus:

| Extension | In titles | For the lift |
|---|---|---|
| LSE atomics (`LDADD`, `SWP`, `CAS`, `CASP`) | everywhere in SDK and engine | one `lock`-prefixed instruction each; `CASP` → `cmpxchg16b` |
| RCpc (`LDAPR`, `LDAPUR`) | C++ acquire loads | plain load on x86 |
| Pointer authentication (`PACIASP`, `RETAA`, `BRAA`, `BLRAA`, `AUTIA`…) | in every function's prologue | sign and check are moves; authenticated branches are branches |
| BTI | landing pads | nothing |
| DotProd (`SDOT`, `UDOT`) | codecs, skinning, compression | written out: no VNNI on Zen 2 |
| FP16 | rare on the CPU | F16C + `float` arithmetic with double-rounding checks |
| `CNTVCT_EL0`, `CNTPCT_EL0` | timers, profilers, spin loops with a deadline | time stamp counter scaled to 31.25 MHz (19.2 on NS1). GPU timestamps have a scale of their own |

**Memory order is weak.** Titles are written with `LDAR/STLR`, `DMB ISH`, exclusives. x86-TSO is stronger for everything but store → load, so `LDAR/STLR` become plain moves, except that a sequentially consistent `STLR` followed by `LDAR` needs the `xchg` a C++ compiler would emit. `DMB ISH` → a full fence (`lock or [rsp],0`) only where it orders a store before a load; a compiler barrier otherwise. When in doubt emit the fence: some tens of cycles in code that is rarely hot.

**Floating point.** `FPCR` starts as round to nearest, no default NaN, FZ switched by the title in places. `FPSR` cumulative flags are read by almost nobody outside libc's fenv. NaN propagation picks the first signalling operand, x86 the first operand. `FMIN/FMAX` propagate NaN and order the zeros, `FMINNM/FMAXNM` do not propagate: SSE's `minps` is none of the two. Float → int conversions saturate and turn NaN into 0; `cvttss2si` returns `0x80000000`.

## 1.2 ABI and runtime

- AAPCS64: arguments `x0`-`x7`, `v0`-`v7`; `x8` = address of a returned struct; callee keeps `x19`-`x28`, `x29`, `x30`, low halves of `v8`-`v15`; `x18` is the platform's. Stack 16-byte aligned.
- `TPIDR_EL0` points into the thread's TLS block, local-exec variables start at **TP + 0x10**. `TPIDRRO_EL0` points to a 0x200-byte region the OS shares with the thread; inline SDK code reads "current thread" and "current mutex owner" from fixed offsets in it. Fill those offsets or the first heap lock aborts.
- Executables are position independent, with `.eh_frame_hdr`, dynamic symbols, `RELA` and packed `RELR` relocations. No text relocations, no JIT in ordinary titles.
- Virtual address space 39 bits. Titles reserve sparse GPU ranges far beyond physical memory: do not put them into a table that is proportional to the space.

## 1.3 OS objects a title uses

Objects live **in the title's own memory** (it allocates `sizeof(MutexType)` and so on). The host keeps its own state elsewhere, found by the guest address. Never write the host's pointers into them: titles copy, zero and re-initialise these structs.

| Object | Semantics that matter |
|---|---|
| mutex | owner thread + recursion count; the kernel **hands** it to a waiter at unlock, others cannot barge in |
| condition variable | a signalled waiter becomes a waiter of the mutex in one step |
| events (light, normal, system, timer) | auto or manual reset; a pulse is not a state |
| semaphore, message queue, reader-writer lock, barrier | FIFO by priority |
| multi-wait | one thread waits on many objects of all kinds, holders linked and unlinked at run time |
| virtual core affinity | a thread has an ideal core and a mask; per-core data without locks relies on "nobody else runs on my core until I block" |
| yield | gives the core to an equal or better thread, not a time slice |

A busy frame makes several thousand of these calls: ~900 mutex locks for each actor thread, ~2,500 condition signals (most without a waiter).

## 1.4 GPU

Ampere: 1,536 ALUs in 12 SMs, 1,007 MHz docked, 102 GB/s shared memory, tiled caching rasteriser.

| Property | Consequence on Oberon |
|---|---|
| Unified memory, 4 KB / 64 KB pages, GPU address = pool address + offset | import the pools, keep addresses |
| **Texture handles**: 32 bits, image index in bits 0-19, sampler index in bits 20-31, into two descriptor pools the title fills | resolve handle → view + sampler at the draw, memoise |
| Handles and buffer addresses read **from constant buffers** by the shader (`c[bank][offset]`) | the replay must read the same constant at the same point of the stream |
| 32-byte texture header, 32-byte sampler record | decode once per pool generation |
| Subgroups of 32 | pin wave32 for programs that use ballots, quad or shuffle ops |
| Task and mesh stages | compute (chapter 6.6) |
| ASTC in hardware | none here: transcode |
| Block-linear storage: GOB of 64 B × 8 rows, blocks of 1 to 32 GOBs | unswizzle, or read in place by a compute shader (chapter 6.4) |
| Clip space y up, depth 0..1 or -1..1 by a mode, window origin by a mode | negative viewport height; it already flips the winding, so do **not** flip front face as well |
| Constant buffers up to 64 KB, 14 a stage; storage buffers by address with no bound | descriptor with offset; pointer page table |
| Fast clears, zero-bandwidth clears, tiled barriers | ordinary clears, passes |

## 1.5 The guest's graphics API (GGA)

A thin layer over command buffers, close to a console API: no validation, no hidden state, no synchronisation.

- **Memory pool** (CPU/GPU access flags) → **buffer** and **texture** = pool + offset. A texture copies its layout from a builder object; titles memcpy texture objects.
- **Command buffer**: the title supplies command and control memory, gets a callback when it is full. Recording from any thread. The finished recording is a **handle** that can be submitted many times or called from another.
- **State objects** (blend, colour, depth-stencil, polygon, multisample, channel mask) are packed words bound by value. Vertex attributes and streams likewise.
- **Sync**: fences written by the queue, events (a 32-bit word in memory written by GPU or CPU, waited for by either), counters reported to memory, conditional rendering on two words.
- **Inline paths**: headers of newer SDKs write GPU methods straight into command memory when there is room. Make "room" always look too small, and every call takes the function you replaced.
- Titles size their heaps from the used command memory the API reports. Report what the real driver would have used.

The renderer sees none of the command words. It sees this API, one level up, and that is why a port is feasible in weeks and not years.

---

<!-- file: docs/02-oberon.md -->
# 2. The host: Oberon

The base PS5's SoC as a homebrew title sees it. *Measured* = on a base console through homebrew; the rest is public knowledge. The later 6 nm revision of the base model ("Oberon Plus", listed by some as GC 10.1.4) has the same units and caches; the Pro is another GPU and out of scope.

## 2.1 CPU

8 × Zen 2 with SMT, two core complexes (CCX) of 4 cores. Up to 3.5 GHz by specification, **3.2 GHz measured** in the mode homebrew titles run in. CPU and GPU share one power budget.

| Logical CPUs | Core | L3 | For the title |
|---|---|---|---|
| 0-7 | 0-3 (CCX0) | 4 MB | yes |
| 8-9, 10-11 | 4, 5 (CCX1) | 4 MB | yes |
| 12 | half of 6 (CCX1) | shared with it | yes |
| 13-15 | rest of 6, 7 | | system |

Affinity mask of the title: `0x1fff`, 6.5 cores.

| Structure | Size | Matters for |
|---|---|---|
| L1I / L1D | 32 KB / 32 KB, 8 ways | lifted code is 3 to 5 bytes for each guest byte: the hot set must be compact, order functions by profile |
| µop cache | 4,096 µops | |
| L2 | 512 KB a core | the replay thread's tables should live here |
| L3 | 4 MB a CCX, victim cache | **not shared across CCX**. Guest threads fill it with their working set: whoever joins that CCX pays |
| TLB | L1D 64 entries, L2 2,048 | 4/16/64 KB mappings of a 6 GB heap miss all the time |
| Store buffer | 48 entries | the store → load window of every lock-free protocol (chapter 4.7) |
| Vector unit | **cut down**: two arithmetic pipes and one for stores (a desktop Zen 2 has four), 160 registers of 256 bits, 36-entry scheduler | at most two vector operations a cycle of any kind. A 4-lane operation done lane by lane is 4 to 12 times worse than on paper elsewhere |

Instruction set for the compiler: `-march=znver2`. AVX2, FMA3, F16C, BMI1/2, `cmpxchg16b`, `clflushopt`, `prefetchw`. Not there: AVX-512, VNNI, `serialize`. `pdep/pext` are microcoded on Zen 2 (18 to ~300 cycles, by the bits set): keep the compiler and yourself away from them (`-mno-bmi2` costs `mulx/shlx`; better not to use the intrinsics).

**Measured latencies and costs**

| Operation | Cost |
|---|---|
| random line, 512 MB set, 2 MB mapping / 64 KB pieces | 146 ns / 171 ns |
| random line, 64 MB set | 141 / 155 ns |
| sleeping thread runs again after its wake-up | 7 to 8 µs on a PC, more here under load |
| `clock_gettime`, any clock | 0.8 µs (a system call) |
| `sched_yield` | a system call; 35,000 to 50,000 in 5 s were seen from guest yields alone |
| `mprotect` of one range | 26 to 43 µs |
| fault + `mprotect` to give a 64 KB unit back | 35 µs |
| map direct memory / unmap | ~2 µs / 40 to 54 µs |
| `mprotect` for a GPU grant | 0.09 ms a MB |
| walk the whole memory map (count free memory) | 0.3 to 1.5 ms |
| read 64 KB / 2 MB from the SSD | 0.5 ms / a few ms |
| a write call into the title's folder | up to 60 ms, any size |

What this makes of a design: no signals or faults on a hot path, no `clock_gettime`, no `yield` loops, no unmapping in play, hot tables under 512 KB, and one thread that owns its cache rather than four that share one.

## 2.2 GPU

Graphics core **GC 10.1.3**, LLVM target `gfx1013`, Mesa family `CYAN_SKILLFISH`. In short: the RDNA 1 (GFX10.1) shader core and geometry front end **plus** ray tracing instructions. The homebrew driver describes it as GFX10.3 (`NAVI21`). Most of the strange behaviour of chapter 8 comes from that gap.

| | |
|---|---|
| Shader array | 2 shader engines × 2 arrays, 36 CUs active of 40 = 18 WGPs, 2,304 ALUs, up to 2.23 GHz, 10.28 TFLOPS FP32, FP16 at double rate |
| CU | 2 × SIMD32. Wave32 native, wave64 as two passes. Up to 256 VGPRs a wave, ~106 SGPRs |
| WGP (2 CUs) | 128 KB LDS, 32 KB instruction cache, 16 KB scalar cache |
| Vector L0 | 16 KB a CU, 128-byte lines |
| GL1 | 128 KB a shader array, read only |
| L2 | **4 MB**, 16 slices, 128-byte lines, write back. CP, shaders, colour, depth and texture all go through it |
| Raster | 4 primitives a clock, 64 colour ROPs in 16 render backends, HTILE for depth, DCC for colour (not usable on images with mutable format or storage use: nearly all of a port's targets) |
| Fixed function | legacy geometry path (VS/GS), tessellation, primitive shaders (NGG). **No task/mesh stages, no VRS, no INT8 dot product, no cooperative matrix** |
| Texture | 144 units, BC1-7, no ASTC, no ETC |
| Geometry path that works | `VS → PS` legacy. NGG stalls on long passes of lit draws: `RADV_DEBUG=nongg` |

**Rules that follow**
1. **Instruction cache: 32 KB a WGP.** A translated shader of 45,000 instructions is 218 KB: it streams from L2 for every wave. Program size is a first-class metric (chapter 7.6).
2. **L2 is the meeting point.** Colour and depth writes are coherent with shader reads through L2, so between passes you flush the backends' own caches, never L2. A write-back-and-invalidate of 4 MB after each of 400 barriers is what a naive port does (chapter 6.5).
3. **Wave32 for vertex and compute, wave64 for pixels** is the driver's default and right. Guest programs with subgroup operations need exactly 32.
4. **Registers bound occupancy.** 1,024 VGPRs a SIMD in wave32: a program with 128 VGPRs gets 8 waves, one with 256 gets 4. Mesh programs run as compute can need 400 live values and spill.
5. **Compute kernels:** a thread that reads 64 texels one after another touches L0 lines in sequence and stalls 64 times. One thread a texel plus LDS lets the sampler work ahead: 2.5 to 14 times faster for the same result (measured on three kernels).
6. **Bandwidth is not the limit, latency is.** 448 GB/s against the guest's 102.

**Queues in the homebrew driver**

| Family | Count | Flags | Use |
|---|---|---|---|
| 0 | 1 | graphics, compute, transfer, sparse | everything |
| 1 | 4 | compute, transfer | runs beside graphics. The reference port makes its extra frames there (frame interpolation of FSR 3.1): 3 to 4.5 ms a frame off the graphics queue |

## 2.3 Memory

16 GB GDDR6 on 256 bits, one physical pool for CPU and GPU.

| Pool | Size | Taken by |
|---|---|---|
| **direct memory** of the title | **12,016 MiB** | guest pages, device memory, host heap |
| flexible memory | small, shared with services on the console | executable image, `.data`, `.bss`, stacks of the system's threads |

- Allocation unit 64 KB (16 KB is the hardware page), better on 2 MB lines. Protection bits: CPU read/write `0x3`, GPU read/write `0x30`.
- Map a unit with CPU **and** GPU rights from the start (`0x33`): the later grant is an `mprotect` over the whole range on the thread that needs the buffer, 634 ms in one session.
- `MAP_FIXED` replacement works in both directions (map over a reservation, reserve over a mapping): never leave a hole, another thread's allocation falls into it.
- Lazily back what the title commits. A title "commits" its 6.9 GB heap at start and touches a part of it.
- Only the executable's own zero-filled data is limited by flexible memory: over ~188 MB the title does not start. Limit at the link: 176 MB.

## 2.4 Display, sound, input

- 1080p, 1440p, 2160p at **59.94 Hz**, 119.88 Hz if the display agrees. Buffers are 4 bytes a pixel in 64 KB tiles. 10-bit PQ/BT.2020 needs `"attribute": 0x20000000` in `param.json`.
- The flip rate can hold each picture for two refreshes: a hardware-exact 30.
- Audio out: 48 kHz float or S16, blocks of 256 to 2,048 samples; 8-channel port for 5.1; separate ports for the pad's speaker (mono) and its voice coils (one channel a hand).
- Pad: report at 250 Hz or more; gyro off until switched on for each handle; triggers through effect records.

## 2.5 Guest and host side by side

| | NS2 | Oberon | Factor |
|---|---|---|---|
| CPU clock × cores for the title | 1.0 GHz × 6 | 3.2 GHz × 6.5 | 3.5 |
| Vector width | 128 | 256, two pipes | ~2 |
| L3 | 4 MB for all | 2 × 4 MB, split | the trap |
| Memory latency | ~150 to 200 ns | 146 to 171 ns | 1 |
| Memory for the title | 9 GB | 11.7 GB, but it also holds converted textures, pipelines, the driver | tight |
| GPU FP32 | 3.07 TFLOPS | 10.28 | 3.3 |
| Bandwidth | 102 GB/s | 448 | 4.4 |

The CPU's factor of 3.5 is eaten by three things: lifted code (1.5 to 3 times more instructions), the replay (work the guest's driver does not have), and latency, which did not improve at all. Everything in chapters 4, 5 and 9 is about one of these three.

---

<!-- file: docs/03-feasibility.md -->
# 3. Is this title worth starting?

One day with your own dump answers most of it. Give each line 0, 1 or 2 points.

## 3.1 The scorecard

| # | Question | 2 | 1 | 0 | Measured by |
|---|---|---|---|---|---|
| 1 | Frame rate on the original | 60 | 30, logic by real time | 30, logic tied to frames | constant in the swap interval, delta-time code |
| 2 | Draws in a busy frame | < 2,000 | 2,000-4,000 | > 4,000 | counting draw calls in a PC run with stubs; engine captures |
| 3 | Mesh programs | none | foliage, small parts | all geometry | control sections with stage 6 and 7 |
| 4 | Memory on its console | < 6 GB | 6-8 | > 8 | first `SetHeapSize`, pool sizes |
| 5 | Engine | already ported once | known, documented | in-house | strings, symbol names of the runtime |
| 6 | Shader programs | < 5,000 | 5,000-30,000 | more, or made at run time | census of control sections in the archives |
| 7 | CPU threads with real work | main + jobs | several long pipelines | many that spin | thread creation, stack traces |
| 8 | Code made at run time | none | a script VM | a JIT | imports that map executable memory |
| 9 | Network needed to play | no | optional | yes | imports of the network families |
| 10 | GPU features without a substitute | none | network upscaler (replaceable) | ray tracing without a fallback | shader opcodes, API calls |

**15-20:** native 60 is a fair goal. **9-14:** 30 for sure, 60 with work. **Below 9:** another title, or 30. A 0 in line 8 or 9 ends it.

The reference title had 1 in lines 2, 3, 4 and 6, and 2 in most others. It ended at 60.

## 3.2 Measure before you believe

```
tools/lift/elf_census.py main.elf          modules, code bytes, functions by FDE, BL targets, switch tables,
                                           BR and BLR counts, exclusives and atomics, system registers, words nobody knows
```
- **Imports by family**, against reference/sdk-surface.md: what an existing host layer has, what is missing. A page of names is a plan for chapter 5.
- **Shader census:** scan the package's data for the control section's magic (decompress the archives first). Count stages, sizes, `HMMA`, `ISBEWR`, 64-bit loads.
- **CPU load:** if any emulator or the original gives a profile: main thread's ms at 1 GHz ÷ 3 is a first guess (rule of thumb: three times the clock, similar work per clock, some loss to the lift).
- **GPU load:** the original has 3 TFLOPS and 102 GB/s. Its *docked* frame fits here at 1080p to 1440p. What does not fit are the things this chip lacks: mesh stages, tensor cores.
- **Memory:** its heap + 2.5 to 3.5 GB must stay under 12.

## 3.3 Red flags, with what they cost once

| Flag | Seen in code as | Cost |
|---|---|---|
| CPU waits for GPU results in the frame | `invalidate` + reads of culling or exposure buffers | weeks; chapter 9.4 |
| foliage by mesh programs | `DrawMeshTasksIndirectCount` | compute stand-in, 3.5 ms of GPU |
| ASTC everywhere | format ids 0x79-0x94 | transcoder, 1.5 GB budget, hitches on turns |
| raw pointers in shaders | `LDG` with addresses from buffers | page table in every program; the usual reason for black or missing things |
| uniforms rewritten right after recording | `UpdateUniformBuffer`, writes into bound pools | no simple parallel recording |
| cutscenes tied to a movie's frame number | counters compared with decoder output | a dropped picture blocks the story |

## 3.4 One page before any code

`templates/PORT-PLAN.md`: the score with evidence, the base you build on, the five riskiest unknowns with the cheapest experiment for each, what "done" means (resolution, rate, an hour without a crash), what will not be done.

---

<!-- file: docs/04-lift.md -->
# 4. The lift: AArch64 → C → Zen 2

Input: executable modules from your own decrypted dump. Output: C that behaves the same, function by function, and an executable's worth of objects. Reference title: 4 modules, 294,522 functions, 17.6 million instructions, 1.4 GB of C, lift 8 min, compile 45 to 75 min.

## 4.1 The guest model

```c
typedef struct Ctx {
    uint64_t x[32];            /* x[31] = SP */
    uint8_t  n, z, c, v;       /* flags, one byte each */
    uint64_t vreg[32][2];
    uint64_t tpidr_el0, tpidrro_el0, fpcr, fpsr;
    uint64_t excl_addr, excl_lo, excl_hi; uint32_t excl_size; int excl_valid;
    volatile uint32_t poll;
    void *thread;
} Ctx;
#define NOESC __attribute__((noescape))
typedef void (*Fn)(Ctx *NOESC);
#define MEM(a) ((uint8_t *)0x1000000000ull + (a))
```

- One C function a guest function: `void f_80012340(Ctx *__restrict NOESC c)`. Guest calls are host calls, so host backtraces are guest backtraces.
- The window's base is a **compile-time constant**. As a global it would be reloaded after every guest store (`-fno-strict-aliasing`: any store may have changed it).
- `noescape` on every context parameter, plus `-mllvm -capture-tracking-max-uses-to-explore=5000`. Without both, LLVM assumes a guest store may hit the context and reloads registers after each one. One hot function: context loads 539 → 278, stores 1,068 → 893.
- `BL` writes LR and calls. `RET` returns; a debug build checks that LR is what the caller set.
- Tail calls: `__attribute__((musttail)) return f_y(c);` keeps the guest's call depth.

## 4.2 Function discovery

Entry points, in order of trust: FDE starts of `.eh_frame_hdr`, dynamic symbols, `BL` targets, `init_array`, RELATIVE/ABS64 relocations that point into code, then code addresses built by code (`ADR`, `ADRP`+`ADD`).

The last group finds callbacks nobody calls directly, and is poison if taken whole: most are jump-table bases and landing pads *inside* functions. Each false entry lifts the rest of its function again. In one title 1,512 of them added 1.68 M instructions (+9.5 %) and one 122 MB file. Rule: drop every built address that lies strictly inside an FDE's `[pc_begin, pc_begin + pc_range)`.

A function's body is everything reachable from its entry without crossing another entry. Branches and fall-through into another entry are tail calls.

**Jump tables.** At each `BR Xn` walk back in the block, then through its dominators:

| Shape | Found by |
|---|---|
| `ADRP/ADD Xt; LDRSW Xo,[Xt,Xi,LSL#2]; ADD Xn,Xt,Xo; BR Xn` | table of 32-bit offsets relative to itself |
| `ADR Xb; LDRB/LDRH Wo,[Xt,Xi]; ADD Xn,Xb,Wo,SXTB/SXTH#2; BR` | byte and halfword tables relative to a code label |
| table register hoisted out of the loop, spilled, or shared by two switches | constant propagation over the function, not only the block |
| bound | `CMP Wi,#n; B.HI default` before it; else the function's end or the next label that is a table |

Everything else is an indirect tail call: virtual calls (`LDR Xn,[vtable,#o]; BR Xn`) are 98 % of those. In one title 2,858 tables were recognised, 27,126 `BR` stayed indirect.

**Indirect calls** go through a call-site cache: 16 bytes of static data a site, `{guest target (high 32) | function offset (low 32)}` × 2. A hit is one compare and a direct-ish call with its own branch predictor slot; a miss searches the sorted function table. An address with no function lands in a handler that logs target, LR and thread: in the first week that log line is your work list.

## 4.3 Instruction semantics that go wrong

| Form | Do | Not |
|---|---|---|
| `SUBS/CMP` flags | `n = r>>63; z = r==0; c = a>=b; v = n ^ ((int64_t)a < (int64_t)b)` | `v = ((a^b)&(a^r))>>63`: clang cannot see `a < b` through it, every signed loop test costs 7 instructions instead of `cmp/jl` |
| dead flags | backward liveness inside the function; flags are dead at `BL` and `RET` | |
| `LDADD`, `SWP`, `LDCLR`, `CAS`, `CASP` | `__atomic_fetch_add`, `exchange`, `fetch_and(~x)`, `compare_exchange`, `cmpxchg16b` | load + store |
| `LDXR/STXR` | `LDXR` remembers (address, size, value); `STXR` compare-and-swaps against that value | a lock: real threads run beside it. ABA is possible and harmless in practice: guests retry |
| `UDIV/SDIV` by 0 | result 0. `INT_MIN / -1` = `INT_MIN` | host `idiv` traps |
| shifts by register | mask to 5 or 6 bits | C's undefined behaviour |
| `FCVTZS/ZU` | saturate, NaN → 0 | `cvttss2si`'s 0x80000000 |
| `FMIN/FMAX`, `…NM` | order −0 < +0, NaN rules of each form | `minss`: returns the second operand on NaN and on equal zeros |
| `FMADD` | one rounding: FMA3 | multiply, then add |
| `FRECPE/FRSQRTE` + steps | the architecture's table, bit for bit | `rcpps`: other bits, drifting animations |
| `TBL/TBX` | index ≥ 16·n gives 0 (or keeps): `pshufb` needs indices with bit 7 set for zero: add `0x70` saturating first | plain `pshufb` |
| `MRS CNTPCT/CNTVCT` | TSC scaled to **31.25 MHz** (NS1: 19.2) by a 128-bit multiply. The SDK checks the frequency at start and aborts on another one | a system call |
| `SVC` | only in SDK code you should have replaced: log and stop | |

Compile flags for lifted files: `-march=znver2 -O1 -fwrapv -fno-strict-aliasing -ffp-contract=off -mcx16 -fno-omit-frame-pointer -mllvm -rotation-max-header-size=0`. LoopRotate alone was 120 s of a 306 s file.

## 4.4 Write marks

The renderer must know which pages the CPU wrote (converted textures, captured buffers). Page protection costs 26 to 43 µs a fault. Instead each lifted store marks its page:

```c
static inline void mark_page(uint32_t p) {                  /* 5 to 7 instructions */
    if (gpu_reads[p >> 3] >> (p & 7) & 1) {                 /* only pages the GPU can see */
        __atomic_store_n(&page_mark[p], 1, __ATOMIC_RELEASE);
        if (!group_mark[p >> 8]) group_mark[p >> 8] = 1;    /* 256 pages: where to look */
    }
}
static inline void mark(uint64_t a, unsigned n) {           /* behind the store. a and n are plain: a store may cross into the next page */
    mark_page(a >> 12);
    if (n > 1) mark_page((a + n - 1) >> 12);                /* a test for "crosses" saves 0.3 ms a frame and costs 20 MB of code */
}
```

- A mark is a **release store after the data**: a reader that sees the mark sees the data (free on x86, but stops the compiler from reordering).
- Do not test the page's byte before writing it: `data in store buffer, mark read as set, reader clears it` loses the write (`examples/page_marks/`). Measured as slower, too (+1.1 ms). The group's byte *is* tested: it is shared by many threads and rarely changes. So it has that race, and the reader looks at a group again in its next two hand-overs.
- **One mark for several stores** through the same base register to the same page. In the reference title 680,000 store sites have 156,000 mark groups.
- Stores through SP are never marked: the guest's stack is not GPU memory. They are a quarter of all store sites.
- Table size follows the address space the title really uses: over 64 GB instead of 512, `.bss` went from 172 to 46 MB.

## 4.5 Registers in host registers

`Ctx` in memory costs 5 cycles a round trip and blocks every optimisation. For functions that run hot, keep the most used guest registers and all flags as C locals:

```c
void f_80a1b2c0(Ctx *__restrict NOESC c) {
    uint64_t x0 = c->x[0], x1 = c->x[1], x8 = c->x[8], x19 = c->x[19], x20 = c->x[20], x21 = c->x[21];
    uint8_t n, z, cf, v;
    ...
    c->x[0] = x0; c->x[19] = x19; f_80a1c000(c); x0 = c->x[0]; x8 = c->x[8];     /* write back what a callee can see, reload what it may change */
```

- Six registers are the sweet spot on 16 host registers. More spill.
- Write back before: calls, tail calls, indirect branches, polls, traps, returns. After a call reload `x0`-`x18`; `x19`-`x28` survive by the ABI **only if every callee keeps them**: lifted code does, host functions must.
- Functions with spliced host code, `setjmp`, or patches keep the context form.
- Only for functions seen running (`tools/lift/hot_list.py`), or the compile time doubles.

## 4.6 Vectors and floats

Naive lifting goes lane by lane through integers. The console's core has two vector pipes, so this is where time goes (27 to 33 % of a busy area's game code before the changes).

| Guest | Naive | Better | Cycles |
|---|---|---|---|
| `FMLA V.4S` | 4 × scalar helper | `vfmadd231ps` + NaN test on the result | 40-60 → 10 |
| `FMUL V.4S, V.S[i]` | loop | `vshufps` + `vmulps` | 45 → 7 |
| `TBL`, `EXT`, `DUP`, `ZIP`, `REV` | byte loops | `pshufb`, `palignr`, `vpbroadcast`, `unpck` | 20-40 → 1-3 |
| `FMIN/FMAX V.4S` | integer compare a lane | `minps` both ways, or/and, NaN blend | 50 → 6 |
| chain of scalar `FMADD` | XMM → GPR → memory → GPR → XMM | the result stays an XMM value from one statement to the next | 70 → 20 for four |
| `LDP Q, Q` / `STP Q, Q` | four 8-byte moves | two `vmovups` | |

**Three levels of float exactness**, chosen by a build switch:

0. *Exact*: NaN payloads, FPSR, denormals as Arm has them. The host operation runs first and its result is kept if it is finite, normal and raised no new flag; else a software path (~180 ns).
1. *Exact in cold code, native in hot functions.*
2. *Native everywhere*: SSE results as they are, `MXCSR.FTZ|DAZ` follow `FPCR.FZ`. Conversions, min/max and estimates stay exact. Differences left: NaN encodings, results that round up to exactly 2⁻¹²⁶.

Go to level 2 only after a differential run (4.8). A trap met there: `x == 0.0f` on bits that came from an integer register is turned by the compiler into an integer test, which a denormal fails while the title has flush-to-zero on.

## 4.7 Memory order

x86 keeps load-load, load-store, store-store. What it does not keep is **store → later load of another address**: the store waits in the 48-entry buffer. Every "set my flag, then look at yours" protocol needs a full fence or a locked instruction on both sides: Dekker-style locks, sleeper counts, epoch schemes, write marks with a summary.
`LDAR/STLR` → plain `mov`. `STLR` followed by `LDAR` in the same function → `xchg` for the store. `DMB ISH` → `lock or [rsp],0` (cheaper than `mfence`), `DMB ISHLD/ISHST` → compiler barrier. `ISB`, `DSB` → compiler barrier, plus an instruction-cache question you do not have.

## 4.8 Testing a lift

1. **Per form:** each distinct instruction form × random states against an emulator library: registers, NZCV, V, FPSR, memory. 574 forms × 60 states took minutes.
2. **Per function:** old lift against new lift. Same random registers and memory, every call answered from a hash of what a callee may see, loops cut by a budget (`examples/lift_diff/`). Compare calls, `x0`, `x19`-`x31`, `v8`-`v15`, memory, marks. A list of ~3,400 functions covers every form the title has.
3. **Step mode:** log the vector registers after each instruction in both, print the first difference.
4. **On the console:** a build switch for each optimisation, so that a wrong animation can be halved to one pass.

## 4.9 Keeping the build alive

- **Chunk boundaries by guest address**, saved beside the image. Cut by size, one longer function moves every boundary behind it: a two-function fix cost 45 minutes.
- **Giant functions** (2 MB of C) take 4 to 7 times the seconds for each MB. Between two top-level labels only `*c` and memory are live, so cut them there into `static uintptr_t s_<addr>_<n>(Ctx *c, uintptr_t label)` pieces and a loop that calls the piece owning the next label. Exact, and 30 % of a first build saved.
- **Hot file in 16 pieces**, callers with callees: 83 MB in one file took 79 minutes.
- **Object cache** keyed by hash of flags + source + every header.
- **Patches** (title-specific edits of the lifted text) match a pattern exactly once, report themselves, and a guard compares the list with the last good lift. A patch that silently does not match any more costs an evening of play.
- **setjmp/longjmp:** wrap the call of the function that calls `setjmp` in a host `__builtin_setjmp` slot; the guest's `longjmp` ends in a `BR` to the saved LR: the miss handler recognises it and jumps to the slot.
- **Entry hooks:** `if (hook_memcpy(c)) return;` as the first line of the lifted function. The host's AVX2 version answers when it can prove the ranges are plain guest memory and the size is worth it (≥ 32 bytes), else the lifted body runs.
- **Polls** (`if (c->poll) …` before each backward `goto`) only if guest threads are multiplexed on virtual cores. Put them at the back edge, behind the body's stores, and pass no context: at the loop header they stop register promotion.

## 4.10 First boot

| Symptom | Usually |
|---|---|
| miss handler: target inside a known function | jump table not recognised |
| miss handler: target outside any | built address of a callback (4.2) |
| abort in the first `malloc` | thread region fields (owner handle, current thread) not filled: every free mutex looks held by the caller |
| wrong `thread_local` values in threads | the SDK's thread start hook sets up the DTV; if you replace thread start, call it |
| endless loop at a counter | `CNTPCT` stub returns a constant |
| works alone, dies with workers | a non-atomic LSE form, guest stack used as the host's, 128 KB host stack under a 2 MB frame |

---

<!-- file: docs/05-host.md -->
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

---

<!-- file: docs/06-replay.md -->
# 6. GGA → Vulkan: recorder and replay

One level above the command processor: the title's API calls become records, records become Vulkan. Reference title: 1,400 to 4,600 draws, ~100 dispatches, ~150 guest barriers, ~200 passes a frame.

## 6.1 Recording

```c
struct Op { uint32_t op, size; /* payload, 8-byte aligned */ };
struct HostRec { uint8_t *seg, *cur, *end; uint32_t refs; uint64_t guest_ctl; };      /* host table, slot index in the guest's object */
```

- One bump-allocated segment chain for each guest command buffer; `OP_JUMP` links segments, `OP_CALL` references another recording by handle. Recording from any thread takes no lock.
- Never write into the title's command memory, never call Vulkan while recording. Report the command memory the real driver would have used.
- **Immediate vs deferred binds.** Some API forms pass a pointer to a handle array that is read when the GPU gets there. Keep the pointer and read it at submit (the title fills it later). Others copy at the call.
- Payload kinds: ~50 ops. State by value (blend, depth-stencil, raster, channel mask: packed words), binds (buffers, handles, streams, targets with view descriptions), draws (array, indexed, indirect, mesh), dispatches, copies, clears, inline updates, events, counters, conditions.
- A finished recording is immutable and shared by reference count: titles submit the same one every frame.

## 6.2 Hand-over

A submit posts: recordings by pointer, the list of pages written since the last submit, and *captured* copies of ranges that the title is known to rewrite before the replay gets there. The replay is one thread. Submits of all guest queues go through it in the title's order, waits on GPU-written events included.

## 6.3 Replay core

```
for op in stream:                                   mega-switch, computed goto
  state op   → write field, bump that group's version
  bind op    → write slot, bump slot version, mark stage dirty bit
  draw       → prepare → emit
prepare: pipeline   = memo[hash(program, state versions, formats)]         4,096 entries on the heap, 1-entry front
         descriptors = for each dirty slot: address or handle → VkBuffer+offset / VkImageView+VkSampler (memos)
         dynamic    = viewport, scissor, cull, depth, stencil, bias, strides if their version moved
emit:    packets into the ring
```

Cost of one draw on Zen 2 at the end of the work: 4.4 µs whole way, **0.41 µs** on the short way (same program and targets as the last draw, only some buffers differ). Structure rules:

| Rule | Why |
|---|---|
| hashes are *updated* when a bind changes, never computed over all state for a draw | 60 slots × 5 stages |
| open addressing, linear probing, power-of-two sizes, keys and values in one array | `unordered_map` divides and follows a node pointer: 2 misses of 150 ns |
| structures of a program's draw path (stage list, descriptor list, pipeline) in adjacent lines, prefetched when the op before is processed | 25 dependent misses at each program change |
| no `thread_local` lookups in the loop: take the pointer once | even with native TLS |
| zero nothing: 1.25 KB of handle state cleared a draw was 32 ns | versions instead of clears |
| `vkCmdPushDescriptorSet` for up to 32 bindings; pools kept, never destroyed in a frame | descriptor buffers gained 0.27 ms: not worth a second path |

**Recorder thread.** Every `vkCmd*` becomes a packet `{thunk, next, op, size}` + closure + deep copies of every array it points to. Single-producer ring, wraps at **256 KB** so that it stays in the L3 both cores share (8 MB: every line comes from memory; 64 KB: the threads chase each other, +33 % CPU). Published at the end of a part or each ~16 KB. The consumer spins 20 to 200 µs, then sleeps on the counter. `examples/recorder_ring/`.

## 6.4 Memory

**Import, do not copy.** `VK_EXT_external_memory_host` over the guest heap in **2 MB** pieces, made at first use, kept in a map by start address. Buffer binding = `(import, offset)`; `bufferDeviceAddress` for pointer-chasing shaders. 16 MB pieces kept 2 to 3.1 GB of guest memory pinned, 2 MB ones 1.2 GB.

**Inline updates** (`write these 16 to 64 KB into buffer B now`): the bytes go into a per-frame stream buffer; draws behind the op bind the *stream copy* for the overlapping range, draws before it the original; at the end of the recording one batched copy writes them back into B. No barrier in the middle of a pass. Keep a sorted list of updated ranges a recording, with an 8-entry "last gaps" cache in front: 90 → 7 ns a query.

**Who may read what, when.** The title keeps frames N and N−1 apart by its fences. Your replay runs later than its GPU would, so three classes appear:
1. never rewritten before the fence: bind in place (nearly all),
2. rewritten in the "GPU idle" block: learn the pages at run time (a page written while the frame in flight has it bound), bind copies of only those: ~20 pages,
3. interface data, rewritten first thing in the next frame: copy at record time for draws without a depth target.

**Block-linear storage.** Offset of byte column `x`, row `y` inside a surface of blocks with `H = 1 << h` GOBs:

```
gob_x = x / 64;  gob_y = y / 8;   blocks_per_row = ceil(width_bytes / 64)
block = (gob_y / H) * blocks_per_row + gob_x
offset = block * H * 512 + (gob_y % H) * 512
       + ((x & 32) << 3 | (y & 6) << 5 | (x & 16) << 1 | (y & 1) << 4 | (x & 15))
```
`H` is the largest power of two ≤ `1.5 · height / 8` (height in texel blocks), at most 16 GOBs; a packaged texture brings its own, up to 32. For a mip level it halves while half a block is still at least as high as the level. Layers are aligned to whole blocks of level 0. `examples/block_linear/` has it with an AVX2 path for whole GOBs. Get sizes exactly right: the title allocates by them.

**Uploads.** A shadow of write generations by page decides whether a texture has to be looked at; a 64-bit hash of its storage whether it really changed. Copy changed rows only. Uploads go into a *second command buffer submitted before the recording's own*: they never end a pass.

**ASTC → BC on the GPU.** Compute pass 1 decodes blocks read **in place** from the import (block-linear addressing in the shader) into an RGBA8 scratch image, exact to the reference decoder, 4 KB of LDS scratch a workgroup instead of private arrays (5 times faster). Pass 2 encodes: BC1 for opaque colour while memory is short, BC7 (modes 1, 5, 6) for the rest; normal and mask maps always BC7: BC1 puts unrelated channels on one line. Pass 3 copies. All levels side by side in one scratch: one or two rounds a texture. Whether alpha is used is read from the endpoint modes of the blocks, not by decoding.

## 6.5 Passes and barriers

- Begin rendering lazily at the first draw; end when targets change, or before anything that cannot be in a pass. Look ahead a few ops: a compute that nothing in this pass reads can be hoisted before it.
- All images in `GENERAL`, one `VkImage` per storage address with `MUTABLE_FORMAT`; layout tracking bought nothing on this GPU (HTILE stays compressed in `GENERAL` with this driver, colour has no DCC here).
- Load op: `LOAD` nearly always. A new depth image starts at the **far value**: cleared to 0 the hierarchical depth buffer rejects all draws until the next clear.
- **Feedback** (a target sampled while drawn): keep the run in one pass in `GENERAL`, with a by-region self-dependency only if a draw reads what the draw before wrote. A pass a draw was 42 ms of GPU, one pass 14.

**What a barrier costs in this driver.** `VkMemoryBarrier2` → flags → `RELEASE_MEM`/`ACQUIRE_MEM`. Any *write* in `srcAccessMask` that names no image is taken as "colour or depth may bypass L2" and becomes `INV_L2`: 4 MB written back and thrown away, 380 to 640 times a frame. On GC 10.1.3 render backends write through L2, so:

| Between | Needed | Send |
|---|---|---|
| draw → sample the target | wait, flush CB/DB caches, invalidate L0/GL1 | stages as usual, **source access 0**, destination `SHADER_READ` plus `COLOR_ATTACHMENT_READ` / `DEPTH_STENCIL_ATTACHMENT_READ`: in this driver those bring the CB/DB flush without L2 |
| compute → compute | wait CS, invalidate L0/GL1 | source access 0, compute stages only, destination `SHADER_READ`; no attachment reads and no `MEMORY_READ` if nothing was drawn since the last barrier |
| copy, fill, update → anything | L2 write back + invalidate (the CP may write beside L2) | full barrier once behind the group |
| anything → CPU | write back L2 | at the end of the recording only |
| guest's "invalidate texture cache" | usually nothing | drop if nothing was written since the last barrier |

Track two bits a command buffer: *memory written by CP*, *targets written*. That trimmed 345 full barriers a frame. A source access of 0 behind a write is outside the Vulkan specification: it is right for this driver on this chip. Keep it behind a check of both, and off under validation. Details: reference/radv-gfx1013.md section 2.

**Parts.** Cut the frame into command buffers so that the GPU starts early and never waits: at pass ends, after 512 to 1,024 draws in a long pass, and, where the GPU sets the pace, whenever the open part holds about 2 ms of work by last frame's timing. 9 a frame is good, 14 was no better.

## 6.6 Task and mesh stages as compute

Per draw: task program → payload buffer; mesh program → vertex records + indices; indirect draw with a tiny vertex shader that fetches its record. `examples/mesh_as_compute/`.

- **Batch** up to 16 draws: one barrier `compute write → indirect, index, vertex shader read` for all. Alone each cost a broken pass, 8 barriers, ~60 µs.
- **Header compute**: for indirect draws the count is known to the GPU only. One small program writes `VkDispatchIndirectCommand` and `VkDrawIndexedIndirectCommand` for all draws of the batch.
- **Shares**: each draw gets a slice of a 96 MB record buffer from what its program used lately × 1.5; the GPU counts what it needed; a batch that overflowed is run again with exact shares.
- Subgroup size 32. `gl_PrimitiveCountNV`-style outputs to a counter. Culling (frustum, cone, last frame's depth) as in the original task stage.
- A few mesh programs have ~400 live values and spill thousands of registers: compile them at preparation, never in play.

## 6.7 Things that look like details

| Guest | Vulkan on this driver |
|---|---|
| y-up clip space | negative viewport height. It reverses the winding already: front face maps straight |
| depth −1..1 mode | `VK_EXT_depth_clip_control` or a line in the vertex shader |
| primitive restart with 8-bit or list topologies | restart enable is state of its own; ignore it for lists |
| quads, quad strips, polygons | index rewriting in a per-count cached index buffer |
| conditional rendering on two memory words | read on the CPU at replay time if the CPU wrote them this frame, else `VK_EXT_conditional_rendering` |
| samples-passed reports into memory | query pool + `vkCmdCopyQueryPoolResults` behind the pass; the title expects last-but-one frame's |
| timestamps | scale to the guest's GPU tick |
| 1×1 clears, clears with scissor | `vkCmdClearAttachments` in the pass, never `LOAD_OP_CLEAR` with a scissor smaller than the target |
| line width, point size | clamp to device limits |
| missing texture handle | 1×1 image: black for colour, **1.0 for depth-compare** (0 = everything in shadow) |
| vertex stream stride 0 | a constant attribute: allowed with dynamic strides |

## 6.8 Presenting

FIFO swapchain of 4. The copy into the swapchain image is the last command buffer of the frame's **last submission** (its own submission: +3 to 5 ms, because the driver's submit blocks). Pace by the screen's 59.94 Hz (`examples/frame_pacer/`). 30 is the flip rate of the video output, not a sleep.

## 6.9 Debugging kit

Frame dump (each draw: state, bound ranges with hashes, target after it as PNG) · skip / only program by hash · stop after draw N · shadow run of any fast path · page-window census · GPU timestamps by pass and program · watchdog: 3 s without a completed submission → dump rings, last ops, exit before the console resets · validation layers on the PC build.

---

<!-- file: docs/07-shaders.md -->
# 7. Shaders and pipelines

Formats, banks and the instruction table are in reference/guest-shaders.md, the driver's side in reference/radv-gfx1013.md. This chapter is about building the machine around them.

## 7.1 From guest binary to GPU code

```
control section + code area
  │ decode 128-bit words, walk branches, find the end
  ▼
control flow graph → structured (dominators; loops with one exit variable; EXIT, KIL as edges)
  │ SSA, one IR for all stages
  ▼
passes: constant propagation → global memory (7.2) → texture handles (7.3) → 64-bit integers to pairs where needed
        → half floats → dead code → info (what the stage reads and writes)
  ▼
SPIR-V, with a fixed binding order over all stages: uniform buffers, storage buffers, texel buffers, images, textures
  │ lean pass over the finished words (7.6)
  ▼
driver (ACO) → pipeline
```
Use an existing GPL recompiler for the older GPUs of the family and lower the new instruction set to its input language: the operations are nearly the same, the encoding is not. Uniform registers become a reserved block of ordinary ones, uniform predicates bits of one more. That is a few thousand lines instead of a compiler.

**The environment.** The translator asks questions whose answers are not in the code: value of a constant word (to fold a handle or a branch), type of the texture behind a handle, size of a buffer, format of a vertex attribute, types of colour outputs. *Record every question with its answer.* The program's cache key is `hash(code) + answers`; a second environment gives a second variant. An answer you forgot to record is a program that is right until the first restart.

## 7.2 Memory accesses

| Address comes from | Becomes | Test |
|---|---|---|
| c0's storage table | storage buffer load with offset | bounds by the size word, if the title relies on it |
| a pointer read from memory | page table + buffer reference | none: unmapped pages lead to zeros |
| constants of a uniform buffer beyond its size | 0 | robust buffer access does it (`VK_EXT_robustness2` semantics) |

```glsl
layout(buffer_reference, std430, buffer_reference_align = 4) readonly buffer Words { uint w[]; };
layout(push_constant) uniform P { uvec2 pages; };                        /* device address of the table */
uint load32(uvec2 a) {                                                    /* a: 64-bit guest address */
    uint i = page_index(a);                                               /* windows by the high word, miss → 0 */
    uvec2 base = Entries(pages).e[i];                                     /* device address of the 64 KB page */
    return Words(base + (a.x & 0xFFFFu)).w[0];
}
```
Two dependent loads instead of one. Keep the entry in a register across loads of the same page: programs read structures. Count the pools outside the windows and log each one.

## 7.3 Handles

A handle is `texture | sampler << 20` from c2, from the title's own uniform data, or computed (`handle = table[i] + slot`). Emit a small postfix program for each descriptor (`push cbuf(b, o); push const; add; and …`) and let the renderer evaluate it at the draw with the bound state. Handles that vary by pixel need descriptor indexing over the whole pool: rare, and slow through a waterfall loop.

The *type* of the texture (2D, array, cube, shadow, multisample) decides the SPIR-V. If the title binds another type later, translate another variant: log it, it is a common reason for black.

## 7.4 What is kept between runs

| File | Key | Contents | Dies with |
|---|---|---|---|
| program cache | FNV-1a 64 of control + code, then answers | SPIR-V, binding info, questions and answers | the **translator stamp** |
| pipeline notes | program key + state record | hashes and state only: 552 bytes a graphics pipeline (formats, blend, masks, topology, vertex layout, samples, dynamic flags) | nothing: independent of the build |
| pack a program | program key | the driver's pipelines | driver build, stamp |
| identifiers | program key | `VK_EXT_shader_module_identifier`: a cached pipeline is made without its SPIR-V | driver's identifier algorithm |

**The stamp** is a hash over every source that can change a translation. If it changes, the first start takes 75 to 90 minutes again. So: those sources live in folders of their own, frozen; the stamp is pinned in a file and checked by the build (`tools/build/stamp.py`); improvements go into the *lean pass* behind the cache, with its own version number, so that only pipelines whose code really changes are built again.

File rules: positioned reads, an index at the end, CRC a record, written by one thread through a temporary name. 117,000 seeks made a start take 24 s, positioned reads in file order 13.

## 7.5 Nothing compiles during play

1. **Census:** walk the title's archives, find all control sections by their magic, pair stages by the title's own program tables. 5,000 to 40,000 programs.
2. **States:** a program alone is no pipeline. Note every pipeline drawn (record above), merge notes of many sessions into one list.
3. **Prepare** at the first start: translate with 12 workers, build pipelines, write packs in 8 MB blocks (single small writes held it at 4 programs a second; then 120 to 200). Mesa's own disk cache off. Then *end the process*: the C heap keeps gigabytes of the compiler's garbage in its pages.
4. **At run time a program is a unit** with states `created → loading → ready → released`. The title creates programs seconds before it draws with them: that is the moment to queue the load. First draw of a unit still loading: move it to the front, wait up to 6 ms. Not known at all: compile on a worker.
5. Meanwhile: leave the draw out if its target keeps last frame's picture, *wait* for skinned characters (they flash) and for full-screen passes (they turn the frame black).
6. Release by count: only units whose programs the title has freed, oldest first, above a threshold. Never one that was loaded and not drawn yet.

## 7.6 Making programs lean

Rewrite the finished SPIR-V word by word (`examples/spirv_pass/` is the frame for it: parse once, collect definitions, uses and decorations, replace). What was worth it:

| Rule | Effect |
|---|---|
| pointer load tests 2-70 buffers, then the page table → page table alone | a vertex program 45,806 → 2,976 instructions. It had been 218 KB of code for an instruction cache of 32, and 0.2 ms for a draw of a few triangles. ~2,700 programs had such a stage |
| address is one buffer's own base plus an offset → read that buffer directly | light loops: five searches a light gone |
| sign flip and absolute value by integer operations → `OpFNegate`, `FAbs` | 200 to 350 a lit pixel program |
| `attribute · (1/w) · w` → attribute | three instructions and a dependency |
| constant loop with ≤ 8 rounds that indexes arrays → unrolled | no scratch array |

Rules of the game: touch **no arithmetic of a vertex stage** (a scene drawn twice must meet itself to the bit); if a form is not recognised exactly, leave the module as it is; `spirv-val` in tests; run old and new on random inputs in software Vulkan and compare bits.

Find candidates: `tools/shader/spv_stats.py` for size and loads by kind; the driver's executable statistics × draws a frame; then GPU timestamps by program.

## 7.7 Debugging a wrong program

1. Which draw? Skip draws by program hash until the fault disappears (binary search over a list in the settings file).
2. Which stage? Replace the fragment stage by a constant colour: shape right → the fragment stage is wrong.
3. Which value? Write an intermediate value as colour: build switch "output SSA id N".
4. Compare with an interpreter: evaluate the *guest* instructions for one invocation on the CPU with captured banks, and the SPIR-V in software Vulkan. First differing register = the instruction.
5. Typical results are in chapter 14.

| Picture | Look at |
|---|---|
| black, only in shade | pointer load outside the windows; shadow map bound late (a missing one must read 1.0) |
| white or see-through | pipeline left out; NaN in a target |
| noise that moves | registers of an output that is never written; uninitialised payload |
| facets flicker between two passes | positions differ in the last bit: contraction, or another order of operations |
| wrong only on this GPU | subgroup of 64 in a fragment stage; `min(NaN, x)`; implicit derivatives in a loop |
| right after a restart, wrong before | an unrecorded question (7.1) |

---

<!-- file: docs/08-platform.md -->
# 8. The console as a platform

What has to exist under the host layer and the renderer. Declarations, constants and error codes: reference/console-calls.md. How a console comes to run homebrew is outside this framework.

## 8.1 The executable

```
clang 18, -target x86_64-sie-ps5 -march=znver2      lld, position-independent, 16 KB pages
  → ELF → converter (rebuilds the dynamic tables and PT_TLS in the console's form) → eboot.bin
title folder: eboot.bin · sce_sys/param.json, icon0.png · sce_module/libc.prx · data
```
- One static program: lifted code, host, renderer, driver, codecs. No loading of libraries at run time; `dlopen` becomes a switch over names.
- Segments: text, read-only, relro, data, dynamic, TLS. **Before `.data` come `.tdata` and `.tbss`:** the converter stores the data segment only up to its last section that is not TLS, and initial values behind it load as zeros.
- `PT_TLS` alignment ≤ 32: "alignment of segment 7 is 40. it must be less than 32" (hexadecimal: 0x40).
- Compile with `-fno-emulated-tls -ftls-model=local-exec`; at a ThinLTO link add `-mllvm -emulated-tls=0`, because the SDK's linker wrapper passes the opposite. Emulated TLS is a call and two loads an access, dozens a draw.
- Check at start that a second thread sees its own, *initialised* copy of a `thread_local`, and stop with a clear line if not. The failure is otherwise far from its cause.
- Unwinding: `.eh_frame_hdr` in its own segment; C++ exceptions work with the SDK's libunwind.

## 8.2 Start-up, in order

1. Standard error to the kernel log. First line: version, build, driver revision, translator stamp, changed settings.
2. Settings file into the environment (`examples/settings_file/`): before *any* static object reads a switch.
3. TSC frequency, own clock. Signal handlers with an alternate stack for each thread.
4. **Reserve** address space: guest window, heap ranges, scratch. In pieces of ≤ 16 GB, at fixed addresses, before the driver takes its own.
5. Parachute (128 MB of direct memory held back). Memory guard thread.
6. Microphone port, if you want one: late it is refused.
7. Vulkan instance, device, swapchain, a first picture. `sceSystemServiceHideSplashScreen`.
8. Caches: stamps compared, or the first-start preparation.
9. Lifted image copied to its place, relocations, `init_array`, the title's `main` on a guest thread.

`catchReturnFromMain`: ask the shell to close the title (`LoadExec("exit")`), then sleep. Everything else counts as a crash.

## 8.3 Threads and cores

Priorities are strict: 256 first, 767 last, 700 default, first in first out among equals. The title gets 13 logical processors (`0x1fff`): 0-7 on the first core complex, 8-12 on the second (12 shares its core with one the system uses).

| Thread | Mask | Priority | Spins, then sleeps |
|---|---|---|---|
| guest threads | `0x10ff` | 700 | 20 µs on frame-critical locks, 5 µs elsewhere |
| replay | `0x0c00` | 636 | until work: 20-200 µs, futex |
| recorder | `0x0300` | 636 | the same |
| submit, present, flip | `0x0300`, or all but the replay's core | 636 | futex |
| driver's kick thread | as submit | 636 (found by its first call, raised by hand) | in the kernel |
| compile, load, texture and file workers | `0x10ff` | 700 or less important | futex |
| memory guard | `0x10ff` | 700; 604 only while memory is short | timer, 200 ms |
| log writer, sampler's writer | `0x0300` | 760 | timer |

Rules behind the table:
- `nice` and `setpriority` do **nothing** here. Code from another system that lowers its helpers that way leaves them level with the title's threads. Use `scePthreadSetprio`, in the thread's first lines.
- The recorder must not come before the submit thread: at a higher priority it kept finished work from being handed over.
- Producer and consumer of a ring sit on **neighbouring cores of one complex**. The L3 is 4 MB for each and is not shared across.
- The replay owns a physical core: nothing on its SMT sibling. A read-ahead thread there gained as much as it took.
- Never place renderer threads at a high priority into the guest's complex: −5 to −8 fps in light scenes, because they push the title's main thread off its core.
- One service thread that woke 20 times a second at the highest priority moved a guest thread onto the recorder's core each time: 6 to 8 ms stalls of the replay on a ring that was nearly empty.
- Threads of libraries and of the driver inherit from whoever caused their creation. Wrap `pthread_create`, log name, creator, mask, priority once.

## 8.4 The C heap

The SDK's allocator maps segments of 2 MB and multiples, places them on 64 KB lines, and gives a segment back only when it is completely empty.

| Change | Gives |
|---|---|
| segments on 2 MB lines, virtual and physical (wrap map and unmap) | a miss costs 146 instead of 171 ns |
| blocks of 16 KB to 1 MB from an own heap: 2 MB chunks, a bitmap of 4 KB pages, lowest address first, empty chunks unmapped | 377 MB of empty segments gone |
| `malloc` of frame-lifetime data replaced by arenas in the replay | no lock on the hot thread |
| allocation log by call site, sampled 1 in 64, dumped at a button | who grows: 0.6 to 2 MB a pipeline compiled in play |

## 8.5 Faults as a tool

`SIGSEGV`/`SIGBUS` arrive on the thread that touched the page, with address and registers. Used for: committing guest memory at first touch, growing stacks, reading cold units back, page-exact write watching in tests.
```c
static void on_fault(int sig, siginfo_t *si, void *uc) {
    const uintptr_t a = (uintptr_t)si->si_addr;
    if (in_window(a) && commit_or_open(a)) return;                /* 35 µs; look again under the lock: another thread may have done it */
    if (in_a_stack(a) && grow_stack(a)) return;
    crash_report(sig, a, uc);
}
```
- The handler runs on the alternate stack: a stack overflow is one of its cases.
- Sequential faults: open 2, 4, 8, 16 units at a time.
- System calls do **not** fault on unmapped or protected buffers, they return `EFAULT`: touch or open ranges before `read`, `_umtx_op`, GPU use.

## 8.6 Crash report and watchdog

**Crash:** signal, address, registers, guest thread name, function name from the address table (sorted array of starts, in the executable), frames by `rbp`, last 64 log lines, memory numbers. Plain system calls into a file opened at start: no `malloc`, no `printf`. A guest PC is a host PC here, so the stack reads like the title's own.

**GPU watchdog, 3 s** without a finished submission while work is out: write the ring's state, last begun and last finished markers (`VK_AMD_buffer_marker`), the last 200 record ops with program hashes, then end the title. Waiting longer lets the system do it, and a hard reset can damage installed software.

**Memory guard:** chapter 10.

## 8.7 Logging

`log()` formats into a lock-free ring, a thread writes batches every 250 ms to the kernel log. One direct write from the replay thread once took 140 to 310 ms. Off by default: 1 to 2 % of a frame in heavy scenes. Every line starts with a time and an area prefix, so that scripts can read it (chapter 13).

## 8.8 Display

- Swapchain of 4 in FIFO order, 1080p, 1440p or 4K, chosen at start.
- 59.94 Hz. Even pacing at 60: hand over one frame a refresh, about 3 ms before the blank; a frame that is late by less than 2 ms still makes it. At 30: every second blank, not every 33.33 ms.
- 120 Hz: ask `IsOutputSupported(15)`, `ConfigureOutput(15)`, back to 1 at exit.
- HDR10 needs no change of the driver: same buffers, another format code at registration (`examples/ps5/hdr10_output.c`), plus shaders that write PQ.
- 120 pictures on a screen of 60: flips at the next *line* put two into each refresh, with a cut between them. For a look at the picture only.
- Variable refresh (48 to 119.88 Hz), as far as other projects' code and simulated screens go; not yet seen on such a screen here:
  - The title's `param.json` has to ask for it, then two calls let the output go and hold it again (reference). Let go only after a first picture has been on the screen.
  - Nobody flips: the link idles at 48 refreshes a second. Do not take that for a screen of 60, and do not pace by it.
  - Hold it at an even rate for made frames and for a cap under 48.
  - Show in the menu whether the screen really follows. It needs the TV's and the console's own settings, too.

## 8.9 Pad and sound

- Pad by polling at ~250 Hz on its own thread; the guest reads the latest state plus the samples since its last call.
- Voice coils (port type 10) take the guest's two-tone vibration nearly as it is. Switch the pad to mode 1 first, back to 2 when the port closes.
- Pad speaker: port type 4, mono.
- Rumble on the adaptive triggers: short pulses, and only while a trigger is held. Given to them as a steady strength, they shook in 898 of 900 steps of a test, touched or not. Let the triggers go while a menu is up: the guest's pause flag covers only some of its menus.
- Sound output thread: priority above the guest's threads, grain 256, three blocks ahead (16 ms).

---

<!-- file: docs/09-native-60.md -->
# 9. The road to a native 60

Goal: the title at its own 60 frames a second on the base PS5, with no made-up frames. All numbers come from one finished port (the *reference title*: an open-world action adventure, 1,500 to 4,600 draws a frame) unless a line says *estimate*. Use them to judge your own, not as promises.

## 9.1 The budget

A frame has 16.7 ms. Three things run through it, and **all three must fit at once**:

| Pacemaker | What it is | Reference title, busy places, at the end |
|---|---|---|
| The game | its own threads: simulation, culling, jobs, recording GGA commands | 6 to 16 ms on its main thread and 5 workers |
| The replay | one host thread that turns the recorded GGA stream into Vulkan calls | about 4.4 µs a draw: 9.6 ms at 2,000 draws, 15.9 at 4,600 |
| The GPU | everything drawn | 12 to 14.5 ms |

When each is near 16 ms, speeding up one of them gives almost nothing. Early on, one is far over: work on that one. Later you go round all three again and again.

`tools/analysis/frame_model.py` plays this through with your own numbers.

**First law:** a frame is as long as its longest chain of things that wait for each other, not as the sum of the work. Look for waits before you look for slow code.

## 9.2 Where the reference title started and ended

Native frame rate by draws in the frame. Each row is a round of work, days apart.

| After | 1,000 to 2,000 draws | 2,000 to 2,600 | 2,600 to 3,300 | 3,300 to 4,600 |
|---|---|---|---|---|
| A correct, tuned, "one after the other" renderer | 42 fps | 40 | 36 to 39 | not reached |
| Present and submit on their own thread, barriers trimmed | 47 to 53 | 39 to 46 | 35 to 40 | |
| Game and replay overlapped in the console's order (9.4) | 52 | 37 to 42 (the game itself) | 42 to 46 | 42 to 46 |
| No GPU wait at the frame's end, faster lifted code (9.4, 9.6) | 60 | 60 | 55 to 57 | 49 |
| Look-ahead, short way for similar draws (9.5) | 60 | 60 | 57 to 60 | 51 to 57 |
| Better hot list, locks, 2 MB lines, GPU programs made leaner (9.6, 9.7) | 60 | 60 | 60 | 58 to 60 |

Before any of that, the same port ran at 30 with frame generation, and the common opinion was that 60 is impossible on this CPU. The three beliefs that were wrong:
1. *"The CPU is too slow."* The game's own CPU work was about 6 ms a frame. The rest was waiting.
2. *"The replay must be spread over threads."* Four attempts were all slower (chapter 15). One thread with warm caches wins.
3. *"The GPU is fine."* It was, until the CPU stopped holding it back.

## 9.3 Stage 0: correct first, then measurable

Do not start here with a renderer that still draws wrong things. You need:
- a **log line every 120 presents** with fps, draws, and the replay's milliseconds,
- fps **by draw-count bucket** (never compare averages of two walks),
- for each slow frame **who held it**: game, replay or GPU,
- an **off switch for every change**, read at start from a text file on the console. No rebuild to compare.

Chapter 13 has the formats. Without these four you will argue with noise.

## 9.4 Stage 1: let the game and the replay overlap

This is the largest single win: 8 ms and more a frame.

**The problem.** A simple replay runs *after* the game: the game records frame N, hands it over, then waits on the fence of the frame before, which the host signals when the GPU is done. The replay reads the game's memory in place (uniforms, vertices, descriptor pools), so the game must not change it meanwhile. Result: game time + replay time + GPU waits, one after the other.

**What does not work well:** copying everything the game may change ("snapshots"). It is correct if you are careful, but on the reference title it was 4,300 copies, 12.6 MB and 6,000 look-ups a frame: 4 ms of the replay's 20.

**What works: answer the game's calls in the console's order.** The game was written for hardware that has two frames in flight. It already knows what it may touch when. So:

1. Read the game's frame loop in the lifted code. Find: the fence wait, the block of CPU work right after it (things that may only change while the GPU is idle), and the event it then signals so the next frame's command buffers may start.
2. **Let the game go on when its frame is recorded** by the replay, not when the GPU is done.
3. The game signals the next frame. Only then make it wait for the GPU, and as late as possible: at the first place where the next frame writes something the GPU may still read. In the reference title these were five functions.
4. Pages the game writes in its "GPU is idle" block, although the frame in flight has bound them: **learn them at run time and bind copies of just those** from then on. There were about 20 pages.
5. Small frames (under about 1,000 draws) wait at once, as before. There is nothing to win and less can go wrong.

**The handshake**, for a title that works like the reference one. Frame N−1 has just been recorded by the title, N−2 is on the GPU:
```
title's main thread                        host's answer                                             replay, GPU
submit(N−1); fence F[N−1]                  number it, push                                           N−1's stream stops at "wait for event E"
sync_wait(F[N−2])                          return when N−2 is RECORDED; owed = F[N−2]
"GPU is idle" block, ~20 pages             note what it writes (write marks, window_begin/end)
signal(E)                                  push                                                      replay starts N−1 now, GPU still at N−2
simulates N …
first write of data the GPU may read       if (owed) wait_gpu(owed), owed = 0                        N−2 is done by now, nearly always
invalidate(range) before a CPU read        wait for the range's writer, but NEVER for a submission
                                           newer than the last fence the title itself waited for
```
```c
/* replay thread: which pages must be bound as copies */
on_bind(a, n, frame):        for (p in pages(a, n)) last_bound[p] = frame;
on_window_end(frame):        for (p in written since window_begin) if (last_bound[p] == frame - 1) guarded[p] = 1;      /* wrong once, right from then on */
bind_buffer(a, n):           return any_guarded(a, n) ? copy_to_frame_stream(a, n) : in_place(a, n);
```
How to find the places in the lifted code: log the link register of `sync_wait`, `signal` and the first `submit` of a frame, open the function around them, and list what the jobs between wait and signal store to (write marks tell you at run time).

**Reads of GPU results** (culling depth, exposure, visible-pixel counts) are the traps:
- The contract is "the results of frame N-2 are there, those of N-1 may or may not be". Things that must match carry their frame's number. Always give the older one, consistently. Mixing N-1 and N-2 by the GPU's timing makes distant shadows flash.
- **Copy a result right after the program that writes it** and hand the CPU the last complete copy. If there is no new copy, give **the last values again, never zeros**: an empty exposure meter makes the whole picture step in brightness. (743 of 40,000 reads had nothing new. Enough to see it.)
- If the game resets the result buffer after reading, let the GPU do the reset itself, in order.

**The interface is a special case.** The GPU draws it last; the CPU writes its data first in the next frame. With real overlap, icons and text turn into garbage, and panels that are drawn once and kept stay wrong. Draws without a depth target (interface, small pictures, full-screen passes) read copies made when they are recorded.

**Then remove the waits on your own side:**
- Submit on a thread of its own. On this platform `vkQueueSubmit2` does not return while the GPU is still at earlier work: 3 to 10 ms a frame were lost under a lock.
- Present from that thread too, right after the submit: 3.5 ms off the replay thread.
- Free memory, write files and compile on other threads. Always.

**Check:** log what the game waits for at its frame's end, in ms. It went from 3.5 to 5.7 ms down to under 0.3.

## 9.5 Stage 2: what one draw costs

From 8.4 to 4.4 µs a draw. In the order of what they gave:

| Technique | Why it helps | Measured or estimated |
|---|---|---|
| **A short way for a draw that is nearly the last one.** If program, pipeline class and render targets are the same, bind only the buffers and textures that differ and draw | in heavy scenes the program changes ~400 times among 3,500 draws | 0.41 µs a draw against 3.95 |
| **Extend it** to programs that follow pointers, and across changes of cull mode, depth bias, vertex format, viewport, scissor | those broke most runs | 4 to 6 ms of 19 in the heaviest place (*estimate*, confirmed in direction) |
| **Fetch ahead.** Note once what a program's draw touches. While making one draw, prefetch for the next | over half of the thread's time was the first look at something not in the cache; a miss is 150 ns | 2,550 → 2,100 ns for a made-up draw on a PC |
| **Memo tables** for program and pipeline look-ups, a few hundred to 4,096 entries, on the heap, with a one-entry "same as last time" in front | the state is hashed for every draw otherwise | −0.4 to −0.85 ms a frame |
| **Record into a ring for a second thread** that makes the driver calls. Let the ring go round in **256 KB**, not 8 MB | it stays in the L3 the two threads share | |
| **Pack a draw's descriptors** into one piece in that ring | | |
| **Your own clock from the time stamp counter** | `clock_gettime` is a system call here, 0.8 µs; 200 a frame, 3.4 % of the thread | |
| **Side work off the thread:** motion notes for the upscaler, looking for written pages, freeing | | 0.8 to 1.3 ms for the motion notes alone |
| **Clear less.** Do not zero 1.25 KB of handle state or copy 27 KB of saved state for each draw | | 32 → 15 ns for the handles |

**The short way, in order of its tests** (each a compare of words that sit in one or two cache lines):
```
same program serial?  same targets and pass open?  same state words except {cull, bias, stencil ref, viewport, scissor}?
same vertex formats?  no program part pending?     no uniform overlay over a changed range?
→ for each changed slot (bit mask from the bind ops):  buffer → {VkBuffer, offset}  from the import table, one-entry memo a slot
                                                       handle → descriptor           from the slot's version, one-entry memo a slot
→ push only those descriptors, set only the dynamic state that moved, draw
anything else → whole way, which also refreshes the short way's record
```
The record of a program (stages, descriptor list, pipeline memo, dynamic masks) is laid out for this path: 12 cache lines, fetched while the draw before it is made.

**Make shortcuts prove themselves.** The short way for similar draws compares its result with the whole way: the first 2,000 draws, the first 16 of each program, then one in 64, later one in 256 and 1,024. A difference is a line in the log; the third one turns the shortcut off for good. This let a very risky optimisation ship without a single wrong picture. `examples/self_check/` has it.

**When nothing large is left,** the profile is flat, the top line is 0.14 ms, and half of everything waits for memory. Then only fewer draws, better locality or a better compiler profile help.

## 9.6 Stage 3: the game's own lifted code

- **Find the hot functions on the console, not on a PC.** The list taken over from a PC version had 680 functions; samples of all threads on the console showed it covered 73 % of the lifted code's time. A list of 4,157 functions covered 96 %. Those are built at `-O2` with a profile, split into 16 files so that they compile side by side. The rest at `-O1`.
- **Registers and flags as C locals** in hot functions instead of loads and stores to a context struct. With it scalar floats kept in vector registers, one write mark for several stores to a page. 45 % fewer instructions, 41 % fewer memory operands in the functions counted, 0.83 of the time on a PC.
- **Host floats for guest floats** (no status flag bookkeeping), if your title does not depend on it. Test it: 9 of ~4,060 functions differed, in the sign or payload of a NaN or in denormals. One real trap: the compiler turns `x == 0.0` on bits that came from an integer into an integer test, which a denormal fails while the game has flush-to-zero on.
- **Splice in host `memcpy`, `memset`, `memcmp`, `strlen`, `strcmp`** at the entry of the guest's versions (`examples/fast_memcmp/`).
- **Job systems:** the guest's workers spin and yield. Let barriers wait on their mask word (a futex-like wait), spin 60 µs before sleeping. That alone gave 44 → 46.6 fps in one place.
- **Locks:** give each guest mutex a fixed index and keep its words in one cache line. Prefetch the mutex that was locked after this one last time. Big shared lists (recorded command buffers) go under many small locks by address.
- **Heap on 2 MB lines:** a cache-missing look costs 146 ns there, 171 on small pages. Worth it for the title's own heap, not for everything (it can double a heap's footprint).

## 9.7 Stage 4: the GPU

Measure by pass and by program before touching anything (GPU timestamps, a report every 600 presents).

- **Barriers.** The driver turns *any* write in a barrier's source access into a full L2 write-back. This GPU's colour and depth caches go through L2, so between passes it is never needed. 345 full barriers a frame were trimmed. Drop colour and depth flushes where nothing was drawn.
- **Passes cut in two.** Compute in the middle of a pass ends it. Batch the compute before the pass; resume the pass without a full barrier if its targets are the same and nothing it wrote is read. 115 of 212 passes only continued the one before.
- **Mesh shaders.** The base PS5 has none, so task/mesh programs run as compute (chapter 6). One at a time each cost a pass break, 8 barriers and ~60 µs. In batches of up to 16 with headers made on the GPU: 3.5 ms a frame in all, from about 9.
- **Your shader translator can be the bug.** Every pointer load tested its address against each of 2 to 70 storage buffers. With a page table alone one vertex shader went from 45,806 instructions to 2,976. A single such program was 15 of 25 ms in one room. Look at instruction counts per program, sorted by draws × cost.
- **Compute shaders you add:** a thread per 8×8 tile that reads its 64 places one after another misses the 4 MB L2 on nearly every read. One thread per pixel that shares through group memory is several times faster for the same result: 5.66 → 1.6 ms, 2.43 → 0.4, 1.61 → 0.11.
- **Dynamic resolution** as the safety net only: step down (never under 75 % of the output's lines at 1080p, 60 % at 1440p) only while the *GPU* is what holds the frame, and back up after. If it reacts to CPU-bound frames, you lose quality for nothing.
- Effects that hide 30 fps (motion blur) are pure cost at 60.

## 9.8 Threads and cores

The CPU has two clusters of 4 cores / 8 threads with **4 MB of L3 each**. Crossing between them is the hidden tax.

- Game threads on cluster 0. Replay thread and its recorder on cluster 1, **on neighbouring cores of the same cluster**, so the ring stays in their L3.
- Never pin renderer threads into the game's cluster at a high priority: −5 to −8 fps in light scenes, because they push the game's main thread off its core.
- **Priorities are strict.** A lower number is more important here. A service thread that wakes 20 times a second above everything else moves a game thread each time, which lands on the recorder's core, which then stalls the replay for 6 to 8 ms. Symptom: rare long waits on a ring that is almost never full. Give service threads cores of their own and a low priority, and raise it only in the emergency they exist for.
- The driver starts helper threads (it kicks the GPU, it flips the screen). They inherit the priority of whoever called first. Find them and place them on purpose.

## 9.9 Hitches

Average fps hides them. Log every frame over 25 ms with what it did. In the reference title they were, in the order found:

| Cause | Fix |
|---|---|
| Pipelines compiled when first drawn | everything seen once is prepared before play, notes of all sessions go into one list (chapter 7) |
| Small files written on the replay thread when something new was learned, 30 to 60 ms each | a thread of its own writes everything of a second in one write |
| An unbuffered C stream (`setvbuf(_IONBF)`) for a test recording: a system call per byte, all file access stood still for 1 to 2 s | one big write, one writer |
| Descriptor pools made in the middle of a frame, up to 300 in a burst | a worker makes them ahead |
| Counting free memory by walking the console's memory map on the replay thread, 4 times a second | one low-priority thread does it |
| Textures freed and loaded again when the camera turns back | keep them 5 to 30 s, longer while memory is free |
| Pipelines loaded from disk on first use after a start | load everything likely before play; the rest stays (49 loads, 406 ms in the first minute) |

## 9.10 A ladder for a new title

1. Correct picture, 30 fps, no crash for an hour. Metrics of 9.3 in place.
2. Submit and present off the replay thread. No file, no free, no compile on it.
3. Read the frame loop. Overlap in the console's order (9.4). Test the interface, exposure, shadows and glows first: they break first.
4. Console samples of all threads. Hot list from them, `-O2` and a compiler profile for game and renderer.
5. Per-draw work: memo tables, look-ahead, the short way with its self-check.
6. GPU by pass: barriers, pass breaks, mesh batches, the three most expensive programs.
7. Hitches, one cause at a time.
8. Only then: fewer draws (shadow distance, foliage radius), as options, because they can be seen.

**Exit test:** 10 minutes of normal play with 90 % of the two-second windows at 59.5 or more and no frame over 40 ms outside loading. The reference title reached 93 % and none.

---

<!-- file: docs/10-memory.md -->
# 10. Memory: a 12 GB title in 12 GB, plus a renderer

A title sees 12,016 MB of direct memory here. The guest had ~9 GB for itself on its own console, with one copy of everything. You carry the same heap **plus** converted textures, render targets, pipelines, a driver, a compiler and 400 MB of lifted code. Running out is not an error code: it is a GPU fault, and sometimes the system's interface restarts.

## 10.1 Where it goes (reference title, in play)

| | GB |
|---|---|
| guest heap, regions, stacks | 5.2 to 6 |
| driver: textures up to 1.5, then targets, staging, rings, code, descriptors | 3 to 3.5 |
| host heap: programs, pipelines, tables, C++ | 1 to 1.7 |
| executable | 0.4 |
| free | 1 to 2; 0.6 for moments while an area loads |
| the same at 4K output | driver 3.4 to 4, free 0.7 to 1.5. Under the 384 MB line for moments in two runs of four |

## 10.2 The unit table

Guest memory is managed in units of 64 KB, physical memory in blocks of ≥ 64 MB cut into them.
```c
enum { FREE, RESERVED, COMMITTED, OUT };                     /* OUT: its contents are in the cold store */
uint8_t  state[UNITS];                                       /* 64 GB / 64 KB = 1 M entries */
int64_t  phys[UNITS];                                        /* where it lies: needed to move, alias, release */
uint8_t  pinned[UNITS];                                      /* uses by kernel calls and by the GPU in flight: a COUNT, not a flag */
```
- Commit = physical unit → mapped at a private address → zeroed → `MAP_FIXED` into the guest window. Never map first and zero after: another guest thread reads old bytes in between.
- Decommit = reserve over the mapping in one call. No moment without a mapping, or a stranger's `mmap` moves in.
- Keep up to 256 MB of given-back units for the next commits: 64 while under 1 GB free, 32 under 512 MB.
- **Pins as a flag** (set at a file read or a GPU import, never cleared) blocked 62 % of all 4 MB chunks at start, 87 % after a session: nothing could be reclaimed any more, and free memory sank by 100 MB an area. As a count, released with the submission's fence, that stops.
- GPU imports pin whole pieces: 2 MB pieces 1.2 GB pinned, 16 MB pieces 2 to 3.1.

## 10.3 Thresholds

| Free direct memory | What happens |
|---|---|
| > 1,792 MB | textures age 30 s, best formats |
| < 1,792 MB | cold store starts with what was untouched for 7 min |
| < 1,280 MB | BC1 instead of BC7 where it does not hurt |
| < 1,024 MB | cold store ages 180 → 90 s; unused textures go after 5 s |
| < **768 MB**, the reserve | new textures at reduced size; cold age 60 s; no optional allocation |
| < 384 MB, *emergency* | drop everything not used in the last frames, up to 64 textures or 64 MB a pass |
| < 192 MB for 2 s after the parachute, or 64 MB at once | save caches, close the title properly |

- **Leave the emergency late:** 3 s above its line. Otherwise 450 to 660 textures are dropped and made again every 2 to 3 s.
- **Parachute:** 128 MB allocated at start, freed at the first sign of the last line. It buys the second in which everything else reacts.
- **Closing must work:** the first thing the guard does is a flag that stops the replay and makes `new` fail at once; else closing took 80 s of failing allocations.
- **One owner of the number.** A thread walks the memory map five times a second. Between walks everyone subtracts what they take from the shared value *at once*. A decision on a number 250 ms old closed the title on area changes: the first frames of an area take 400 MB.

`examples/memory_guard/` has the state machine with a test that plays the bad cases.

## 10.4 Zero reclaim

An eighth of a guest heap can be zeros (915 MB of 7.2 GB; 490 of them pinned).
```
every 200 ms, a few hundred units:
  look 1: unit all zero? note the time
  look 2, ≥ 20 s later, still zero, not pinned:
     lock its slot; mprotect(unit, READ)               a writer now faults and waits for the lock
     read it once more
     zero → reserve over it, give the physical unit back; state = RESERVED   (next touch commits a zeroed one)
     else → rights back
  a unit that came back soon after: next look after 40, 80, 160 s
```
270 to 400 MB in play, ~0.1 ms of CPU a look, no harm when wrong: a fault of 35 µs.

## 10.5 Cold store

Areas left behind stay in the guest heap for a long time. Units nobody touched go to a file.

- **Watching:** take the CPU's rights from a unit (GPU rights stay), remember when. A fault gives them back and marks it warm: 35 µs, so watch only while free memory comes near the threshold. A sequential reader opens 2, 4, 8, 16 units at a time; upload code opens its range first (28 → 3.4 ms for 40 MB).
- **Choosing:** physical memory is only useful in 4 MB pieces. Prefer *chunks of physical memory* whose units are nearly all cold; move the one or two warm ones elsewhere (copy, remap) first.
- **Writing:** sequentially, by one thread, in pieces, with a look at "does somebody wait for the disk?" in between.
- **Reading back:** on a fault, in runs up to 2 MB: one unit alone costs 0.48 ms. Stop writing for 3 s after a read-back.
- Never while the unit is pinned. All-zero units are not written, only freed.
- Up to 4 GB of file. It gives 1 to 2 GB at area changes.

## 10.6 Textures

- Budget 1.5 GB. Longest side 1,536 texels for arrays and 2,048 for single textures, **in code**, not as a setting: 2,048 for all of them crashed consoles. Dedicated allocations only from 1 MB (256 Ki texels) up *and only while memory is short*: one for each large image sent a console into safe mode.
- Suballocate: images in 32 MB blocks, buddy or TLSF; targets in their own; images whose size changes every frame (49 a second!) in 8 MB blocks apart: mixed in, they had left 31 blocks of 16 MB for 198 MB of images. Frames over 40 ms went from 7.8 to 4.8 per 5 s.
- Age counts in *frames drawn*, not in seconds: a menu otherwise evicts the world.
- Camera turn: past 24 MB of new textures in a frame, make the rest at 256 texels first, full size when it settles, largest on screen first.
- Made small under pressure → later at full size again, a few a second, only above the reserve + 256 MB.
- What a new texture may take goes by the room left and by what the area already has in view, not by how fast the room goes. Played back from logged area changes: the lowest free memory 566 MB on average, against 392 with fixed lines, and less than a third of the blur.
- Let the old area's textures go while the screen is dark.
- Staging: a ring of 64 to 96 MB, one use a frame in flight; never an allocation for a texture.

## 10.7 The host's own heap

- Mesa and C++ make millions of small blocks. See chapter 8.4 for lines and segments.
- A pipeline compiled in play leaves 0.6 to 2 MB, one read from the cache ~160 KB. 38,000 pipelines loaded at once: 454 MB. Load packs by program, release units of programs the title freed, above a threshold.
- SPIR-V in memory only while translating: read it from disk by offset. ~300 MB.
- Reflection data, names, debug strings: strip after pipeline creation.
- 100 to 130 MB of growth an area became 24 MB over 12 areas.
- Growth that goes on in *one* area is another thing: ask the heap by caller. In the reference port the table of mutexes and events took 4 MB a minute (chapter 5.2).

## 10.8 Fragmentation, seen

300 MB free in 290 pieces, the largest 14 MB, and a 32 MB block fails. Physical fragmentation cannot be undone by unmapping, only by moving: every consumer allocates from its own large blocks and returns whole blocks. Log *free*, *largest*, *pieces* together.

## 10.9 Failure pictures

| Seen | Was |
|---|---|
| system interface restarts, title gone | driver allocation failed at 5 MB free, a buffer without memory was used by the GPU |
| GPU protection fault, client `CPF`, "Unmapped page access" | freed a submission's buffer while the front end still prefetched it: delay 20 ms |
| fps fine, then every few seconds a hitch | emergency on and off |
| slow sinking over an hour | pins never released, or a pool made for each area |
| title dies at the third area change | free memory looked up, not counted |

One line a minute: free, largest, guest committed, pinned, out, driver by kind, heap mapped and used, textures, pipelines, guard's state. Compare minute 10 with minute 60. **Memory that sinks slowly is a bug.**

---

<!-- file: docs/11-picture.md -->
# 11. The picture: upscalers, textures, HDR, more frames

First exact, then beautiful: an upscaler hides faults you will meet again.

## 11.1 Replacing the guest's upscaler

The title renders at a lower size and enlarges with a network on matrix hardware (`HMMA` in a compute program, half floats, 16×16 blocks). This GPU has neither matrix units nor an INT8 dot product. Expanding the network's instructions with subgroup shuffles is exact and far too slow. Recognise the pass by its programs and put your own in its place.

| | Cost | Notes |
|---|---|---|
| FSR 3.1 | 1.1 to 1.2 ms at 1080p | the workhorse |
| FSR 4, small INT8 network | FSR 3.1 + ~5 ms at 1440p, up to 112 MB | replace each `OpSDot` with four multiplications and adds: bit-exact on hardware without the instruction. Unroll its loops over kernel taps in SPIR-V, or every index is a counter |
| QSSR, the network of the PS5 Pro | 1.8 ms at 1440p from 90 %, 2.85 ms at 4K from 75 % (FSR 3.1 at 1440p: 1.44 ms) | experimental, only from the player's own library: 11.6 |
| spatial only | a full-screen pass or two | when no motion data can be had |

**Inputs, and where to get them**

| Input | Source | Check |
|---|---|---|
| colour before the interface | target the title binds as input of its own upscaler | HDR and linear? exposure applied? |
| depth | the scene's depth target | reversed Z, infinite far plane: read the projection |
| camera motion | `motion = project(prev · inverse(cur), depth)`; both matrices from the scene's uniform buffers | with the camera still, motion must be exactly 0 |
| motion of characters | draw skinned draws once more: position with this frame's bones, position with last frame's, difference to a target | pair draws by program, vertex buffer, count, order; last frame's bone buffer must be *kept*, titles overwrite it |
| jitter | patch the projection's `m[2][0], m[2][1]` for **all** scene passes, `2·j / size` | a pass that you missed drops out in some of its steps: then no jitter and a little sharpening is better |
| reactive mask | draws with blending, into an R8 target: `alpha · strength`, maximum of what was | full-screen fog left out; thin bright streaks boosted; broad mist not |

A quality ladder in steps of 5 % of the output's size, live. The interface is always drawn at the output's size: split the title's frame at its last scene pass.

**A render size that changes in play**

- Make the upscaler's images once, for the largest size, and tell it the smaller one: FSR 3.1 takes any `render_size` up to `max_render_size`. Made anew at each step, its 22 images cost some 250 MB at 4K while the old ones are still in use, and the history goes with them. Make them anew only when the picture is less than three quarters of them across.
- Menu frames say nothing about the scene. Counted in, they let the scale climb while the menu is open, and play goes on too slow.
- Leave the title's own edge smoothing out only while the upscaler moves the camera by parts of a pixel. Without that jitter FSR 3.1 smooths no edges.
- FSR 4 costs by the *output's* pixels: 12.9 against 7.9 ms a frame at 1440p in the same place, so an estimated 11 ms more than FSR 3.1 at 4K. At 4K and 60 let FSR 3.1 draw. Measured so: 59.9 fps median and 59.0 on average over 8 minutes, 13.9 ms of the GPU a frame (median), the scale between 60 and 70 %.

## 11.2 Textures

- Mip bias = `log2(render / output)`, half a level less for alpha-tested foliage, or it crawls.
- **ASTC → BC on the GPU** (chapter 6.4). Exact decode first (void extents, dual planes, both sRGB rules: decode to UNORM8 with the sRGB rounding, store through a UNORM view), then encode:
  - BC1: principal axis by power iteration, end points refined by least squares, two rounds. 60 % less error than bounding boxes at the same size.
  - BC7: modes 6 (colour + alpha), 1 (two subsets), 5 (separate alpha). 6 to 7 dB better than BC1 where channels are independent (normals, masks).
  - Choose at creation by free memory, then **stick** with it for that texture: changing formats in play is a hitch and a pop.
- Alpha used? Read the end point modes of the blocks (LDR RGB vs RGBA), sample first, whole texture in parallel if in doubt, cache the answer by content hash.
- Anisotropic filtering only on images with mips. Forced on single-level images it draws dashed lines along edges.

## 11.3 HDR10

Output shader: linear scene → exposure → tone curve to `peak` nits → BT.709 to BT.2020 matrix → PQ:
```glsl
vec3 pq(vec3 nits) { vec3 y = pow(nits / 10000.0, vec3(0.1593017578)); return pow((0.8359375 + 18.8515625 * y) / (1.0 + 18.6875 * y), vec3(78.84375)); }
```
Take the scene *before* the title's SDR curve: find the tone-mapping program (its constants 2.51, 0.03, 2.43, 0.59, 0.14 give a common one away). If you cannot: inverse curve for the top quarter only. Interface at paper white (200 nits by default, 80 to 400). Say in the menu whether it is active, and why not. Console side: chapter 8.8.

## 11.4 Frames between frames

A bridge, not the goal: 30 shown as 60, or 60 as 120. It does not make the title respond faster, it adds half a frame.

- Needs an **even** base rate. A shaky 40 looks worse with it.
- Interface out (picture before and after the interface pass), interpolate, interface in.
- Optical flow helper passes: one invocation a pixel with shared memory, not one a tile with loops. 5.5 → 2.1 ms a made frame at 1440p.
- Detect cuts, fades and full-screen flashes (luminance histogram distance): show the real frame twice.
- In a turn of more than ~20 % of the width a frame, use motion vectors and depth only, no flow.
- Present made and real frames at half-refresh distances from a thread of its own.

## 11.5 Movies and text

- Hardware decoders are not reachable for homebrew: software decode, 8 pictures ahead. Convert NV12 on the GPU.
- If pictures are dropped the cutscene's clock must follow the picture *shown*: some stories wait for the last frame's number.
- Fonts for other scripts are large: load what the chosen language needs.
- Button prompts: draw your own symbols into the title's font or layout textures at the size they have.

## 11.6 Sony's QSSR on a base console (experimental)

`libScePsmlMfsr2b.prx`, the upscaler of the PS5 Pro, comes with some PS5 games, and its GPU programs run on the base console's GPU as they are. It is Sony's: never ship it, link against it or pass it on. Read the player's own decrypted file at start, and keep another upscaler ready for everybody else. All of this was seen on one console (system software 13.00) with one build of the file (version 1.1, 927,818 bytes) in one evening.

| | 1440p from 2328×1310 | 4K from 2880×1620 |
|---|---|---|
| its GPU time | 1.8 ms, 2.3 at the longest | 2.85 ms, 3.35 at the longest |
| its memory | 67 MB | 97 MB |
| the reference title with it | 10.0 ms of the GPU, 59.9 fps median | 13.8 ms, 59.9 fps median |

Its time goes by the size it works at **inside**, about 0.6 ms and 21 MB for each million pixels, and hardly by the output's. That size is fixed when its context is made; it and the output are multiples of 8. The picture may be any size up to it, down to a fifth of the output. So with a render scale that moves, make it for the scale's upper limit, and set that limit lower at 4K.

**It expects a game that draws with Sony's graphics library. Beside a Vulkan driver:**

| What is in the way | What to do |
|---|---|
| the loader refuses a library marked for a newer SDK than the title | at each start write a copy with the title's two SDK words (segment type 0x61000002, +0x10 and +0x14), and load that |
| it wants to start the graphics library as version 13, the driver has started it as 8 | answer that call yourself: done. No word of a frame's commands depends on the version |
| its imports are bound before you can answer them | in the copy, its jump through the import table becomes `mov rax, address; jmp rax`: 12 of the 16 bytes a jump has |
| it maps its memory itself | give it a buffer of the driver's, visible to the host and with a device address. Here the GPU's address is the CPU's: one pointer serves both |
| it writes its commands into a command buffer of Sony's form, ~3,700 words a frame | let it write into that buffer, then put them into the frame: radv-gfx1013 section 8 |
| its signals must be set back at the start of each frame, by a fill from the graphics library | let that run if the GPU may read its program; else a `DMA_DATA` from words among the commands. Left out, its waits are over before the work is done |
| the GPU may not read the library's programs where the loader put them | ask `sceKernelQueryMemoryProtection`, add the right, or copy the segment |

- **Inputs** are those of FSR, with the same signs: linear colour, depth with a flag for reversed Z, motion in drawn pixels towards the frame before, jitter. There is no reactive mask. Pictures go in as the GPU's own 8-word descriptors: the driver's `GetDescriptorEXT` writes them.
- **Stand-in:** until the library is loaded, without room for its memory (its size + 512 MB free), and after three failed frames, the other upscaler draws. Load it on a thread of its own.
- **Not known yet:** its picture beside FSR 4's on a 4K screen, other builds of the file, other system software, made frames and HDR behind it.

Working code: `host/ps5/qssr.c` and `gpu/vk/vk_qssr.cpp` of [longshot-oberon](https://github.com/rimidalv333/longshot-oberon) (GPL-3.0). That the library runs on a base console, and what its functions take, was found by qssr-bridge and VI.QSSR (credits).

---

<!-- file: docs/12-build.md -->
# 12. The build

From an executable image to a title folder. 1.4 GB of C, 45 to 75 minutes the first time, 2 minutes after a change in the renderer. Same input, same bytes, on Linux and Windows.

## 12.1 Steps

| Step | Output | Time on 8-16 threads |
|---|---|---|
| unpack modules, relocate, merge | `image.bin`, symbol and FDE tables | 1 min |
| lift | ~70 C files, chunk table, function table | 8 min |
| pieces for giants, hot files | +16 to 32 files | in the above |
| compile lifted code | objects, cached | 40-70 min |
| compile host, renderer, driver glue | bitcode + objects | 3-5 min |
| link, convert | `eboot.bin`, map, unstripped ELF | 1-3 min |

## 12.2 Flags

```
all        -target x86_64-sie-ps5 -march=znver2 -ffp-contract=off -fno-omit-frame-pointer -g0
           -ffunction-sections -fdata-sections -ffile-prefix-map=$ROOT=. -ffile-reproducible -fno-plt
           -fno-emulated-tls -ftls-model=local-exec
lifted     -O1 (hot files -O2) -fwrapv -fno-strict-aliasing -mcx16 -w
           -mllvm -rotation-max-header-size=0                       LoopRotate copied huge headers: 306 → 197 s for one file
           -mllvm -capture-tracking-max-uses-to-explore=5000        the context does not escape: chapter 4.1
host       -std=gnu11 -O2 -mcx16
renderer   -std=c++20 -O2 -flto=thin -fprofile-instr-use=renderer.profdata -Wno-profile-instr-out-of-date
hot lifted -fprofile-instr-use=game.profdata
counting   -fprofile-instr-generate -mllvm -disable-vp=true         counters only: a small runtime of your own can write them to a file
link       --gc-sections --exclude-libs=ALL --eh-frame-hdr -z max-page-size=0x4000 -Map=… --wrap=… -T tls.ld
           -mllvm -emulated-tls=0                                   only for ThinLTO code generation
```
`-march=znver2` allows AVX2, FMA, BMI2, F16C, `movbe`. BMI2's `pext/pdep` are microcoded on Zen 2 (18 to ~300 cycles): never in hot code.

## 12.3 1.4 GB of C

- Memory decides the number of jobs: a 20 MB file needs up to 2 GB in clang. `jobs = min(cores, free_GB / 2)`.
- `ulimit -s unlimited`, on Windows a compiler with a large main-thread stack: SelectionDAG and register allocation recurse on functions of 100,000 lines.
- Files over 20 MB, functions over 1 MB: cut (chapter 4.9). Compile time grows faster than size.
- **Object cache:** key = hash(compiler id, flags with paths made relative, source bytes, bytes of every header it read). Headers from the last `-MMD` list, checked again. Never time stamps, never absolute paths. Leave include *folders* out of the key only if every header's identity is in it: an object compiled against another copy of a header with the same name once gave two layouts for one struct.
- Order of work: longest first, by last time's seconds, or one 20-minute file runs alone at the end. `tools/build/compare_jobs.py` tells before a build how many files a change touches.
- **A step that crashes** is started again, twice at most, and the build says so at its end. A generated file that does not compile is made again, not kept: kept, it stops every later run at the same place. In a batch file look at the builder's own exit code, or its crash ends in "Done".

## 12.4 Source lists

A folder tree that is unpacked over an old one keeps files that no longer exist. A build by wildcard compiles them and fails at the link with missing or doubled symbols, or worse, links. Keep `sources.txt` in each folder, compile exactly that, name what lies there and is not listed (`tools/build/source_list.py`). Test three ways: empty folder, over the last state, over a much older one.

## 12.5 Profiles

**Renderer:** instrumented build on the console, counters written at a button (not only at exit), `llvm-profdata merge`, use: 11.4 → 10.7 µs a draw; ThinLTO on top 10.1.
**Lifted hot files:** instrument only those: counters for everything were 103 MB of `.bss` and the title did not start.

Another clang version recorded it: `llvm-profdata merge --text` with the newer tool, then `llvm-profdata merge` of that text with the build's own.

What costs a profile its effect:
- Records are matched by function name + a hash of the control flow. Change the flow and the function counts as never executed: `-O2` turns into `-Os`-like code for it. Ten changed hot functions cost more than the change brought. Re-record, or carry the counts over by structure (`tools/pgo/carry.py`, skill `carry-profile`).
- Static functions carry their file name: keep relative names identical.
- Nobody notices. One test build had lost the records of its texture check, its dynamic state and its hazard check, all on the path of every draw. List what has no record after each change, by the old counts, before a build goes to the console.
- `p ? *p : make()` on class objects gets no branch count in clang 18: choose between pointers, dereference after.
- Compare the *disassembly* of the hot path before and after: `llvm-objdump --disassemble-symbols=`, count instructions, calls, spills.

**Hot list for `-O2` of lifted code:** from samples of all threads on the console (`examples/sampler/`, `tools/analysis/samples.py`, `tools/lift/hot_list.py`): 4,157 functions = 96 % of the lifted code's time. A list from another platform had covered 73 %.

## 12.6 Link and checks

1. Link once. List undefined dynamic symbols. Weak ones that no module exports: link again with `--defsym=name=0`. Strong ones: stop, they would be null calls at run time.
2. `.bss` = Σ (memsz − filesz) of writable segments: stop above 176 MB.
3. `PT_TLS` size (every thread carries it: 34 KB here) and alignment ≤ 32.
4. Section sizes against the last build: a program 30 MB larger has false entries (chapter 4.2) or lost `--gc-sections`.
5. Build id, version, driver revision, translator stamp into a string that the title logs first.

`tools/build/elf_report.py` does 1 to 4 for any ELF. A trial link with yesterday's lifted objects takes a minute and finds missing names before a long build.

`--wrap` list and why: reference/radv-gfx1013.md section 7. To check that a wrap catches calls inside the archive: `llvm-objdump -dr` of the member, look for a relocation to the name. If there is none, the call was resolved inside the object.

## 12.7 The same bytes twice

Sort by code point (`LC_ALL=C`), write `\n`, no dates, no absolute paths, no hash-order iteration in generators, archive members in list order. Then a difference between two machines is a real difference. `tools/build/compare_jobs.py` compares the job lists of two builds.

## 12.8 Stamps

| Stamp | Over | If it changes |
|---|---|---|
| translator | sources that can change a translated shader | all users of the build translate again (75+ min): the build says so and stops until confirmed |
| lean pass | its version number | only pipelines whose code changes |
| lift | lifter sources, patch list, hot list | lifted files that differ are compiled |
| driver | archive's hash | all pipelines are compiled again |

---

<!-- file: docs/13-testing.md -->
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

---

<!-- file: docs/14-symptoms.md -->
# 14. Symptom, cause, fix

Real cases from the reference port. Search here first. "Ruled out" saves you the runs that were spent on wrong ideas. 14.8 lists wrong assumptions about formats and calls by the picture they give.

## 14.1 It does not start, or takes the console with it

| Symptom | Cause | Fix |
|---|---|---|
| "Not enough flexible memory to load executable"; on one firmware the console's system process crashed | `.bss` larger than the console's flexible memory (about 188 MB) | big tables on the heap; the link fails above 176 MB |
| The loader refuses the file: "alignment of segment ... must be less than 32" | thread-local segment aligned to 64 | linker script, at most 32 |
| Black screen on the first 3D frame, GPU reset | native mesh or task shaders on a GPU without them | run them as compute (chapter 6.6) |
| Freeze on passes with many lit draws, then the title is killed. GE, PA, SC, DB, CB busy, texture units idle | the driver's NGG geometry path on this GPU generation | `RADV_DEBUG=nongg`. *Ruled out, a run each:* resolution, single models, compaction, eviction, light lists, memory, queries, vertex data, single programs, shader loops, primitive binning |
| Console restarts when many textures load | textures of 2,048 texels allowed | cap in code (1,536) |
| Console ends in safe mode | a dedicated memory allocation for every image of 2 MB and up | dedicated only while memory is short |
| Title closes at the first area change | 7 to 8 GB of title memory + driver + textures over 12 GB | chapter 10, all of it |
| "duplicate symbol" or strange missing ones at the link | files of an older state still lie in the tree and are compiled | explicit source lists (chapter 12.4) |
| Every free lock looks held, the first allocation aborts | owner handle in the thread region (+0x110) not filled | reference/sdk-surface.md section 4 |
| `thread_local` data shared by all threads, or not initialised | TLS segment behind `.data`, or emulated TLS mixed with native | chapter 8.1; the check at start |
| A library of the console is refused at load | marked for a newer SDK than the title | a copy with the title's mark (chapter 11.6) |
| Title waits for ever before its first frame | an audio, vsync or focus event never comes | log every wait over 2 s with the object's creator |

## 14.2 Objects and light

| Symptom | Cause | Fix |
|---|---|---|
| Black props, black boxes, missing grass, everywhere | pointer loads in shaders read 0: the page table's windows did not cover the heap's address on this platform | put the window where the heap is; warn about pools outside |
| Walls and floors white, black or see-through in some places, after making shaders leaner | the second window of the same table was 4 GB short, what lay beyond read as zeros | add the window; test with addresses in *every* 4 GB step your pools use |
| Faces and hands black in shade | an empty shadow map slot read as "in shadow" | bind a 1×1 image that reads "lit" |
| Single flashing white frames, worst in busy places | an experiment that read the title's render conditions a second time, later than the title did | read once, at the title's moment |
| The whole picture steps in brightness | an exposure result came back empty and was used, or replaced by zero | repeat the last complete values |
| Clouds vanish for single frames | a recreated half-size depth image cleared to 0.0 instead of the far value; hierarchical depth rejects everything until the next clear | start at 1.0. *Took 23 runs*, because every other rule tried changed something else |
| One wall lights up when you come close | a light list held far more lights than on the original | find who fills it; a cap only as a last resort, it made water flash |
| Icicles dark every other frame | a cached constant bank was marked as checked although only its first part was compared, so another draw's lights were read | remember **how much** was compared. *Ruled out:* light tables, culling, late readbacks, queries, barriers |
| Reflections on water flash on turns | two reflection cubes updated in turns got out of step | redraw faces in rounds, keep both complete |
| White clumps in dense grass | the mesh stand-in's record buffer was full in the colour pass: blades in depth, not in colour | 96 MB instead of 64. *Ruled out:* depth bias, LOD, culling, barriers |
| Dashed bright lines along edges | forced anisotropic filtering on images with a single level | never force it there |
| Distant shadows flash with overlapped frames | GPU culling results of frame N-1 and N-2 mixed by timing | always the older complete one |
| Icons and text turn into garbage with overlapped frames | the CPU writes the interface's data for the next frame while the GPU still draws this one | draws without depth read copies made when recorded |
| A character flashes when a new one appears | a skinned draw left out while its shader compiles | wait for those instead |

## 14.3 Flicker with upscaling or made frames

| Symptom | Cause | Fix |
|---|---|---|
| Water or a glow layer gone every 3rd or 4th frame | the upscaler's jitter: effect layers drawn without the scene's jitter miss their depth test in some steps | all layers jittered, or none |
| Rain fades when the camera stands still | thin streaks give a reactive value of 0.02 to 0.04 | a boost for thin bright things, not for broad mist |
| Walls switch brightness every other frame when a text box opens | the made frame's fade model applied to a spotlight that does not move | only for fades that move |
| Shards and wobble on walls close to the camera | the title fades near objects out of colour, but not out of depth and motion | test the title's motion against both pictures before using it |
| The character doubled in fast turns | picture moves too far to be followed | build those frames from motion and depth alone |
| Judder although fps are right | made and real frames shown at uneven distances | present on a thread of its own, against a clock |
| Jagged edges with FSR 3.1, none with FSR 4 | the title's own edge smoothing left out for both, and only one of them jitters the camera | leave it out only with a jitter |
| The picture softer for a moment at each step of the render scale | the upscaler's images made anew, its history gone | chapter 11.1 |

## 14.4 It stutters or is slow

| Symptom | Cause | Fix |
|---|---|---|
| 30 to 100 ms frames on camera turns | hundreds of textures in one frame | budget per frame, first small then full; read in place; encode on the GPU |
| A stall after closing the pause menu | textures aged during the pause and were evicted | menu frames do not age textures |
| 8 frames over 40 ms every 5 s with larger textures | short-lived targets fragmented the large blocks | small targets in blocks of their own |
| 16 fps in one place, GPU at 42 to 47 ms, 290 to 510 passes | draws that read the target they write, a pass each | keep such runs in one pass |
| 3 to 10 ms a frame lost while the GPU is *not* late | the driver's submit blocks, and a lock was held over it | submit thread |
| 3 ms waiting on the present's copy | a submission of its own | into the frame's last one |
| 57 to 58 fps where 60 held before, stalls up to 8 ms, 226 times in 9 minutes | a service thread with high priority moved a game thread onto the recorder's core | chapter 9.8 |
| Bright flash the first time an effect is seen | its pipeline is not ready | pipeline list, chapter 7.5 |
| Hitches the first time anything new is drawn | a tiny file write per new note on the replay thread | writer thread |
| Late controls | the frame cap ran a thousandth faster than the screen, the swapchain was always full | cap at the screen's real rate |
| The title screen's movie stops at the same places | a slow picture of the movie decoder held the title's thread | decode ahead |
| Freezes of 1 to 2 s only while testing | the recorder of the test wrote byte by byte (`setvbuf(_IONBF)`) | one big write |
| The replay waits on a ring that is nearly empty | the recorder's core was taken by a thread of equal priority, up to 8 ms | chapter 8.3 |
| fps falls in step with a wait of up to 1 ms | the driver sleeps 1 ms between looks at the fence | make it 20 to 100 µs |
| 30 to 50 fps for as long as a loud note goes into the microphone | the title's filters, lifted tap by tap, fill a core | `examples/ring_filter/` |

## 14.5 Memory

| Symptom | Cause | Fix |
|---|---|---|
| Free memory sinks from 1.5 GB to 700 MB over an hour, then blurry ground | pages read from files or handed to the GPU stayed marked as in use for good | count uses and let go |
| 100 to 130 MB more per new area | pipelines and modules of every area kept | let go of areas left behind |
| Some 4 MB a minute gone for as long as one plays, and a hitch of 5 ms now and then | finalized mutexes and events kept until their table doubles | `examples/object_table/` |
| Free memory dips when the render scale steps, most at 4K | the upscaler's images are there twice for some frames | chapter 11.1 |
| Thousands of textures made small although "enough" is free | large imports pinned 2 to 3 GB of the title's heap | imports of 2 MB |
| Title closes at 60 MB free while an area loads | the free number was up to 250 ms old, and the guard gave up at the same look at which its reserve would have saved it | count takings at once; reserve first |
| Title closes after the first start's preparation | gigabytes of translator heap not returned | end the process after it, start again |

## 14.6 It breaks after minutes, at random

| Symptom | Cause | Fix |
|---|---|---|
| Single frames of a wrong picture or without the interface, the picture shakes, then a crash, only after 5 to 20 minutes | the driver's count of finished GPU work broken by two reads in the wrong order; from then on everything counts as finished | chapter 8.3, `examples/progress_counter/` |
| GPU page fault right after a frame | the front end still read a command buffer already freed | hold freed driver blocks for 20 ms |
| Crash in the title's job threads when an area starts | an empty entry in a job list was followed | skip empty entries |
| Hangs with a lost wake-up | condition variable signalled between check and sleep | sequence word, checked again after registering |
| Title waits for ever at one place | a dropped movie frame, and the cutscene counts frames | the clock follows the picture shown |
| An area's neighbour is loaded and dropped in a loop | the preload choice flickers between two | hold the choice for some frames |
| A texture keeps old contents, once in a while | the index of GPU writes: a leaf whose first range was cut kept its old start, and the search by start took the wrong leaf | move the start, too; test the index against a plain list (18 of 1.4 million looks were wrong) |
| Letters missing after memory was short | an upload that failed was marked as done | keep its ranges and try again 30 frames later |
| Something shows through after a clear in the middle of a pass | the record of where draws have been was kept across the clear | begin it again |

## 14.7 Sound and input

| Symptom | Cause | Fix |
|---|---|---|
| Voices missing | file paths with `//` | normalise |
| Voices or surrounds missing in stereo | 5.1 channels dropped instead of mixed | fold down |
| Crackling only in busy places | audio thread below the game's in priority, or a ring too short | priority, 3 to 4 blocks |
| Motion control dead | the pad's sensors never switched on | switch on after each connect |
| Trigger effects do nothing | the plain call refuses some modes | read the return code, use the raw form |
| Triggers shake all the time | the rumble's strength given to them as a steady vibration | short pulses, only while a trigger is held |
| Triggers stay heavy in menus | the guest's pause flag covers only some of its menus | ask for each kind of menu, your own too |
| A buzz in the pad at strong rumble | the limiter jumped where it set in (0.16 between two samples) | clamp |
| A menu amount always moves by one | all edits went into one slot read once a frame | a queue |

## 14.8 Wrong assumptions about formats and calls

| Picture | What was assumed | What is right |
|---|---|---|
| everything drawn by mesh programs is missing: doors, fences, grass | storage tables of task and mesh stages continue in steps of 0x100 | they are at c0+0x670 and +0x770 |
| the same few plants everywhere, trees without leaves | a mesh draw starts at workgroup 0 | it is `first, first + count)` |
| holes in models, see-through walls, only in mesh-drawn things | "most vertices, most primitives" come in that order | size both by the larger |
| long thin dark stripes on ground and characters | output topology 1 is lines | it is points; one index a primitive |
| skinned and instanced models collapse into spikes; or everything is culled | pointers *inside* small storage buffers can be ignored | follow them: whole pools reachable |
| sparkling colours in foliage | outputs a program does not write are 0 | set (0, 0, 0, 1) |
| black lines in some BC textures, sizes all right | 1.5 × height rounded up to GOBs | truncated |
| a texture shredded into block-sized noise, colours right | order inside the GOB, or a home-made ASTC decoder | dump the *decoded* texture before any draw; compare with a known decoder |
| black frame, no error, thousands of draws | front face must be flipped because the viewport is | a negative viewport height already does it |
| halos of blocks around things; one texture slot never has an image | descriptor registrations hold guest addresses | some are host copies: never translate a pointer twice |
| logos and text missing on a *first* start only | depth mode is known while shaders are prepared | assume −1..1 until the device says otherwise, record it as a question (chapter 7.1) |
| one storage buffer reads another's data | offsets are aligned as the driver wants them | mask address and base in the shader *and* in the binding by the same alignment |
| things drawn into the wrong half-size target | an address identifies a texture | address + serial: memory is reused inside a frame |
| a pass behaves as if state was reset | "defaults" are Vulkan's | cull none, depth write on, alpha test always: see [reference/gga-to-vulkan.md section 4 |
| text of the title's own network upscaler loses a colour | any matrix extension gives the guest's results | exact expansion, or another upscaler |

## 14.9 The general lessons

1. **"Everything is black" is almost always an address that reads zero.** Look for the table that turns guest addresses into host ones.
2. **"Every other frame" means two buffers, one of them stale.**
3. **"After some minutes" means a counter, a leak or a race.** Look for numbers that wrap, and for things that are only added.
4. **"Only in one place" means one program or one resource.** Skip programs by hash until it is gone.
5. **"Only on the first look" means not ready yet.**
6. **A fault that comes and goes with unrelated switches is timing.** Stop changing switches, look for the race.

---

<!-- file: docs/15-dead-ends.md -->
# 15. Dead ends

Each of these looked good on paper. Most were built, measured on the console, and dropped. Rows marked † were only thought through or read about, and dropped before building. Read this before you propose an optimisation. If you still want to try one, say what is different this time.

## 15.1 The big one: replaying one frame on several threads

| Attempt | Result |
|---|---|
| Split the stream into parts, each replayed by its own thread into its own command buffer | 29 to 33 ms a frame instead of 13. A draw took 2 to 6 times as long: every look-up behind locks, and single frames flashed |
| Locks removed one by one, thread caches | 10 to 14 µs a draw on each thread against 7 on one; passes cut in the middle, so the GPU took 2.5 to 4 ms more. In all: no gain |
| Cuts only at clean borders | 0.2 to 1 of 2.3 cuts found one: the draws sit in a few long passes |
| Threads that resolve ahead of the replay | saved 0.42 ms, cost 2.80 ms: the resolving is the work, not the recording |

**Why:** most of the work of a draw is looking things up in shared tables that must be right *at that point of the stream*. The caches are warm on one thread and cold on five. And both 4 MB L3 are already full.

**What works instead:** overlap whole stages (game | replay | recorder | driver), and make the one thread faster (chapter 9.5).

## 15.2 CPU side

| Idea | Why not |
|---|---|
| Reuse the draws of the frame before | proving that nothing changed costs 1.75 µs a draw. Not much less than drawing |
| Snapshot all memory a frame reads | 12.6 MB and 4,300 copies: 4 ms |
| Descriptor buffers instead of push descriptors | a mere 0.27 ms; not worth a second code path |
| Smaller parts (80 draws) for an earlier GPU start | 52 % more command buffers, no gain |
| A 64 KB ring for the recorder | 33 % more CPU: the threads chase each other |
| Renderer threads at high priority in the game's cluster | −5 to −8 fps |
| A narrow core mask for the game | 9 % slower |
| `yield` in spin loops | more than a core spent in the kernel |
| Batching several submits into one | made nothing faster, delayed the GPU |
| 2 MB pages for every heap | a heap's footprint can double. Worth it for the title's own heap only |
| Lower resolution to help the CPU | it does nothing for the CPU |
| Rewriting the renderer in another language † | the time is in cache misses, not in the language |
| Answering the title's frame wait when the frame is *presented* | adds a frame of delay, gains nothing over 9.4 |
| Hand-written assembly for lifted functions † | thousands of functions share the time. Better input for the compiler helps all of them |

## 15.3 GPU side

| Idea | Why not |
|---|---|
| Native mesh shaders | hang on this GPU |
| Barriers for the fragment stage only | artefacts, no measurable gain |
| Depth layouts optimised by hand | the driver keeps depth compressed already |
| Colour compression (DCC) for all targets | little gain, a new class of errors |
| Leaving out draws by last frame's occlusion † | the title already does; twice means popping |
| Starting Sony's graphics library as the newer version that a console library asks for † | the driver was made for the old one, and a driver built anew makes every prepared pipeline void. Not needed: answer the call (chapter 11.6) |
| Keeping expensive passes for two frames (ambient occlusion, reflections) † | visible, unless the title itself does it |

Taken off this list on 31 December 2026: async compute on the second queue family. It does run beside graphics (chapter 2, the queue families).

## 15.4 Memory

| Idea | Why not |
|---|---|
| Halve all textures in steps as memory sinks | everything flickers between sizes, *more* memory in motion, emergencies |
| Keep textures as long as possible | no fewer hitches, less room, until the free memory decides the time |
| 2,048 texels for every texture, arrays too | crashed the console. Single textures at 2,048 have run since, but the reference title has hardly any that large: no proof yet |
| Smaller textures by how *fast* free memory falls | every area change looks like an emergency. Played back from logs, the blur in view (levels × seconds an area) was 24,098, against 14,066 with fixed lines and 4,347 with the rule of chapter 10.6 |
| Compress cold memory in RAM † | the CPU has no time for it in play |
| A swap file used all the time † | reads come back in the middle of play. Use it only while memory is short, at area changes |

## 15.5 Pictures between pictures

| Idea | Why not |
|---|---|
| Rendering extra frames with an interpolated camera † | needs the replay twice; there is no time for once |
| Extrapolating instead of interpolating † | errors at every edge |
| Frame generation on an uneven base | looks worse than the base |
| Optical flow alone, without the title's motion | wrong on repeating patterns and thin things |
| Leaving out the passes that keep the interface and fast turns clean, to afford 120 | the faults they were written for come back. Make them cheaper: whole groups of tiles first, single tiles only where a group moved, and what every pixel looked up by itself made once into an image: a third to a half less on a software GPU |

## 15.6 Method

| Habit | What it cost |
|---|---|
| Several changes in one test build without switches | days of not knowing which one did it |
| Averages over different walks | "gains" that were not there |
| Trusting a PC profile for the hot list | a quarter of the hot code stayed at `-O1` |
| Fixing a symptom with a cap (lights, sizes) | a new symptom elsewhere |
| Declaring a cause before the log showed it | evenings with the wrong thing |
| Repeating a test to be sure | half an hour each, and the same answer |

---

<!-- file: docs/16-step-by-step.md -->
# 16. A new title, step by step

Each phase ends with a test that passes or does not. Durations: one experienced person with an AI assistant, on top of an existing lifter, host and renderer.

## Phase 0. Look (1-2 days)
Census of modules, imports and shaders; score; plan (chapter 3). Unpack to `image.bin`, symbol list, FDE table.
**Exit:** you can list what is new compared with the last title: instruction forms, SDK functions, graphics calls, shader opcodes.

## Phase 1. Lift (3-10 days)
1. Layout and relocations of all modules; imports bound by name.
2. Every instruction word decodes. New forms: skill `add-instruction`, test against an emulator.
3. Jump tables: none unresolved, or each explained. False entries: none inside an FDE.
4. All of it compiles at `-O1`. Giants cut.
5. Differential test of 1,000 random functions, lifter's reference mode against its fast mode.
**Exit:** links against a host of stubs; code size within 5 % of the prediction (guest code × 3 to 4).

## Phase 2. Host to the first frame call (1-3 weeks)
Run on a PC, headless, under a debugger. Stop → read the miss or stub line → implement → again. Usual order: TLS and thread region → `malloc` → mutexes → threads → memory → files → time → account → display → graphics device.
Then the console: start-up order of chapter 8.2, log, clean exit.
**Exit:** the main loop runs and submits frames with an empty replay for 5 minutes on both, no thread waits for ever.

## Phase 3. First picture (2-4 weeks)
1. Record everything, print an op histogram of a frame. Unknown calls stop with their name.
2. Clears and copies → the right colour on the screen. 2D → logos. Then the first 3D scene.
3. Textures the slowest right way (CPU decode, no cache) as the reference for every faster one.
4. Frame dump, draw filter by program, "stop after draw N": now, not later.
**Exit:** title screen and first area right on a PC with validation silent.

## Phase 4. On the console (1-2 weeks)
`RADV_DEBUG=nongg`, mesh as compute, ASTC transcoder, page table windows at the console's addresses, imports of 2 MB, `.bss` under 176 MB. Watchdog, crash record and memory guard **before** long play.
**Exit:** 30 minutes in the first area.

## Phase 5. The whole title (4-8 weeks)
Play through, or saves at many places. Every wrong picture gets a number, a place, a reason. Area changes, menus, cutscenes, saves, sleep and wake. Pipeline notes collected.
**Exit:** it can be finished; an hour without a memory emergency.

## Phase 6. An even 30 (2-4 weeks)
Pacing by the screen's 59.94 Hz. Hitches one by one (chapter 9.9). Upscaler. Counters and slow-frame lines of chapter 13.
**Exit:** 95 % of frames on time.

## Phase 7. Native 60 (4-10 weeks)
Chapter 9 in its order: overlap → waits → lifted hot code → cost of a draw → GPU by pass.
**Exit:** 10 minutes of play with 90 % of two-second windows at 59.5 or more, no frame over 40 ms outside loading.

## Phase 8. Keep it
Ten places that once broke, as a walk after every larger change. Differential and form tests in every build. Updates of the base project by hand, one change at a time, each with its commit noted.

## When everything is wrong at once
1. crashes and hangs 2. memory 3. missing or black 4. wrong light 5. pacing 6. speed 7. beauty

## Stop and think when
- you add the third special case for the same symptom,
- the fix needs a number nobody can explain,
- the same build behaves differently twice (chapter 14.6),
- you are about to change a stamped file (chapter 7.4).

---

<!-- file: docs/17-checklists.md -->
# 17. Checklists

## 17.1 Before a change
- [ ] Which build does the evidence come from (first line of the log)?
- [ ] Chapter 14 searched for the symptom, chapter 15 for the idea.
- [ ] One sentence: what will I see if I am right, and what if not?
- [ ] The file is not stamped (chapter 7.4), or there is a way around it.
- [ ] Nobody builds from this tree right now.

## 17.2 With a change
- [ ] Backup of each touched file outside the source tree.
- [ ] A switch that brings the old behaviour back without a rebuild, read once at start.
- [ ] A line in the log that says it is on, and one number that shows it works.
- [ ] A back-off if it takes memory.
- [ ] Compile check with the build's flags, trial link, tests.
- [ ] A note: what, why, measured, ruled out.

## 17.3 A new instruction form
- [ ] Decoded by mask and value, no overlap with an existing form (assert at start).
- [ ] Undefined fields and register 31 looked at: SP or zero?
- [ ] Upper half of the destination: scalar and 64-bit vector writes clear it.
- [ ] Flags, FPSR, NaN, −0, denormals, shift ≥ width, division by 0.
- [ ] Line in `examples/a64_forms/a64_forms_test.py` or your own table; ≥ 1,000 states.
- [ ] Both levels: exact and native floats; both register modes: context and locals.

## 17.4 A new SDK function
- [ ] All siblings that touch the same type (`Try…`, `Timed…`, internal variants).
- [ ] Used from inlined code? Look for loads from the struct in the lifted text.
- [ ] What does a failure look like? Which result codes does the title compare with?
- [ ] Can it block? Then it gives up the virtual core, if you have those, and never holds a host lock.
- [ ] Memory it hands to the kernel or the GPU is committed and pinned.

## 17.5 A new graphics call or path
- [ ] Immediate or deferred: when does the title fill what the pointer shows?
- [ ] Copied into the record: everything the title may change before the replay.
- [ ] Does it end a pass? How often a frame?
- [ ] Barriers: which caches hold something? (reference/radv-gfx1013.md)
- [ ] Lifetime: two frames, plus 20 ms for driver memory.
- [ ] Software driver with validation: silent.
- [ ] Extension asked for; the path without it still works.

## 17.6 A shader pass
- [ ] Refuses forms it does not know, leaves the module as it was.
- [ ] No vertex arithmetic changed.
- [ ] `spirv-val` over all outputs; 10,000 random inputs, bits equal.
- [ ] Its version number went up, the translator's stamp did not.

## 17.7 A new thread
- [ ] Priority and mask set in its first lines, written into the table of chapter 8.3.
- [ ] Not on the core of the replay or the title's main thread.
- [ ] Sleeps on a word somebody changes, not on a 1 ms timer.
- [ ] Alternate signal stack. Ends before the title does.

## 17.8 A run on the console
- [ ] Numbered list: build, settings, what to do, how long, which files.
- [ ] All questions this run can answer are on, none that disturb.
- [ ] Table prepared: result A means …, result B means …

## 17.9 Before a long build
- [ ] `elf_census` of new modules, chunk table kept, object cache there.
- [ ] Free RAM ÷ 2 GB = jobs. 60 GB free on the disk.
- [ ] Trial link with old lifted objects passed.
- [ ] Translator stamp unchanged.

---

<!-- file: docs/18-glossary.md -->
# 18. Words used here

| Word | Meaning |
|---|---|
| **CCX** | core complex: four Zen 2 cores with 4 MB of L3 |
| **Census** | a walk over the title's own data to list all its programs |
| **Cold store** | a file that takes pages nobody touches while memory is short |
| **Control section** | 0xd8 bytes that describe a shader stage |
| **Ctx** | the struct with a guest thread's registers |
| **Deferred bind** | a bind that stores the address of an array which the title fills later |
| **Drake** | the main chip of NS2 (T239) |
| **Driver bank (c0 … c2)** | constant buffers the guest driver fills for shaders: addresses, handles (reference/guest-shaders.md) |
| **Entry hook** | host code at the start of a lifted function that may answer in its place |
| **FDE** | unwind entry: start and size of a function, from the module's `.eh_frame` |
| **GGA** | guest graphics API: the thin native API of the guest. Calls are named without their prefix |
| **GOB, block** | 512 bytes of texture storage, 64 bytes × 8 rows; a block is 1 to 32 of them high (chapter 6.4) |
| **Guest** | the console and the program the title was made for (NS2) |
| **Hitch** | one frame that takes much longer than its neighbours |
| **Host** | the machine and the program it runs in now (base PS5) |
| **Hot list** | the functions compiled with full optimisation |
| **Import** | guest memory made usable for the GPU without a copy |
| **Kick, suspend point** | the call after which the console really starts submitted GPU work (reference/radv-gfx1013.md) |
| **Lean pass** | rewriting of finished SPIR-V behind the program cache |
| **Lift** | to translate machine code into C ahead of time |
| **Miss** | an indirect call to a guest address with no lifted function |
| **NS1, NS2** | the older and the newer console of the guest's family |
| **Oberon** | the main chip of the base PS5. Used here for "base PS5, not the later models" |
| **Overlap, console's order** | the game goes on when its frame is recorded, as it does on its own console (chapter 9.4) |
| **Overlay** | a stream copy of a uniform range that later draws bind in place of the title's buffer |
| **Page table (shader)** | a buffer that turns guest addresses into device addresses |
| **Part** | one command buffer's worth of a frame: cut at pass ends, ~9 a frame |
| **Pin** | a count of kernel or GPU uses that keep a unit from being moved |
| **Reactive mask** | per pixel: how little the upscaler should trust the past |
| **Record / replay** | to write the title's graphics calls into a stream / to turn that stream into Vulkan |
| **Recorder** | the thread that makes the driver calls the replay thread has prepared |
| **Reference title / reference port** | the finished port all measured numbers come from |
| **Reserve, emergency, parachute** | the steps of the memory guard (chapter 10) |
| **Slot** | the set of resources for one frame in flight |
| **Stamp** | a hash over the sources that decide what a stored thing looks like |
| **Stand-in (mesh)** | a mesh program run as compute, then drawn |
| **Switch, lever** | a setting that turns one change on and off / the automatic test that does it while the player stands still |
| **Thread region** | 0x200 bytes a guest thread, found by TPIDRRO_EL0, partly read by inlined SDK code |
| **Title** | the game, as a program |
| **Unit** | 64 KB of guest memory, the grain of commit, give-back and cold store |
| **Warp, wave** | 32 threads of a guest GPU program / 32 or 64 lanes of a host one |
| **Window** | a range of guest addresses such a table covers |
| **Write mark** | a bit that says a page was written by the CPU since the last look |
| **Zero reclaim** | giving back pages that hold only zeros |

---

<!-- file: docs/19-working-with-ai.md -->
# 19. Running such a project with an AI assistant

On the reference port, assistants did most of the reading, writing and measuring, from "hangs on the first 3D frame" to a native 60. What made that work:

## 19.1 Who does what

| Human | Assistant |
|---|---|
| has the dump, the console, the decisions | reads, measures, writes, tests, explains |
| plays, watches, says what they *saw* | reads logs, says what they *mean* |
| builds and installs | prepares changes so that a build has the best chance |

## 19.2 Give it the right text, not all text

| Kind | Size | Way in |
|---|---|---|
| lifted C | 1.4 GB | never open a file. Function by address: index `address → file, offset`, print that function and the guest's disassembly beside it |
| renderer, host | 100,000+ lines | `grep` for the setting, the log text or the Vulkan call; read ±80 lines; then callers |
| logs | 5-50 MB | `tools/analysis/run_summary.py`, then the window of time that matters |
| samples | 100,000 | `samples.py`: top 40 self, top 40 with callers, one function by address |
| frame dumps | thousands of draws | a table (draw, program, targets, counts, hash of the target after it), pictures only for the suspects |
| driver | 300,000 lines | the function names in reference/radv-gfx1013.md are entry points for `grep` |

## 19.3 Memory between sessions

Keep outside the source tree: `HANDOVER.md` (the state for somebody who knows nothing, rewritten each time), `SESSION-<date>-<topic>.md` (done, measured, ruled out, appended *while* working), and the rules that must never be broken, word for word, at the top of both. In the tree: a development log with a section for each change.

## 19.4 Working rules that paid off

- **Work in a copy**, check there, install into the real tree in one step with backup, checksums and restore (`tools/edit/safe_install.py`).
- **Exact edits with a uniqueness check** (`tools/edit/apply_edits.py`): they refuse when the place is not what was expected.
- **Run something.** A rule is a header with a test; a shader runs in software Vulkan; an instruction runs against an emulator. A claim about code that was never executed is a guess.
- **One build answers several questions:** switches, the lever test, counters for each hypothesis.
- **Numbers with their origin:** measured, estimated, read somewhere.
- **Break your own change** before the human does.
- **No quiet growth of scope.** Something else looks wrong: note it, do not fix it in the same change.

## 19.5 Typical failures

| Failure | Guard |
|---|---|
| fixes the named symptom, misses the regression it causes | switch, self-check, the ten places |
| believes a comment or an old note over the code | code, then log, then notes |
| writes Vulkan by the book where this driver differs | reference/radv-gfx1013.md first |
| assumes desktop Zen 2: four FPU pipes, 16 MB L3, fast `clock_gettime` | chapter 2 first |
| edits a stamped file "just a little" | stamp check in the build, a line in every handover |
| uses a header or call that exists on Linux only | compile check with the console's flags |
| claims a cause from one log line | chapter 13.7 |
| optimises what a PC profile shows | samples from the console |
| deletes while tidying up | move to `_to_delete/` |

## 19.6 A good request

```
Read AGENTS.md, then HANDOVER.md.
Build under test: 1.4.0 (first line of the log).
What I saw: in the second town at night the lamps go dark every other frame when a text box is open.
Files: town2.log, a video of 10 s.
Want: the cause and a fix behind a switch. Do not touch stamped files. I can test tonight, once.
```

---

<!-- file: docs/references.md -->
# References

Public sources. Links change; search for the name if one is dead.

## Host CPU and GPU
- **PS5's Zen 2 and its reduced FPU**, measured: Chips and Cheese, <https://chipsandcheese.com/p/the-nerfed-fpu-in-ps5s-zen-2-cores>, on a board with a harvested PS5 chip. Two arithmetic ports, stores beside them, 160 vector registers, scheduler sizes: the source of the FPU row in chapter 2.
- **Software optimization guide for AMD family 17h, models 30h and up** (Zen 2), and **Agner Fog's tables**: <https://www.agner.org/optimize/>. Latencies, ports, store buffer. Mind the missing pipes.
- **LLVM AMDGPU backend**, `gfx1013`: <https://llvm.org/docs/AMDGPUUsage.html>. Features of the target, calling and memory model, `GCR` semantics.
- **RDNA 1 shader ISA** and the **RDNA performance guide**: <https://gpuopen.com>. Encodings, wave sizes, cache behaviour.
- **PS5 GPU figures** (units, clocks, ROPs, memory): <https://www.techpowerup.com/gpu-specs/playstation-5-gpu.c3480>.
- **Mesa**: RADV <https://docs.mesa3d.org/drivers/radv.html>, switches <https://docs.mesa3d.org/envvars.html>. Family `CHIP_GFX1013`; start in `src/amd/vulkan/radv_cmd_buffer.c` (barriers), `src/amd/common/ac_gpu_info.c` (what the family has), `src/amd/compiler/` (ACO). <https://gitlab.freedesktop.org/mesa/mesa>.

## Guest CPU
- **Arm architecture reference manual** (DDI 0487), **A64 instruction pages with pseudo-code** (DDI 0602): <https://developer.arm.com>. The pseudo-code functions `FPProcessNaNs`, `FPToFixed`, `FPRecipEstimate` settle most questions of chapter 4.
- **AAPCS64, C++ and TLS ABI**: <https://github.com/ARM-software/abi-aa>.
- **Cortex-A78C technical reference manual**: extensions and implementation registers.

## Guest GPU
- **Open GPU documentation of its vendor**: <https://github.com/NVIDIA/open-gpu-doc>. Class methods (`clc597` and later), shader program header, block-linear layout, inline-to-memory, semaphores.
- **Mesa's NAK compiler**, `src/nouveau/compiler/nak/`: encoders for SM70 and later, the best public description of the instruction word (MIT).
- **deko3d**: <https://github.com/devkitPro/deko3d>. A small graphics API for the older console: image layout (`dk_image.cpp`), command words, driver constants.
- **Shader recompiler of yuzu, suyu, Eden** (GPL) and **sirit** (BSD): guest programs to SPIR-V.

## Vulkan and shaders
- **Vulkan and SPIR-V specifications**: <https://registry.khronos.org/vulkan/>, <https://registry.khronos.org/SPIR-V/>.
- **SPIRV-Tools**: <https://github.com/KhronosGroup/SPIRV-Tools>. **glslang**: <https://github.com/KhronosGroup/glslang>.
- **lavapipe**: <https://docs.mesa3d.org/drivers/llvmpipe.html>.
- **ASTC and BC**: <https://github.com/ARM-software/astc-encoder>, <https://github.com/richgel999/bc7enc_rdo>.
- **FidelityFX SDK** (FSR 3.1): <https://github.com/GPUOpen-LibrariesAndSDKs/FidelityFX-SDK>. **dxil-spirv**, for shaders that exist as DXIL only: <https://github.com/HansKristian-Work/dxil-spirv>.

## Console side, open source
- **PS5 payload SDK**: <https://github.com/ps5-payload-dev/sdk>. Headers, stubs, start-up code.
- **PS5_Vulkan** and **PS5_Mesa**: <https://github.com/mihawk-99/PS5_Vulkan>, <https://github.com/mihawk-99/PS5_Mesa>. The driver, its platform layer, the link recipe and converter.
- **Longshot**: <https://git.magicbean.dev/MagicBeanDev/Longshot>. A GPL-3.0 static recompilation of an NS2 title for the PC: lifter, host layer, replay renderer.
- **client-ps5** <https://github.com/punktfunk/client-ps5>, **ProsperoLight** <https://github.com/BlackBearRevived/ProsperoLight>: display calls, HDR10, variable refresh.
- **qssr-bridge** <https://github.com/mtp-24/qssr-bridge>, **VI.QSSR** <https://github.com/Clippy95/VI.QSSR>: Sony's QSSR on a base console (GPL-3.0).
- **dav1d** <https://github.com/videolan/dav1d>, FFmpeg, libopus, zstd, **Dear ImGui** <https://github.com/ocornut/imgui>.

## Tools
- **capstone** <https://github.com/capstone-engine/capstone>, **unicorn** <https://github.com/unicorn-engine/unicorn>.
- **Clang**: profile use <https://clang.llvm.org/docs/UsersManual.html#profile-guided-optimization>, ThinLTO <https://clang.llvm.org/docs/ThinLTO.html>, ThreadSanitizer <https://clang.llvm.org/docs/ThreadSanitizer.html>.

## How to read somebody else's port
1. Its settings list: every switch is a problem somebody had.
2. Its closed issues and changelog, newest first.
3. The difference between two versions, not the whole tree.
4. Port one change at a time, and note its commit.

---

<!-- file: reference/a64-to-zen2.md -->
# AArch64 forms on Zen 2

What each guest instruction becomes, and what it costs. The C is in `examples/a64_forms/`, held against an emulator form by form. "Host" is the number of instructions clang 18 leaves at `-O2 -march=znver2` when the flags are not used, on the usual path. Read together with chapter 4.

## 1. Registers and flags

| Guest | Host | Note |
|---|---|---|
| x0-x30, SP | fields of the context, or C locals in hot functions | a field costs ~5 cycles a store-load round trip; 16 host registers hold about six guest ones besides temporaries |
| N Z C V | four bytes, or C locals | packed into one word, each branch costs a mask and shift, and each compare a merge |
| v0-v31 | 16-byte fields; XMM locals where a chain stays inside a block | never two 64-bit halves in general registers: an XMM ↔ GPR hop is ~3 cycles each way and takes a slot of the FPU |
| FPCR, FPSR | fields; FZ mirrored into MXCSR (FTZ + DAZ) | FPSR's sticky bits are read by almost nobody: check once with a trap |

**Subtract:** `C` is "no borrow", the opposite of x86's CF. Written `v = n ^ ((int64_t)a < (int64_t)b)`, a `cmp; b.lt` pair compiles to `cmp; setl` or `cmp; jl`. Written with the xor formula from the manual it stays 7 instructions, at every loop test of the program.

## 2. Integer

| Form | Host | How |
|---|---|---|
| `ADD(S)`, `SUB(S)`, `ADC(S)`, `SBC(S)` | 1-2 | plain C; carry through `unsigned __int128` |
| `CCMP cond, nzcv` | 3-5 | `if (cond) flags(a - b) else flags = nzcv`: becomes a branch or cmov chain. The compiler joins them if flags are locals |
| `CSEL`, `CSINC`, `CSNEG`, `CSINV` | 1-2 | `cond ? a : b`: cmov |
| `UBFM/SBFM/BFM` (all of LSL, LSR, ASR, UBFX, SBFX, UBFIZ, BFI, BFXIL, UXTB, SXTW) | 1-4 | masks known when lifting: write the shift pair, not a helper with branches |
| `ROR`, `EXTR` | 1, 3 | `rorx`; `shr, shl, or` (`shrd` is slow on Zen) |
| `LSLV/LSRV/ASRV/RORV` | 1 | `shlx`, `shrx`, `sarx`: mask to 63 or 31 as the guest does |
| `CLZ`, `CLS`, `RBIT`, `REV` | 1, 4, 9, 1 | `lzcnt`; `sar xor lzcnt dec`; `bswap` + two `pshufb`; `bswap` |
| `UMULH`, `SMULH`, `UMADDL`, `SMADDL` | 1-2 | `mulx`, `imul` |
| `UDIV`, `SDIV` | 4-5 | test for 0 (result 0) and −1. A 64-bit `div` is ~15 to 45 cycles here: clang adds a 32-bit way if it knows the operands are small |
| `CRC32C*` / `CRC32*` | 1 / table | SSE4.2 has only the C polynomial |
| `MADD/MSUB` | 2 | `imul, add` |

## 3. Memory and atomics

| Form | Host | Note |
|---|---|---|
| `LDR/STR` all sizes, unaligned too | 1 + mark | window base is a constant: `mov reg, [base_const + x]` needs the base in a register: leave that to clang, one register for the function |
| `LDP/STP x` | 2 | mark once. Two 8-byte moves are not one 16-byte access: if two threads share a pair as one value (sequence + pointer), use `vmovdqa`, atomic on Zen 2 for aligned 16 bytes |
| `LDP/STP q` | 2 | `vmovups` |
| `LDRSW`, `LDRSB` … | 1 | `movsx` |
| pre/post index | +1 | write the base **after** a possible fault, as the guest would see it |
| `LDAR`, `LDAPR` | 1 | `mov` |
| `STLR` | 1 | `mov`; `xchg` if a later load of another address must not pass it (chapter 4.7) |
| `LDXR … STXR` loop | `lock cmpxchg` | remember address and value at the load, compare-and-swap at the store |
| `LDADD`, `SWP`, `LDSET`, `LDCLR`, `LDSMAX` … | `lock xadd`, `xchg`, CAS loops | with no result used: `lock add`, `lock or` |
| `CAS`, `CASP` | `lock cmpxchg`, `cmpxchg16b` (`-mcx16`) | ~20 cycles in L1 uncontended, 100+ from the other core complex |
| `DMB ISH` | `lock or dword [rsp], 0` | cheaper than `mfence` on Zen 2 |
| `DC ZVA` | 64-byte block | `DCZID_EL0` must say 64; two AVX stores |
| `DC CVAC`, `DC CIVAC`, `IC IVAU` | nothing | the GPU snoops the CPU's caches for write-back memory. GPU → CPU: chapter 8 |
| `PRFM` | `prefetcht0/1`, or nothing | the original's distances are for another machine |

## 4. Floating point

| Form | Host | Rule |
|---|---|---|
| `FADD FSUB FMUL FDIV FSQRT` | 1 + 3 | host result, then `cmpunord r,r; vtestps; jnz cold`. In the cold path give NaNs the guest's way |
| `FMADD` family, `FMLA`, `FMLS`, by element | 1 + 3, +1 | `vfmadd`; the element with one `vshufps`. Never split into multiply and add |
| `FMIN/FMAX` | 6 | min in both orders, **OR**; max in both orders, **AND**: this makes −0 and +0 come out right. NaN test on the operands |
| `FMINNM/FMAXNM` | 6 | the same; a quiet NaN beside a number loses |
| `FCMP` | 1-3 | `n = a<b, z = a==b, c = !(a<b), v = unordered`. `vucomiss` with the right jumps if flags are locals |
| `FCVTZS/ZU` scalar | 5-9 | `cvttss2si` gives 0x80…0 for everything out of range: saturate, and NaN → 0. Range known (indices, after a clamp): plain |
| `FCVTZS .4S` | 7 | `cvttps2dq ^ (a >= 2^31)`, then `& ordered(a)` |
| `FCVTNS/MS/PS/AS` | +1 | `roundps` first. `FCVTAS` (ties away) has no host mode: `trunc(x + copysign(0.49999997, x))` |
| `SCVTF/UCVTF` | 1-4 | unsigned 64-bit: clang's two-halves sequence rounds once |
| `FCVT` half ↔ single | 1 | `vcvtph2ps`, `vcvtps2ph` (F16C). The alternative half format bit is never set |
| `FRINTM/P/Z/N/I` | 1 | `roundps`. `FRINTA` as FCVTAS |
| `FRECPE`, `FRSQRTE`, `URECPE` | ~8 with a table | 8-bit estimate from the architecture's table. The two Newton steps behind it hide a wrong table almost completely: only the last bits of animations drift, for weeks |
| `FRECPS`, `FRSQRTS` | 2 | `2 − a·b`, `(3 − a·b)/2` fused; `0 · inf` gives 2 and 1.5 |

**NaN rule.** Guest: first signalling operand made quiet, else first quiet operand; for `FMADD` the addend is asked first; a NaN made from numbers is `0x7fc00000`. Host: first operand if it is a NaN of either kind, else the second; made from numbers `0xffc00000`. They differ only if a lane of the result is a NaN, hence one test.

**With native floats** (chapter 4.6, level 2) the `+3` goes away. What to keep exact: min, max, compares, conversions, estimates.

**Flush to zero.** Guest `FPCR.FZ` flushes inputs and outputs, tininess tested *before* rounding; MXCSR's FTZ tests *after*. A result that rounds up to exactly 2⁻¹²⁶ is the only difference.

## 5. Vectors

| Form | Host | How |
|---|---|---|
| `AND ORR EOR BIC ORN` | 1-2 | |
| `BSL BIT BIF` | 3, or 1 | `blendv` if the mask comes from a compare |
| `ADD SUB MUL ADDP` | 1 | `vphaddd` for `ADDP .4S` is several µops: no better than two shuffles and an add |
| `CMEQ CMGT CMGE CMHI CMHS CMTST` | 1-4 | unsigned: `min == a`, or flip the sign bits |
| `EXT` | 1 | `vpalignr` |
| `ZIP UZP TRN` | 1-2 | unpack; `shufps 0x88 / 0xdd`; shuffle + blend |
| `DUP`, `INS`, `UMOV`, `MOVI`, `MVNI` | 1 | `vpbroadcast`, `vpinsr`, `vpextr`, constant |
| `REV16/32/64`, `RBIT .16B`, `CNT` | 1, 6, 8 | `pshufb` tables. No `vpopcntb` on Zen 2 |
| `TBL` 1, 2, 3-4 registers | 2, 10, more | `pshufb` returns 0 for bit 7 set, the guest for index ≥ 16·n: add 0x70 with saturation first |
| `TBX` | +1 | blend with the old value |
| `SSHL USHL SRSHL …` by register | 8 | the shift is the low **signed byte** of the lane; negative is right. AVX2 has variable shifts for 32 and 64 bits only: 8 and 16 bits by multiply or widen |
| `SHRN RSHRN UQSHRN SQXTN UQXTN XTN` | 2-4 | `packus` saturates from *signed*: `pminud` first. `XTN`: `pshufb` |
| `SXTL UXTL SHLL` | 1 | `vpmovsx/zx` |
| `SMULL UMULL SMLAL .4S←.4H` | 3-4 | `mullo, mulhi, unpack`; from 32 bits: `vpmuldq` |
| `SQDMULH .8H`, `SQRDMULH .8H` | 10, 3 | `pmulhrsw`, fix 0x8000 · 0x8000 |
| `SDOT UDOT` | 5-8 | no VNNI: `pmaddubsw` saturates: split bytes into even and odd |
| `ADDV UADDLV SMAXV …` | 4-7 | `psadbw` for bytes; shuffle ladder |
| `LD1/ST1 {1-4}`, `LD1R` | 1 each | |
| `LD2 LD3 LD4` interleaved | 4-12 | shuffles; check whether the function is a known `memcpy`-like loop to replace whole |
| `AESE AESMC PMULL SHA256*` | 2, 1, 1, 2-4 | AES-NI: `AESE` = `aesenclast(x ^ k, 0)`; `AESMC` = `aesenc(aesdeclast(x,0),0)`, or fuse the pair |

**256 bits:** the pipes are 256 bits wide, but there are two for arithmetic instead of the usual four (chapter 2). Worth it in host code (`memcpy`, mixers, unswizzle), not for lifted 128-bit code.

## 6. What a hot function should look like

```
guest                          first lift                                            after
ldr  s1, [x8, #12]             mov rax,[c+x8]; mov ecx,[win+rax+12]; mov [c+v1],…     vmovss  xmm1, [win + r8 + 12]
fmul s1, s1, s2                movd ×2, mulss, ucomiss, jp, movd, mov [c+v1]…          vmulss  xmm1, xmm1, xmm2
fadd s0, s0, s1                …                                                     vaddss  xmm0, xmm0, xmm1
subs x9, x9, #1                … n,z,c,v stored                                       dec     r9
b.ne loop                      cmp byte [c+z],0; je                                  jne     loop
```
Get there in this order: flags as locals, registers as locals, floats as XMM values from statement to statement, one mark for a run of stores. Look at the disassembly of the ten hottest functions after each step: the numbers of loads from the context (`[rdi + …]`) and of `vmovd`/`vmovq` tell you what is missing.

---

<!-- file: reference/console-calls.md -->
# Console calls a port needs

Declarations as used by open homebrew, with what was learned about each. All return a negative number (`0x80……`) for an error unless noted. Nothing here is about getting code onto a console. Read together with chapter 8.

## 1. Memory

```c
int32_t  sceKernelAllocateDirectMemory(int64_t from, int64_t to, size_t bytes, size_t align, int type, int64_t *phys);
int32_t  sceKernelMapDirectMemory(void **addr, size_t bytes, int prot, int flags, int64_t phys, size_t align);
int32_t  sceKernelReserveVirtualRange(void **addr, size_t bytes, int flags, size_t align);
int32_t  sceKernelReleaseDirectMemory(int64_t phys, size_t bytes);
int32_t  sceKernelMunmap(void *addr, size_t bytes);
int32_t  sceKernelMprotect(const void *addr, size_t bytes, int prot);
int32_t  sceKernelQueryMemoryProtection(void *addr, void **start, void **end, uint32_t *prot);
int32_t  sceKernelDirectMemoryQuery(int64_t offset, int find_next, void *info, size_t info_size);      /* {int64 start, end; int32 type} */
int32_t  sceKernelAvailableDirectMemorySize(int64_t from, int64_t to, size_t align, int64_t *phys, size_t *largest);
int32_t  sceKernelAvailableFlexibleMemorySize(size_t *bytes);
int64_t  sceKernelGetDirectMemorySize(void);
int32_t  sceKernelGetCurrentCpu(void);
```

| Constant | |
|---|---|
| protection | 1 CPU read, 2 CPU write, 4 CPU execute, **0x10 GPU read, 0x20 GPU write** |
| flags | 0x10 fixed address |
| type | **12**: write-back, coherent for CPU and GPU. For everything, the C heap included |
| page | 16 KB. Useful unit 64 KB. 2 MB alignment of *both* addresses gives large pages |

- **Direct memory** (12,016 MiB seen by a title on this console) is what you want. **Flexible memory** is a small pool of its own, and the loader takes `.data` and `.bss` from it: over ~188 MB of `.bss` and the title does not start (`Not enough flexible memory to load executable`), and may take the system's interface down with it.
- **Order for a commit:** allocate physical → map at a private address → zero → map `MAP_FIXED` at the guest address → unmap the private one. The same physical range may be mapped several times: that is how zeroing, moving and checking work without the title noticing.
- **Decommit:** `sceKernelReserveVirtualRange` with the fixed flag over the mapping replaces it in one step. `Munmap` first leaves a hole that another thread's `mmap` can take.
- A reservation larger than 16 GB fails: make it in pieces.
- Ask for no address and you may get one inside the GPU driver's window (from 256 GB): name your own ranges.
- Counting free memory: `AvailableDirectMemorySize` gives the largest hole only; the sum needs a walk with `DirectMemoryQuery` (0.3 to 1.5 ms with thousands of pieces). One low-priority thread does it.
- Changing protection of one page: 26 to 43 µs with its fault. A `Mprotect` over 100 MB: 9 ms.
- Failure at the limit is not local: a driver allocation that fails after yours succeeded can end in a GPU fault that restarts the system's interface. Keep the reserve of chapter 10.

## 2. Threads, time, sleeping

```c
int32_t  scePthreadSetprio(pthread_t t, int32_t prio);              /* 256 most important … 700 default … 767 least */
int32_t  scePthreadSetaffinity(pthread_t t, uint64_t mask);         /* title: 0x1fff, 13 logical processors */
uint64_t sceKernelGetTscFrequency(void);                            /* rdtsc is constant rate */
int      _umtx_op(void *obj, int op, unsigned long val, void *uaddr, void *uaddr2);
int      sceKernelUsleep(unsigned us);                              /* wakes late: sleep short of the goal and spin the rest */
```
- Strict priorities with first-in-first-out inside a level: a thread that spins at 700 on a processor never lets another 700 thread there run. A higher one always does.
- Futex: `UMTX_OP_WAIT_UINT_PRIVATE` (15) with a relative `timespec` in `uaddr2` and its size in `uaddr`; `UMTX_OP_WAKE_PRIVATE` (16) with the number of threads in `val`. Errors come in `errno` (`ETIMEDOUT`, and `EFAULT` for a word on a page your own handler would have made readable: read the word yourself first). Waking and running takes 7 to 8 µs on a PC, more here under load.
- `clock_gettime` is a real system call: 0.8 µs. Own clock: `rdtsc`, 128-bit multiply by `10^9 / frequency`, offset taken once.
- Threads take the priority and mask of their creator. Set both in the thread's first lines.
- `sigaltstack` + `SA_ONSTACK` + `SA_SIGINFO` work for faults (`SIGSEGV`, `SIGBUS`). The handler may map memory and return. Keep the alternate stack at 64 KB or more per thread.
- The unwinder can walk your frames if `.eh_frame_hdr` is loaded. With `-fno-omit-frame-pointer` you do not need it.

## 3. GPU submission

```c
struct   agc_submit { void *words; uint32_t word_count; uint8_t flag, padding[3]; };                    /* PM4 packets */
int32_t  sceAgcDriverSubmitDcb(struct agc_submit *description);     /* the Vulkan driver does this for you */
int32_t  sceAgcSuspendPoint(void);                                  /* may block 1.3 ms; without it work can wait a refresh */
```
The Vulkan driver starts Sony's graphics library as version 8. A second library that asks for a newer one has to be told that this is done: chapter 11.6.

A title that submits nothing for a few seconds is fine. A GPU that does not finish within some seconds takes the title down, sometimes the console: own watchdog at 3 s.

## 4. Video output

```c
struct   video_buffer { void *data, *metadata, *reserved[2]; };
int      sceVideoOutOpen(int32_t user, int32_t bus, int32_t index, const void *param);                   /* 0xff, 0, 0, NULL */
void     sceVideoOutSetBufferAttribute2(void *attr80, uint64_t pixel_format, uint32_t tiling, uint32_t w, uint32_t h, uint64_t, uint32_t, uint64_t);   /* 80 bytes; tiling 0 = 64 KB R_X */
int      sceVideoOutRegisterBuffers2(int32_t handle, int32_t set, int32_t start, struct video_buffer *buffers, int32_t n, void *attr, int32_t, void *option);
int      sceVideoOutSubmitFlip(int32_t handle, int32_t index, uint32_t mode, int64_t argument);          /* mode 1: at the vertical blank; 2: at the next line, a cut in the picture on a fixed screen */
int      sceVideoOutGetFlipStatus(int32_t handle, uint64_t status[16]);                                  /* [0] flips so far, [1] process time of the last one (us), [2] its time stamp counter, [3] the argument of the flip now on the screen */
int      sceVideoOutSetFlipRate(int32_t handle, int32_t rate);                                           /* 0: 60, 1: 30, 2: 20 */
int      sceVideoOutWaitVblank(int32_t handle);
int      sceVideoOutIsOutputSupported(int32_t handle, uint32_t mode, const void *, const void *, const void *);     /* mode 15: 120 Hz */
int      sceVideoOutConfigureOutput(int32_t handle, uint32_t mode, const void *, const void *, const void *);       /* 15 to switch, 1 to go back */
int      sceVideoOutGetDeviceCapabilityInfo_(int32_t handle, uint64_t *info, size_t size);               /* bit 0x80: HDR10 can be shown (0x181; else 0x101) */
int32_t  sceVideoOutVrrUnpegFromFixedRate(int32_t handle);                                              /* variable refresh: the output follows the flips. System software 5.02 and later */
int32_t  sceVideoOutVrrPegToFixedRate(int32_t handle, uint64_t, uint64_t);                              /* and is held at its rate again (0, 0) */
```
- 8-bit SDR (`0x8000000000000000`, B8G8R8A8) and HDR10 (`0x8100070422000000`: red in the low 10 bits, BT.2020, PQ) buffers have the same size and tiling, only the code differs. A title may register HDR10 only if `attribute` in its `param.json` has bit `0x20000000`; else error `0x80290003`: register the same buffers as SDR at once, so that there is a picture. One kind for a run. `examples/ps5/hdr10_output.c`.
- `0x80290009`: busy, the flip queue is full.
- `0x8029001c`: the output is already in the state asked for (the two variable refresh calls). Not an error.
- The SDK's stub has not got those two: link against a stub that names them. A weak import stays empty even where the function is there. On older system software the loader answers 0, or one address for both.
- `param.json`, `attribute3`: 0x40000 asks for a variable refresh. With 0x80000 or 0x100000 beside it the console logs an unknown parameter and keeps the rate fixed.
- The refresh is 59.94 Hz: 16.683 ms. A timer at 16.667 ms drifts through the refresh every 17 s: pace by the flip status or the blanks you counted.
- After a flip was submitted its buffer is on the screen until the *next* flip has happened. Four buffers: one shown, one queued, one ready, one being drawn.

## 5. Sound

```c
int32_t  sceAudioOutInit(void);
int32_t  sceAudioOutOpen(int32_t user, int32_t type, int32_t index, uint32_t grain, uint32_t rate, uint32_t format);
int32_t  sceAudioOutOutput(int32_t port, const void *samples);      /* blocks until the port takes the next grain */
int32_t  sceAudioOutClose(int32_t port);
```
| Port | type | user | format | |
|---|---|---|---|---|
| main, stereo | 0 | 0xff | 1 (S16 × 2) | grain 256 … 2,048, a multiple of 256 |
| main, 8 channels | 0 | 0xff | 2 (S16 × 8) | order FL FR FC LFE, surround pair, last pair (silent for 5.1). If it is refused: stereo, and fold down |
| pad speaker | 4 | the pad's user | 0 (S16 mono) | follows cable or radio; only with a pad there |
| **pad voice coils** | 10 | the pad's user | 1 (S16 × 2) | left and right hand. Pad in vibration mode 1 (fine); mode 2 is two motors |

The guest's vibration is two tones a hand (amplitude, frequency), sent every 5 ms: synthesise `a_low · sin(f_low) + a_high · sin(f_high)` at 48 kHz, smooth the amplitudes over 4 ms, limit to 0.8.

Microphone: `sceAudioInInit()`, then `sceAudioInOpen(user, 1, 0, 256, 48000, 0)` (type 1 general, 0 voice chat; else 16,000 Hz): S16 mono. `sceAudioInInput` blocks for a grain: a thread of its own. Open it **early**, before the title's memory is taken, and keep it: late, both calls were refused. `sceAudioInGetSilentState`: 0 is the only state in which sound may be used.

## 6. Pad

```c
struct pad_sample {                 /* 120 bytes */
    uint32_t buttons;
    uint8_t  lx, ly, rx, ry, l2, r2, reserved[2];
    float    orientation[4];        /* 0x0c  quaternion */
    float    accel[3];              /* 0x1c  g */
    float    gyro[3];               /* 0x28  rad/s */
    uint8_t  touch[24];             /* 0x34 */
    int32_t  connected;             /* 0x4c */
    uint64_t time_us;               /* 0x50 */
    uint8_t  rest[32];
};
int  scePadOpen(int32_t user, int32_t type, int32_t index, const void *param);                          /* type 0 */
int  scePadRead(int32_t handle, void *samples, int32_t n);                                              /* up to 64 since the last call, ~250 Hz */
int  scePadSetMotionSensorState(int32_t handle, bool on);                                               /* off after every open */
int  scePadSetAngularVelocityDeadbandState(int32_t handle, bool on);                                    /* off for aiming */
int  scePadSetVibrationMode(int32_t handle, int32_t mode);                                              /* 1 voice coils, 2 motors */
int  scePadSetVibration(int32_t handle, const uint8_t motors[2]);
int  scePadSetLightBar(int32_t handle, const uint8_t rgba[4]);
int  scePadSetTriggerEffect(int32_t handle, const struct trigger_param *p);
struct trigger_command { uint32_t mode; uint8_t zero[4], data[48]; };                                   /* 0 off; 1 from place data[0] on a pull of data[1]; 2 a click between data[0] and data[1], strength data[2]. Places 0-9, strengths 1-8 */
struct trigger_param   { uint8_t which, zero[7]; struct trigger_command l2, r2; };                      /* 120 bytes; which: 1 L2, 2 R2 */
```
| Button | Bit | | Button | Bit |
|---|---|---|---|---|
| L3, R3 | 0x2, 0x4 | | L1, R1 | 0x400, 0x800 |
| options | 0x8 | | triangle, circle | 0x1000, 0x2000 |
| up, right, down, left | 0x10, 0x20, 0x40, 0x80 | | cross, square | 0x4000, 0x8000 |
| L2, R2 | read the analogue bytes | | touch pad pressed | 0x100000 |

Pads belong to users: enumerate the logged-in ones (`sceUserServiceGetLoginUserIdList`) once a second. Mode 5 (a growing pull), known from drivers for other systems, is refused here (`0x80920001`): look at the return code before you build on one.

## 7. The rest

- `sceSystemServiceHideSplashScreen()` after your first picture is ready.
- Leaving: `sceSystemServiceLoadExec("exit", NULL)`, then sleep for ever. `exit()` or returning from the entry point is reported as a crash.
- `sceKernelDebugOutText(0, text)`: the kernel log. Several hundred lines a second cost percents of a core.
- Files: the title's folder is `/app0`. Writes in it work for homebrew titles, slowly: ~60 ms a call whatever its size.

## 7. Libraries

```c
int32_t  sceKernelLoadStartModule(const char *path, size_t args, const void *argp, uint32_t flags, const void *option, int *result);    /* > 0: its handle */
int32_t  sceKernelDlsym(int32_t module, const char *name, void **at);                                   /* C++ functions by their mangled names */
int32_t  sceKernelGetModuleInfo(int32_t module, void *info);                                            /* 352 bytes, the first 8 hold that size; up to 4 segments: address, size, rights */
```
- A library marked for a newer SDK than the title's is refused.
- Before you call it: is it where the answer says? Compare 64 bytes of its constants with the file.

---

<!-- file: reference/gga-to-vulkan.md -->
# The guest graphics API, call by call, and its Vulkan side

Names are given without their prefix. The API is low level: state objects by value, explicit memory, no validation, no implicit synchronisation. Read together with chapter 6.

## 1. Objects

Live in memory the title provides. Its code copies them by value, puts them on the stack, and never tells you when they go. So an object must hold everything itself, or an index, never a host pointer.

| Object | Bytes | Put into it |
|---|---|---|
| Device | 0x3000 | flags, window origin, depth mode |
| Queue | 0x2000 | number of submits |
| MemoryPool | 0x100 | guest address, size, flags, GPU address |
| Buffer | 0x30 | pool, offset, size |
| Texture | 0x80 | description (target, format, flags, size, levels, swizzle, block height), pool, offset, **serial**: a new number at each Initialize, because the title re-uses objects and memory |
| TextureView | 0x10 | packed: levels, layers, format, target, swizzle, and which of them are set. Titles reserve exactly 16 bytes on the stack |
| Sampler | 0x30 | filters, wraps, compare, LOD, anisotropy, border, reduction |
| TexturePool, SamplerPool | 0x20 | pool, offset, count |
| Program | 0xC0 | up to 6 × {code address, control section}, serial |
| CommandBuffer | 0xA0 | slot in the host's table of recordings, bytes "used" |
| Sync | 0x40 | fence number |
| Event | 0x40 | address of a 32-bit word in guest memory |
| Window | 0x180 | textures (2 to 4), interval, crop, next |
| BlendState, DepthStencilState, VertexStreamState | 8 | bit fields |
| ColorState, ChannelMaskState, PolygonState, VertexAttribState | 4 | bit fields |
| MultisampleState | 0x18 | |

**Inlined SDK code** in the title touches CommandBuffer directly: a dirty flag at +0x10, and a write pointer at +0x20 with its end at +0x28. If 0x30 bytes fit, the title writes raw GPU methods itself. Set them to `~0` and `0`: nothing ever fits, and each call comes to you.

**Function pointers.** The title asks for each function by name (`GetProcAddress`) and calls through a table, or calls the SDK's exports. Give both the same host functions. A name you do not have must stop with its name in the log at the *call*, not at the look-up.

## 2. Device properties the title asks for

Wrong values here make heaps too small or features silently disappear. Ask the SDK's own driver code once for all ids (run the lifted function in a test program) and keep the table. The ones that decide things:

| Property | Value | | Property | Value |
|---|---|---|---|---|
| API version | as the title's SDK expects: below it, graphics setup is skipped | | Storage buffers a stage | 16 |
| Uniform buffers a stage | 14, 64 KB each, aligned to 256 | | Textures a stage | 32 combined, 128 separate + 32 samplers |
| Vertex buffers / attributes | 32 in the table, 16 used | | Images a stage | 8 |
| Texture / sampler descriptor | 32 bytes each | | Descriptor pools | 1,048,576 textures, 4,096 samplers, the first 256 of each reserved |
| Command memory alignment | 4, minimum 512 bytes | | Control memory alignment | 8, minimum 256 |
| Memory pool page | 64 KB | | Texture object page | 4 KB |
| Linear stride | 32, as a target 128 | | Counter alignment | 16 |
| Workgroup | 1,024 × 1,024 × 64, 1,024 threads | | Largest texture | 16,384, 3D 2,048 |
| Subpixel bits | 8 | | Anisotropy | 16 |
| ASTC, sparse, conservative raster, viewport swizzle, passthrough geometry | 1 | | Unmapped sparse pages read 0 | 1 |

## 3. From call to record to Vulkan

| Calls (CommandBuffer…) | Record | Replay |
|---|---|---|
| `BeginRecording`, `EndRecording`, `CallCommands` | BEGIN, END, CALL, JUMP (next segment) | recording = one or more VkCommandBuffer parts |
| `SetRenderTargets` | 8 × {texture, view}, depth + view | lazily `vkCmdBeginRendering` |
| `ClearColor`, `ClearDepthStencil` | index, mask, value / depth, stencil | `vkCmdClearAttachments` inside the pass. Partial channel mask: draw a triangle with that write mask. The scissor counts |
| `ClearTexture`, `ClearBuffer` | region, value | `vkCmdClearColorImage`, else a compute fill; `vkCmdFillBuffer` |
| `SetViewport(s)`, `SetDepthRange(s)`, `SetScissor(s)` | floats, ints, up to 16 | dynamic. `y = h − y − height`, height negative for the lower-left origin mode |
| `BindBlendState`, `…ColorState`, `…ChannelMaskState`, `…PolygonState`, `…DepthStencilState`, `…MultisampleState` | the object's bytes | pipeline key or `VK_EXT_extended_dynamic_state3`. Cull, front, depth test/write/compare, stencil, bias enable are dynamic in Vulkan 1.3 |
| `BindVertexAttribState`, `…StreamState`, `BindVertexBuffer(s)` | format, offset, stream / stride, divisor / address, size | pipeline key (formats), `vkCmdBindVertexBuffers2` with strides |
| `BindProgram` | program, stage mask | program record by serial |
| `BindUniformBuffer(s)`, `BindStorageBuffer(s)` | stage, slot, address, size | push descriptors into imported memory. Size over the property: clamp |
| `BindTexture(s)`, `BindSeparateTexture`, `…Sampler`, `BindImage` | stage, slot, handle | view + sampler from the pools' tables |
| the same with **`…Deferred`** | stage, first, count, **address of the title's array** | read the array at submit, not at the call |
| `UpdateUniformBuffer` | address, bytes | ordered write: chapter 6.4 |
| `PushComputeConstants` | offset, bytes | the driver bank of the compute stage |
| `DrawArrays…`, `DrawElements…` | primitive, counts, bases | `vkCmdDraw(Indexed)`. Quads and polygons: index buffers |
| `Draw…Indirect`, `MultiDraw…IndirectCount` | argument address, count address, most, stride | `vkCmdDraw…IndirectCount`: argument layout is the same |
| `DrawMeshTasks`, `…Indirect`, `…IndirectCount` | count, first | compute, guest-shaders.md section 7 |
| `DispatchCompute`, `…Indirect` | counts | `vkCmdDispatch` outside a pass |
| `Barrier` | bits: 0x01 order primitives, 0x02 order fragments, 0x04 the same for tiled, 0x08 order indirect data, 0x10 invalidate texture cache, 0x20 shader, 0x40 descriptors, 0x80 hierarchical depth | radv-gfx1013.md section 2 |
| `CopyBufferToTexture`, `…TextureToTexture`, `…TextureToBuffer`, `…BufferToBuffer`, `SetCopyRowStride`, `SetCopyImageStride` | regions, strides, flags | image copies; format class differs → through a buffer or a draw |
| `ReportCounter`, `ResetCounter` | type, address | timestamps, sample counts → `{u64 value, u64 timestamp}` in guest memory |
| `SetRenderEnableConditional` | address, mode | draw if two counters 16 bytes apart are equal / differ |
| `SignalEvent`, `WaitEvent` | address, mode, value | written in stream order; a wait for a value another queue writes orders the two queues' replays |
| `SetPrimitiveRestart`, `SetRasterizerDiscard`, `SetDepthClamp`, `SetPolygonOffsetClamp`, `SetStencil…`, `SetBlendColor`, `SetPatchSize`, `SetSampleMask` | values | dynamic state |
| `SetTexturePool`, `SetSamplerPool` | pool | switch tables; invalidates resolved handles |
| `SetTiledCacheAction`, `SaveZCullData`, `SetShaderScratchMemory`, `DiscardColor`, workload priorities, overlap modes | nothing | hints of the original hardware |
| debug markers and groups | nothing, or labels while dumping | |

**Queue and window**

| Call | Do |
|---|---|
| `SubmitCommands(n, handles)` | hand over to the replay, give the title a number. A handle names a recording and stays valid as long as its control memory |
| `FenceSync(sync)` | sync = number of everything submitted so far |
| `SyncWait(timeout)` | chapter 6.2 and 9.4: what "done" must mean |
| `WaitSync` on a queue | order between queues |
| `Finish` | drain: only at load screens |
| `AcquireTexture` | next index round robin; signals its sync when the picture shown before is off the screen |
| `PresentTexture(window, index)` | copy to the swapchain, pace |

**Handles:** `texture id | sampler id << 20`. `RegisterTexture(pool, id, texture, view)` copies the description now: the title may free the object the next moment. Resolve id → VkImageView at use, cached by a version number *for each slot*, because titles register thousands of textures while loading and only few slots change for a given draw.

## 4. State words

Fields in the order and width a compact encoding needs, so that a hash of the raw bytes is the state's identity:

| Object | Fields |
|---|---|
| Color | blend enable a target (8), logic op (4), alpha test function (4) |
| Channel mask | 4 bits a target, r g b a from bit 0 |
| Blend, one object a target | target (3), src rgb (7), dst rgb (7), src a (7), dst a (7), equation rgb (3), equation a (3) |
| Polygon | cull (2), front (1), mode (2), offset enables (3) |
| Depth-stencil | depth test, write, func (4), stencil test, func front/back (4+4), six operations (4 each) |
| Vertex attribute | format (8), offset (19), stream (5) |
| Vertex stream | stride, divisor |

**Defaults matter:** titles bind a freshly "defaulted" object and rely on it: blending ONE, ZERO with ADD; depth test off, write **on**, function LESS; stencil ALWAYS, KEEP; cull **none**, front CCW, fill; mask all on; alpha test ALWAYS; logic op COPY; multisample on; stride and divisor 0.

## 5. Formats

| Id | Guest | Vulkan |
|---|---|---|
| 01-04, 05-09, 0a-0c | R8, R16 (float first), R32 | the same |
| 0d-10, 11-15, 16-18 | RG8, RG16, RG32 | the same |
| 19-1c, 1d-21, 22-24 | RGB8, RGB16, RGB32 | as **vertex** formats fine; as textures widen to RGBA |
| 25-28, 29-2d, 2e-30 | RGBA8, RGBA16, RGBA32 | the same |
| 31-36 | S8, D16, D24, D32F, D24S8, D32FS8 | this GPU has **no 24-bit depth**: `D32_SFLOAT(_S8)`; storage as the title sees it must still be 4 bytes a texel |
| 37, 38 | RGBX8 sRGB, RGBA8 sRGB | `R8G8B8A8_SRGB`; X: view swizzle alpha = 1 |
| 39-3c | RGBA4, RGB5, RGB5A1, RGB565 | `A4B4G4R4`, `A1R5G5B5` + swizzle R↔B, `B5G6R5`: R is in the **low** bits |
| 3d-40 | RGB10A2, …UI, R11G11B10F, RGB9E5F | `A2B10G10R10`, `B10G11R11`, `E5B9G9R9` |
| 41-48 | DXT1 without and with alpha, DXT3, DXT5, sRGB | BC1 RGB / RGBA, BC2, BC3 |
| 49-50 | RGTC1, RGTC2, BPTC | BC4, BC5, BC7, BC6H |
| 51-6c | integer converted to float, 10-10-10-2 variants | vertex only: `USCALED`, `SSCALED` |
| 6d-78 | RGBX… | as RGBA, alpha reads 1, and **writes to alpha must be masked** |
| 79-86, 87-94 | ASTC 4×4, 5×4, 5×5, 6×5, 6×6, 8×5, 8×6, 8×8, 10×5, 10×6, 10×8, 10×10, 12×10, 12×12, then sRGB | none on this GPU: transcode |
| 95-9c | BGR565, BGR5, BGR5A1, A1BGR5, BGRX8, BGRA8, sRGB | `R5G6B5`, `A1R5G5B5`, `R5G5B5A1` if sampled, `B8G8R8A8` |

Texture targets: 0 1D, 1 2D, 2 3D, 3 1D array (layers in *height*), 4 2D array, 5 2D multisample, 6 multisample array, 7 rectangle, 8 cube, 9 cube array (depth counts faces), 10 buffer.

## 6. Storage

Block linear: chapter 6.4 and `examples/block_linear/`. What the formula alone does not say:
- `height · 1.5 / 8` is **truncated** before it is rounded down to a power of two. Rounding up gives another block height for some BC sizes; the size stays the same and the picture gets black lines.
- 3D textures: blocks stay one GOB high; the block *depth* comes from `depth · 1.5` with the same steps (≥ 16 → 16, ≥ 8 → 8 …).
- Multisample: 2× doubles the width, 4× both, 8× width × 4, height × 2.
- Linear textures: stride aligned to 32 bytes, 128 as a render target; size = stride × **texel** rows, for block-compressed formats, too.
- The *minimal layout* flag (0x200): use blocks of one GOB if that makes the storage smaller than the default.
- A packaged texture has its own layout byte: low nibble log2 height, high nibble log2 depth; `SetPackagedTextureData` means copy at Initialize.
- Storage alignment is always 512 bytes. The title packs textures by it.

**Sparse pools** ("virtual"): an address range of its own, above all real pools, with a table of 64 KB pages. `MapVirtual` moves pages between them. Before pages are unmapped, write back what the GPU drew there. Keep, for each page, how many follow it contiguously: the renderer asks tens of thousands of times a frame whether a range is in one piece.

## 7. What the CPU sees

- `FlushMappedRange` / `InvalidateMappedRange` tell you what the CPU wrote or will read. Titles forget them where the original's caches forgave it: rely on write marks (chapter 4.4).
- Before an `Invalidate` returns, results of the GPU for that range must be in guest memory. This is where a careless port waits for the GPU 3 ms a frame.
- `ReadTexels`, `WriteTexels`: swizzle on the CPU, and mark the storage.

---

<!-- file: reference/guest-shaders.md -->
# Guest shaders: package, constant banks, instruction set, mesh interface

What a renderer has to know about the programs it gets. Bit numbers count from the least significant bit. Read together with chapter 7.

## 1. The package of a stage

A program is up to six stages. For each the title passes two addresses: `data` (GPU address of the code area) and `control` (CPU address of the **control section**, 0xd8 bytes).

| Control section | Size | Meaning |
|---|---|---|
| +0x00 | u32 | magic `0x98761234` |
| +0x38 | u32 | length of header + instructions in the code area |
| +0x40, +0x44 | u32, u32 | start and end of the program's constants (bank c1) in the code area |
| +0x50 | u32 | compute: local memory of a warp (32 × +0x68) |
| +0x56 | u16 | stage: 0 vertex, 1 fragment, 2 geometry, 3 tessellation control, 4 tessellation evaluation, 5 compute, 6 task, 7 mesh |
| +0x58 | 3 × u32 | compute: workgroup size |
| +0x58, +0x5a | u16, u16 | task, mesh: threads a workgroup, payload bytes |
| +0x5f | u8 | mesh: output topology, 1 points, 3 triangles |
| +0x60, +0x62 | u16, u16 | mesh: most primitives, most vertices. **Not reliably in this order.** Size both arrays by the larger one, or models get holes |
| +0x64, +0x68 | u32, u32 | compute: shared memory of a workgroup, local memory of a thread (0 means none: a program that spills and reads 0 here has no array to spill into) |
| +0xa9 | u8 | compute: push constants, in words |
| +0xb1, +0xb2, +0xb3, +0xb6 | u8 each | compute: number of uniform buffer, storage buffer, texture and image slots |
| +0xba | u8 | compute: size of its c0 bank |

Code area: a graphics stage starts with a 128-byte header, then instructions of 16 bytes, then c1. Compute has no header. A stage that has a header and no code (`length ≤ 144`) is the per-primitive output map of a mesh program.

Identity of a program: 64-bit FNV-1a over control section, then code area. **Every cache is keyed by it.** Lay a program over the whole code area up to c1's end: titles reuse the memory of freed programs.

**Header, the parts that matter** (the same layout as on older GPUs of the family, public in the vendor's documentation): fragment: 2 bits a component of each input (unused, constant, perspective, screen-linear), 4 bits a colour target of written components, bits for sample mask and depth; `kills pixels`. Vertex-like stages: maps of read and written attributes. Geometry: output topology and most vertices. Local memory size in words 1 and 2.

## 2. Constant banks

| Bank | Holds |
|---|---|
| **c0** | driver bank: addresses of storage buffers, draw parameters |
| **c1** | constants the compiler took out of the code (from the code area) |
| **c2** | texture, sampler and image handles |
| **c3** … | the title's uniform buffers, slot 0 = c3, 14 a stage |
| c24 | read by some full-screen vertex programs and never bound: reads 0 |

**c0, graphics.** A storage buffer entry is 16 bytes: `{u32 address_lo, address_hi, size, 0}`, 16 entries a stage:

| Stage | Vertex | Tess. control | Tess. eval. | Geometry | Fragment | Task | Mesh |
|---|---|---|---|---|---|---|---|
| Table at | 0x110 | 0x210 | 0x310 | 0x410 | 0x510 | **0x670** | **0x770** |

Task and mesh do *not* continue the 0x100 steps (0x610, 0x710). With the wrong base each task program reads a null buffer, finds nothing to draw, and grass, fences and doors are simply missing. c0+0x610 of a vertex stage must read as the float 2047.9375.

**c0, compute** is packed by the counts in the control section:
```
0x00          3 × u32 workgroup counts, padding
0x10          push constants, rounded up to 16 bytes
then          16 bytes a uniform buffer slot   {lo, hi, size, 0}
then          16 bytes a storage buffer slot
then           8 bytes a texture handle
then           8 bytes an image handle
```
Translators written for the older GPU look for the storage table at 0x310: give them this layout.

**c2, graphics:** 8 bytes a slot, handle in the low word: combined textures from 0x20 (32 slots), images from 0x120, separate textures from 0x168 (128 slots), separate samplers from 0x568.

**Handle** (low 32 bits): bits 0-19 index into the texture pool, bits 20-31 index into the sampler pool. The first 256 entries of both pools belong to the driver. A handle stored in the title's own uniform buffers is normal ("bindless"): the translator must track `TEX`'s register back to the constant words and emit "read (bank, offset)" as a small **handle program**, which the renderer evaluates at each draw.

A driver bank word is nearly always a copy of one word of the bound state. Find out *which* once for each program (fill the state with markers, ask, compare), then copy directly: asking anew took most of a dispatch's 8 µs.

## 3. Instruction word

| Bits | Field |
|---|---|
| 0-8 | operation |
| 9-11 | operand form (arithmetic): 1 `Rb,Rc` · 2 `Rb,imm` as third · 3 `Rb,c[]` as third · 4 `imm32` as second · 5 `c[]` as second · 6 `UR` as second · 7 `UR` as third |
| 12-14, 15 | predicate P0-P6, 7 = always true; bit 15 inverts |
| 16-23 | destination, 255 = none |
| 24-31 | first source, 255 = zero |
| 32-39 / 32-63 / 38-53 + 54-58 | second source: register / immediate / byte offset + bank |
| 62, 63 | absolute, negate of the second source (of the constant form) |
| 64-71 | third source, or second destination of texture instructions |
| 72-104 | modes: saturate, rounding 78-79, flush denormals 80, predicates in and out 81-90, uniform form 91 |
| 105-125 | scheduling: stall cycles, yield, write and read barriers, wait mask, reuse. **Ignore it**: dependencies are in your IR |

255 general registers a thread, 63 uniform registers (one value a warp, `UR63` = 0), 7 predicates, 7 uniform predicates. A warp has 32 threads. Constants can be addressed through a register (mode bits 78-79) or a uniform register.

## 4. Operations met, and what they become

Low 12 bits as they appear with the common forms.

| Group | Opcodes | Notes for the translation |
|---|---|---|
| Moves | `MOV` 202 802 a02 c02 · `UMOV` 882 c82 · `ULDC` ab9 abb · `LDC.64` b82 · `S2R` 919 · `S2UR` 9c3 · `CS2R` 805 · `R2UR` 3c2 · `P2R` 803 · `R2P` 804 · `UP2UR` 883 | `R2UR` = first active lane: `subgroupBroadcastFirst` |
| Integer | `IADD3` 210 810 a10 c10 · `IMAD` 224 424 624 824 a24 c24 e24 · `IMAD.WIDE` 225 825 a25 · `UIMAD.WIDE` 2a5 · `LEA` 211 811 a11 c11 · `LOP3` 212 812 a12 c12 · `PLOP3` 81c · `UPLOP3` 89c · `SHF` 219 819 a19 · `USHF` 299 499 899 · `SGXT` 81a · `IABS` 213 · `IMNMX` 217 817 · `ISETP` 20c 80c a0c c0c · `UISETP` 28c 88c · `SEL` 207 807 · `USEL` 287 887 · `FLO` 300 · `POPC` 309 · `BREV` 301 · `PRMT` 816 | `IADD3` has two carry predicates out and in: 64-bit addresses are built with them, so keep carry exact. `LOP3` carries its truth table in bits 72-79: recognise and/or/xor/not and `a & b \| c`, else emit the sum of minterms |
| Float | `FADD` 221 421 621 821 a21 · `FMUL` 220 820 a20 c20 · `FFMA` 223 423 623 823 a23 c23 e23 · `FMNMX` 209 809 · `FSETP` 20b 80b · `FSET.BF` 20a 80a · `FSEL` 208 808 · `MUFU` 308 b08 d08 · `FRND` 307 · `F2F` 304 · `F2FP` 23e · `F2I` 305 311 · `I2F` 306 312 · `I2FP` 245 | `FFMA` is a true fused multiply-add. `MUFU` operation in bits 74-79: 0 cos, 1 sin, 2 exp2, 3 log2, 4 rcp, 5 rsq, 8 sqrt. **sin and cos take turns, not radians** (×1/2π is already in the program). `FMNMX` picks max when its predicate is false |
| Half floats | `HADD2` 230 430 630 · `HMUL2` 232 832 · `HFMA2` 231 431 831 · `HMNMX2` 240 · `HSETP2` 234 | two values a register, swizzle bits 60-61 a source |
| Textures | `TEX` b60 f60 361 · `TXD` b6c · `TLD` b66 367 · `TLD4` b63 f63 · `TMML` b69 f69 36a · `TXQ` b6f 370 | f60: handle in a uniform register, 361/370/36a: in a register. Bits 61-63 dimension: 0 1D, 1 2D, 2 3D, 3 cube, +4 with an array index (first operand). 72-75 component mask, 76 offsets, 78 depth compare, 87-89 LOD mode. Results are packed: two registers from Rd, two from the second destination. Operands likewise: array index, coordinates, LOD or bias, offsets, reference value, spread over Ra and Rb. `TMML` returns 8.8 fixed point |
| Images | `SULD` b97 · `SUST` b9b · `SUATOM` 593 · `SURED` 59f | `.IGN`: out-of-range coordinates are ignored: clamp or test |
| Memory | `LDG` 381 981 · `STG` 386 986 · `ATOMG` 3a8 9a8 3a9 · `RED` 98e · `LDS/STS` 984 388 · `ATOMS` 38c f8c · `LDL/STL` 983 387 987 · `MEMBAR` 992 | 64-bit addresses: section 5 |
| Fragment | `IPA` 326 526 · `KIL` 95b · `FSWZADD` 822 · `ALD` 321 · `AST` 322 | `IPA` gives attribute / w; the program multiplies by w itself (`MUFU.RCP` of position.w). The pair cancels: section 6 |
| Warp | `VOTE` 806 · `VOTEU` 886 · `SHFL` 589 989 f89 · `MATCH` 3a1 · `REDUX` 3c4 | needs a subgroup of 32: section 6 |
| Control | `BRA` 947 · `BRX` 949 · `BRXU` 958 · `CALL.REL` 944 · `RET.REL` 950 · `EXIT` 94d · `BSSY` 945, `BSYNC` 941, `BREAK` 942, `WARPSYNC` 948 · `BAR` b1d | reconvergence instructions are no-ops for a structured translator. `CALL/RET` keep the return address in a register pair: inline or outline by following the copies. `EXIT` under a predicate in a loop is a second way out |
| Matrix | `HMMA` 23c · `LDSM` 83b · `MOVM` 23a | small neural networks in the title's upscaler. 16×16 by 16×8 half floats, spread over the warp. Expand with shuffles (slow), or replace the pass |
| Mesh | `ISBERD` 923 · `ISBEWR` 927 | section 7 |

Capture a program by walking from the first instruction, following branches, until an unconditional `EXIT` or the closing branch to itself with no branch target behind it. A word that would branch out of the program is padding or data: stop before it.

## 5. Pointers

Everything the title reads that is not in c3-c16 is a 64-bit address: storage buffers via c0's table, and pointers stored *inside* buffers.

1. **Follow the address back.** Low and high word come from `c[bank][o]`, `c[bank][o+4]` through `IADD3`+carry, `LEA`, `IMAD.WIDE`. If they end at a c0 storage entry, emit a storage buffer load at `address − base`. The driver aligns buffer offsets to 16 or 256 bytes, the title does not: mask on both sides of the subtraction.
2. **All others go through a page table** in a storage buffer: `entry = pages[(address − window_base) >> 16]`, 8 bytes each, a device address; then a 64-bit buffer reference load. `examples/guest_pointers/`.
3. Windows (two or three pieces of 4 to 8 GB) must cover every place your platform puts guest memory. An address outside goes to entry `miss`, whose page is full of zeros. **No branches.**
4. The first translator written for this tested the address against each bound buffer first: 2 to 70 compares *a load*. The driver inlines it at every call: 45,806 instructions for a vertex shader that reads light probes. With 2 alone: 2,976.
5. Unaligned and sub-word loads: load 32-bit words, shift. 128-bit loads: four words; the vectoriser of the driver puts them back together if the reference is declared with 16-byte alignment and really has it.

## 6. Rules for the SPIR-V

| Topic | Rule |
|---|---|
| Contraction | `NoContraction` on every `FMUL`, `FADD`. `FFMA` → `Fma`. Positions computed by two programs (depth pass, colour pass) must be equal **to the last bit** |
| Denormals | flush flag set in the program → `DenormFlushToZero 32`, half floats preserve |
| NaN and infinities | `SignedZeroInfNanPreserve 32`. `min(NaN, x) = x` on the guest: `NMin`, `NMax`. Colour targets: a NaN written to a half-float target spreads through bloom; guard the outputs |
| `F2I` | saturates, NaN → 0: clamp before `ConvertFToS` |
| Division | `RCP` + `FMUL` in the program: keep, do not "simplify" into a division |
| Perspective | a raw `IPA` is the interpolated attribute × `gl_FragCoord.w` (= 1/w). The program then multiplies by `RCP(1/w)`. Recognise the pair and leave both out: one instruction instead of three |
| Sign tricks | `x ^ 0x80000000`, `x & 0x7fffffff` on a value only used as float → `FNegate`, `FAbs`: free modifiers on this GPU. **Fragment stages only**, and only when no integer use exists |
| Warp size | ask for 32 (`VkPipelineShaderStageRequiredSubgroupSizeCreateInfo`). This GPU allows it for compute only: other stages may run with 64, so lane masks have to be cut to "my half": `ballot >> (lane & 32)` |
| Shuffles between quads | `FSWZADD` and quad `SHFL` = derivatives. `OpDPdxFine`, or quad broadcasts |
| Early tests | early depth test unless the program writes depth, kills or stores: then late |
| Kill | `OpDemoteToHelperInvocation`, or neighbours lose their derivatives |
| Loops | structured control flow must be built from arbitrary jumps: use dominators and *selection with an extra variable*; keep the number of phis low (a mesh program ended with 80,000 phis, 14 s and 2.9 GB in the driver) |

## 7. Task and mesh programs

They talk to the hardware through a *stage buffer*, byte-addressed with `ISBERD` (read) and `ISBEWR` (write). Mode bits: 75 `.32` (else 8 bits), 76-77 = 3 `.ATTR` (attribute region, else map region), 78 `.SKEW` (32 vertices interleaved), 79 `.O` (own output; a read with it reads back what the program wrote). `ISBERD`: destination 16-23, address register 24-31, offset 40-63. `ISBEWR`: data in 32-39. Addresses are plain byte offsets in the region.

**Task input:** byte 0 is the task workgroup's index **plus the draw's first workgroup**. A draw is `[first, first + count)`. Without `first` each foliage draw shows the first records again.

**Task output region**

| Byte | |
|---|---|
| 0 | the reader's own workgroup index: a mesh workgroup finds its number here |
| 4 | number of mesh workgroups to start. Memory holds old values: **set it to 0 before the program runs** |
| 8 … | payload, as large as the control section says |

**Mesh output, map region:** the number of primitives as a 32-bit write at byte 3 (the map is filled from its end), and one 8-bit vertex index a corner: 3 for a triangle, 1 for a point.
**Mesh output, attribute region:** groups of 32 vertices; in a group one *line* of 32 words for each component that the header's output map marks, in attribute order (position 0x70, generics from 0x80). `word = (vertex >> 5) · 32 · lines + line · 32 + (vertex & 31)`. A header-only stage names the lines that are per primitive.
Components the program does not write must read as (0, 0, 0, 1) in the fragment stage, or colours sparkle.

**On this console (no mesh hardware you can reach)** it becomes compute:
```
task compute     1 workgroup a guest workgroup → payload[task], list of started mesh slots, count
mesh compute     indirect by that count, 32 threads → vertices and primitives in workgroup memory,
                 then an epilogue takes room in the record buffer (atomic add of 3 × primitives) and writes one record a corner
draw             vkCmdDrawIndirect(count = records) with a vertex shader: gl_Position = records[gl_VertexIndex] …
```
Sizes that were too small once and showed it: 1,024 slots (grass lost 13 of 14 meshlets) → 65,535; 64 MB of records → 96 MB (colour pass left out blades the depth pass had drawn: white grass). A record is 7 words for depth, 22 to 31 for colour. Indexed output with the primitive's own index list saves a third of the records where vertices are shared.

**Culling in the task stage** reads a depth pyramid of the last frame and matrices through pointers inside small storage buffers. If a pointer cannot be followed it reads 0, and everything is culled: no picture and no error.

---

<!-- file: reference/radv-gfx1013.md -->
# RADV on GFX10.1.3: what the driver does with what you give it

Mesa's Vulkan driver, built for the console as a static archive with a small platform layer (memory, submission, flip). Upstream knows the family as `gfx1013`: RDNA1 with ray tracing instructions. Mesa's names are used below, so that you can search for them. Read together with chapter 6 and chapter 2.

## 1. Identity trouble

Some builds describe the GPU to the driver as GFX10.3 with 10.1.3's traits. RADV then switches on two paths this hardware hangs on:

| Path | What you see | Off with |
|---|---|---|
| **NGG** (vertex work through primitive shaders) | GPU hang on ordinary lit draws, a different program each time, at the first try or the fifth. Status registers: GE, PA, SC, DB, CB busy, texture units idle | `RADV_DEBUG=nongg`, set before the driver is initialised. The flag is part of the pipeline cache key: everything compiles once more |
| **Native task/mesh** | hang at the first 3D frame | do not use `VK_EXT_mesh_shader`; run them as compute |

Not available or not usable: DCC for colour targets, VRS, sampler feedback, sparse residency for images worth using, `VK_FORMAT_D24*`, ASTC, `shaderIntegerDotProduct` acceleration, required subgroup size for graphics stages. Available: Vulkan 1.3 dynamic rendering, synchronization2, extended dynamic state 1-3, push descriptors, `VK_EXT_external_memory_host`, `bufferDeviceAddress`, 16-bit storage and floats, subgroup operations (32 and 64 lanes), `VK_EXT_custom_border_color`, `VK_EXT_depth_clip_control`, `VK_EXT_shader_module_identifier`, `VK_EXT_graphics_pipeline_library`, `VK_EXT_conditional_rendering`, `VK_EXT_index_type_uint8`, `VK_AMD_buffer_marker`.

## 2. Barriers

`vkCmdPipelineBarrier2` → `radv_src_access_flush` + `radv_dst_access_flush` → flush bits, collected until the next draw or dispatch → `RELEASE_MEM` / `ACQUIRE_MEM` packets with `GCR_CNTL`.

| Source access | Bits it sets | Needed here? |
|---|---|---|
| `SHADER_WRITE`, `SHADER_STORAGE_WRITE` | with no image named: **`INV_L2`** (it could be about an image whose back end bypasses L2) | waits only |
| `COLOR_ATTACHMENT_WRITE` | `FLUSH_AND_INV_CB`, metadata; no image named: `INV_L2` as well | the first |
| `DEPTH_STENCIL_ATTACHMENT_WRITE` | `FLUSH_AND_INV_DB`, metadata; the same | the first |
| `TRANSFER_WRITE` | CB/DB + `INV_L2` | once behind a group of copies |
| `MEMORY_WRITE` | everything above | never use it |

| Destination access | Bits |
|---|---|
| `SHADER_READ`, sampled or storage | `INV_VCACHE` (L0 vector, GL1), scalar cache for uniforms; L2 only if some render backend wrote around it |
| `UNIFORM_READ` | `INV_SCACHE` |
| `INDEX_READ`, `VERTEX_ATTRIBUTE_READ` | the first nothing, the second vector cache |
| `INDIRECT_COMMAND_READ` | `PFP_SYNC_ME`-like wait: the front end reads ahead |
| `COLOR/DEPTH_…_READ` | `FLUSH_AND_INV_CB` / `_DB`: the way to get those flushes *without* L2 |
| `MEMORY_READ`, `MEMORY_WRITE` | vector and scalar caches, CB and DB |

**Coherence on this chip:** colour and depth caches write through L2 (16 slices for 16 backends, no exception for single-sampled images). So `INV_L2` = write back and drop 4 MB is never needed between GPU stages. With 380 to 640 guest barriers a frame, each of which became one, shaders, descriptors, vertices and textures came from memory again 380 to 640 times.

**Rule used:** keep the stages, drop the source access, ask for the CB/DB flush from the destination's side:
```c
struct Since { bool cp_memory, targets; };                    /* recorded into this command buffer since its last whole barrier; both true at its start */
void lean(VkMemoryBarrier2 *b, const Since *s) {
    const VkAccessFlags2 gpu = SHADER_WRITE | SHADER_STORAGE_WRITE | COLOR_ATTACHMENT_WRITE | DEPTH_STENCIL_ATTACHMENT_WRITE | MEMORY_WRITE | MEMORY_READ | SHADER_READ;
    if (!b->srcAccessMask || s->cp_memory || towards_host(b) || (b->srcAccessMask & ~gpu)) return;        /* copies, fills, updates, markers, the CPU: as it was */
    if (s->targets) {
        if (b->srcAccessMask & (COLOR_ATTACHMENT_WRITE | MEMORY_WRITE))         b->dstAccessMask |= COLOR_ATTACHMENT_READ;
        if (b->srcAccessMask & (DEPTH_STENCIL_ATTACHMENT_WRITE | MEMORY_WRITE)) b->dstAccessMask |= DEPTH_STENCIL_ATTACHMENT_READ;
    } else if (b->dstAccessMask & MEMORY_READ)                                                             /* nothing drawn since: leave CB and DB alone */
        b->dstAccessMask = (b->dstAccessMask & ~MEMORY_READ) | INDIRECT_COMMAND_READ | INDEX_READ | VERTEX_ATTRIBUTE_READ | UNIFORM_READ | SHADER_READ | TRANSFER_READ;
    b->srcAccessMask = 0;
}
```
You get the same waits, the same CB/DB flush, the same L0/GL1 invalidation, and L2 stays. An image barrier that changes a layout may make the driver clear or expand metadata: set `targets` after it. By the specification a write must be named in the source access: this is knowledge about one driver and one chip, not portable Vulkan. Behind a check, off on other GPUs. Keep the full one for: first barrier of a command buffer, first after a copy, fill, update or marker (the command processor writes beside L2), everything towards the host, end of each recording and submission. And with nothing drawn, cleared or copied since the last barrier, leave CB and DB alone as well (compute after compute).

Stage masks matter, too: `ALL_COMMANDS` waits for pixels (`PS_PARTIAL_FLUSH`) and compute (`CS_PARTIAL_FLUSH`). Compute → compute needs only the second.

## 3. Submission

```
vkQueueSubmit2                                    under a lock of the queue
  → builds an indirect buffer chain, and a small buffer with the "done" packet
  → sceAgcDriverSubmitDcb(description)            hands it to the kernel driver:   µs … ms
  → wakes the kick thread
kick thread: sceAgcSuspendPoint()                 now the console really starts it: 1.1 to 1.3 ms in heavy scenes, 9 a frame
```
- Without the suspend point the work waits for up to a refresh. If the kick thread does not get a core, the GPU idles *with work in hand*. Give it the submit thread's priority and more than one core. Measure its lateness: time from the submit call to its suspend call.
- If it turns out to spin while it waits (compare its CPU time with the wall time), take the priority away again.
- `vkQueueSubmit2` blocks 3 to 10 ms while the GPU is still busy with earlier work and the queue's ring is full: a thread of its own.
- One semaphore type: timeline. Waiting for one another thread has counted but not submitted yet blocks a single queue for good.

**The progress word.** The GPU writes the low 32 bits of the finished submission's number. The driver widens it:
```c
done = submitted - (uint32_t)((uint32_t)submitted - word);         /* right only if `submitted` was read AFTER `word` */
```
Read in the other order, a thread that loses its core in between sees a word *newer* than the number: the difference wraps, `done` ≈ 2⁶⁴, the driver keeps the maximum, and from then on every fence signals at once. Nothing fails for a while: then memory is reused while the GPU reads it. After minutes: parts of a frame missing, flat bright ground, the picture jumping back, "Unmapped page access". `examples/progress_counter/`.

**Waiting.** The driver spins 1.5 ms, then sleeps 1 ms between looks: a game thread that waits for a fence each frame gets up to 1 ms late, and the frame falls in step with that delay. Make the sleep 20 to 100 µs.

## 4. Memory

- Everything is one physical pool; `DEVICE_LOCAL` and `HOST_VISIBLE` differ in the caching type only. Read a write-combined mapping with the CPU: 100 times slower than cached.
- **Import** (`VK_EXT_external_memory_host`) sets page rights for the whole range, 0.09 ms/MB: 22 ms for one large pool. Map the title's memory with GPU rights from the start (`0x33`) and make the call do nothing.
- Shader code, descriptor pools and the ring live in one 4 GB window (32-bit pointers, `address >> 32` constant). It can run full: watch its use.
- `vkFreeMemory` returns the memory at once. The front end may still prefetch the end of the buffer whose "done" packet it just executed: *GPU Protection fault … client: CPF … Unmapped page access*. Hold freed blocks of up to 1 MB for 20 ms, up to 32 MB in all.
- A failed allocation is not always reported: an image without memory behind it faults on the GPU later. Check the free memory before large allocations.
- Descriptor pools: `maxSets` × bytes up front, 8,192 sets ≈ 4 MB. Allocate from a worker, keep them.

## 5. Pipelines

| | |
|---|---|
| Compile time (ACO) | tens of ms usual, up to 14 s for a mesh program with 80,000 phis |
| Creation when the cache has it | 0.5 to 3 ms: too much for the replay thread in numbers, fine for a wait of one or two |
| Heap after a compile in play | 0.6 to 2 MB stays with the allocator. Read from a cache: ~160 KB |
| `VkPipelineCache` with 38,000 pipelines | 454 MB if loaded whole. Keep packs for each program, read on demand |
| Cache validity | driver build + device + debug flags. Put them into the file's header and refuse others |
| Libraries | `VK_EXT_graphics_pipeline_library`: vertex input, pre-raster, fragment, output halves shared between pipelines; link fast for the first use, optimised on a worker |
| Module identifiers | a pipeline found in the cache by identifier needs no SPIR-V in memory: 300 MB of code stay on disk |
| Disk cache of Mesa | off while preparing: it doubles the writing |

`VK_KHR_pipeline_executable_properties` gives, for each stage: instructions, code size, SGPRs, VGPRs, spills, scratch, subgroup size, LDS. Sort by draws × instructions. Limits to keep in mind: code over 32 KB does not fit the instruction cache (shared by a WGP); a SIMD has 1,024 vector registers a lane in wave32 and room for 20 waves, so above ~48 a program fewer waves run; any spilled VGPR in a hot program is worth a look.

**What ACO makes of common SPIR-V**
- `FNegate`, `FAbs`, clamp to 0..1: free operand modifiers. An integer XOR on the sign bit: an instruction and often a copy.
- A 64-bit pointer load: `global_load` with a 12-bit offset. Keep the base in one place and constants in the offset.
- Uniform control flow → scalar unit. Values it cannot prove uniform go to VGPRs: use subgroup-uniform descriptors, `NonUniform` only where needed (a waterfall loop costs one pass a distinct handle).
- `OpImageSampleImplicitLod` in fragment: whole-quad mode. `Discard` in the middle keeps helpers alive.
- Large private arrays indexed by a variable become scratch memory or long select chains: put them into workgroup memory (ASTC decoder: 5.3 × faster).
- Wave32 for compute with a guest's 32-lane warp. The driver picks 64 for fragment programs: good for bandwidth, wrong for guest warp operations unless you mask.

## 6. Dispatch and draw costs, as seen by the GPU

Orders of magnitude, to know where to look. Measure your own.

| | |
|---|---|
| Indirect draw behind its own compute and barriers | ~60 µs each; batched by 16: a few µs |
| Pass cut in two (end, barrier, begin, same targets) | tens of µs: 115 needless ones a frame were worth over a millisecond. HTILE stays valid with load and store |
| Compute with one invocation a tile of 8 × 8 that loops over its pixels | misses L2 on nearly every read. One invocation a pixel + LDS: 4 to 15 × faster |
| `vkCmdFillBuffer`, `vkCmdCopyBuffer` | command processor DMA under 4 KB, a compute dispatch above, each with its barrier. Batch regions into one call |
| Clear | HTILE fast clear for depth: cheap at 0 and 1. Colour: written out |

## 7. Changing the prebuilt archive

At the link, `--wrap=symbol` sends every *undefined* reference to `symbol` to your `__wrap_symbol`, and `__real_symbol` is the original. Calls inside the same object file are already resolved and are not caught: look at the disassembly.

| Wrap | For |
|---|---|
| the queue's poll and wait | the progress word, shorter sleeps |
| submit and suspend point | lateness of the kick thread, its priority |
| memory grant | nothing to do for memory mapped with GPU rights |
| memory free | the 20 ms delay |
| heap map and unmap of the platform layer | 2 MB lines for the C heap's segments: 171 → 146 ns a miss |
| `timespec_get`, `steady_clock::now` | the time stamp counter instead of a system call (0.8 µs, 200 a frame) |
| `pthread_create`, `…_join`, `…_detach` | names, stacks, affinity of the driver's threads |
| `fclose`, `fflush` | writing files is slow: not under the driver's locks |
| video-out open, attribute, register | HDR10, chapter 8 |
| submit, a second time | packets of your own in the middle of a frame: section 8 |

## 8. Packets of your own in the middle of a frame

Vulkan has no call for raw packets, and a submission of their own would cut the frame in two. Without touching the driver:

1. **Reserve.** At the place, record a run of `vkCmdUpdateBuffer`, 1,020 bytes each, into a scratch buffer that nobody reads. An update under 1,024 bytes goes into the command stream as it is: one `WRITE_DATA` packet of 4 + 255 words, the next one behind it. Barriers before and after, as for a compute pass.
2. **Mark.** Fill each with a pattern, the frame's number and its own.
3. **Replace.** Wrap `sceAgcDriverSubmitDcb` and look through the words before they go out. The run (8 updates or more) holds little but the pattern: a look every 1,500 words finds it. Check that every update is there and in order (the driver may pad between packets), copy your packets over them, and fill the rest with one `NOP` of that length. Flush those cache lines.
4. **Count what was missed.** Then the updates write where nobody reads, and the frame keeps its old picture: nothing hangs.

- Look only while a frame waits for its place: one atomic counter.
- The driver goes on believing in its own registers. `COMPUTE_START_X…Z` and `COMPUTE_RESOURCE_LIMITS` to 0 before your packets; `COMPUTE_PGM_HI` back to the driver's value behind them (0 here: it writes it once a submission). The next pass should bind another pipeline, so that the rest is set again.
- Time: a `RELEASE_MEM` with the GPU's clock (100 MHz) before and after.
- Packets from somebody else's library: let through only what you understand. Registers, dispatches, signals into its own memory, and waits that an earlier signal in the same words ends. Anything else: leave the frame out. A wait that nothing ends hangs the GPU, and that can take the console's interface along.

Used for chapter 11.6: more than 7,000 frames in one run, none lost.

---

<!-- file: reference/sdk-surface.md -->
# The guest SDK: what to answer, family by family

Family names are the SDK's own namespaces, without the vendor's. "Functions" is how many the reference port answers natively in each. Everything else of the SDK (containers, formatting, math, parts of the C++ library) runs lifted. Read together with chapter 5.

## 1. Families

| Family | Functions | What it is | First needed for |
|---|---|---|---|
| `os` | 131 | threads, mutexes, condition variables, events, semaphores, queues, multi-wait, timers, memory, ticks, TLS slots, fibers | the first instruction of `main` |
| `fs` | 32 | mounts, files, directories, save data, cache storage | first loading screen |
| `vi`, `gs`, `syncpt` | 30 | display, layer, vsync event, native sync objects | first frame |
| graphics API | ~430 | gga-to-vulkan.md | first frame |
| `hid` | 32 | controllers, six-axis, touch, vibration | title screen |
| `audio` | 128 | graph renderer, input streams | sound; some titles wait for its event at start |
| `codec` | 55 | Opus, video decoders | movies, streamed music |
| `oe` | 27 | operation mode, focus messages, language, performance mode, exit handling | start-up: a title waits for its first messages |
| `account` | 12 | user list, open, nickname, network flags | save data |
| `time` | 14 | clocks, calendar | saves, day/night of some titles |
| `pl`, `ngc`, `err`, `web`, applets | ~10 | shared fonts, word filter, error dialogs, software keyboard | answer "cancelled", or a small one of your own |
| `prepo`, `socket`, `nifm`, `nsd`, `ec`, `bcat`, `friends` | ~15 | telemetry, network | "not available": the code each function documents, never 0 with an empty result |
| `diag` | 3 | abort, log, backtrace | first bug |
| C library | ~40 | `malloc` family stays the title's; `memcpy`, `strlen` hooks; `setjmp`, `abort`, `pthread` shims | |

## 2. Result codes

`uint32_t result = module | description << 9`, 0 is success. `fs` is module 2: "path not found" is `2 | 1 << 9`. Titles branch on single values: a wrong error makes them give up where the right one makes them create the file.

## 3. Rules that hold everywhere

- **Every function that touches a type, or none.** Look for variants: `Try…`, `Timed…`, `…WithoutInvocationFrame`, `…ForDebug`, `detail::…`. New SDK versions add them.
- **Static initialisers exist:** objects may be used without `Initialize…`, zero-filled or with constants in them. Create the host object at first use.
- **Structs are copied, zeroed and freed without notice.** Key on the address, check, renumber.
- **Outputs before the return value:** write out-parameters only on success, unless the function says otherwise.
- Do not guess sizes: compile the title's use of them from the lifted code (`sizeof` shows up as the stack space and the argument of `memset`).

## 4. `os`

| Part | Points |
|---|---|
| Threads | `CreateThread(type, fn, arg, stack, size, priority[, core])`. Not running until `StartThread`. `GetCurrentThread` returns the guest's own struct: keep it at **thread region + 0x1F8**, where inlined code reads it. The owner handle inlined lock checks read is at **+0x110** (older SDKs: struct + 0x1B0). Left 0, every free lock looks held by the caller, and the first allocation aborts |
| TLS | `TPIDR_EL0` points into the middle of a 4 KB block. The first `thread_local` of the main module is at TP + 0x10 + alignment. Several modules: DTV through the SDK's `__tls_get_addr`; run the SDK's thread-start hook, or all threads share one set |
| Stack | guest SP = top of the title's stack, 16-byte aligned. `GetCurrentStackInfo` must answer it |
| Mutex | always allow recursion. `IsMutexLockedByCurrentThread` is used in asserts |
| Condition variable | `TimedWait` with 0 or negative time: check and return, still unlocks once |
| Event | manual or automatic clear at `Initialize`. `SignalEvent` on a signalled automatic event is lost, as on the console |
| Light event | the same semantics, but an inline fast path may read the struct's counter: keep it lifted, or own the word |
| Multi-wait | holders can belong to events, semaphores, queues, threads, sync points and vsync. `WaitAny` returns the **first linked** signalled holder and does not clear automatic events for you |
| Message queue | storage is the title's array: write into it, titles peek |
| Ticks | `GetSystemTick` 31.25 MHz; `ConvertToTimeSpan` in the SDK uses the frequency function: answer both |
| Memory | `SetMemoryHeapSize`, `AllocateMemoryBlock` (2 MB units), `AllocateAddressRegion`, `MapMemory`, `QueryMemoryInfo`: totals must look like the original's |
| Fibers | host `ucontext`-like switch: save `x19-x30`, SP, `d8-d15`, FPCR → MXCSR, TLS stays the thread's |

## 5. `fs`

- Mount points: package data (read only), save data by user, cache storage by index, temporary storage. `Mount` creates nothing.
- `ReadFile(handle, offset, buffer, size)` in parallel from many threads: positioned reads, no lock.
- `OpenFile` for writing without the append flag must refuse to grow: error, not growth. `SetFileSize` allocates.
- **Commit** makes writes to save data real. Before it a crash loses all of them together, never half.
- Directory listings: order as the package's, not the host's.
- `SetPriorityOnCurrentThread`: map to the queue of your reader threads, background loads otherwise delay streaming.

## 6. `vi`, frame pacing

- One display, one layer, one native window handle. `GetDisplayVsyncEvent`: an automatic event signalled at each refresh of the *real* screen.
- Say no to variable refresh and to the title's own HDR until both work: titles choose other render paths by it.
- Swap interval 1 at 60, 2 at 30. The wait is in `AcquireTexture` + its sync, not in `Present`.

## 7. `hid`

- One style (the full controller) on player 1 and in "handheld", nothing else connected. `GetNpadStates` returns the last *n* samples with a counter that goes up by one each: titles take differences of it to find new ones.
- Buttons as 64-bit mask; sticks −32,767 … 32,767 with y up; stick directions also as buttons.
- Six-axis: acceleration in g, angular velocity in **turns a second**, direction matrix. The sensor on this console gives rad/s in another handedness.
- Vibration devices: two (left, right). `SendVibrationValues` every 5 ms from a thread of its own: never block it.

## 8. `audio`

- Work buffer sizes are asked first: answer the original's formula, not less.
- `RequestUpdate` publishes the graph: copy the parameters that changed, under a short lock. `GetReleasedWaveBuffer` returns the title's own pointers, in order. A buffer that is never released stops music for ever.
- The renderer's system event fires every 5 ms (240 samples at 48 kHz). Title code waits on it: it is a clock.
- Volumes go over 1.0: limit at the end, not in the voices.
- Depop: when a voice stops, ramp its last sample down over some ms.

## 9. `codec`

- Decoder "work buffers" of many MB: accept, do not touch.
- Video: `Submit` returns at once, `Acquire` gives the next picture with its time stamp in *display* order. Colour: NV12 or RGBA, BT.709 limited, unless the stream says otherwise.
- Opus packets have an 8-byte header (size, final range, big endian).

## 10. `oe` and start-up

A minimal conversation that gets most titles to their first frame: `Initialize` → focus state "in focus", operation mode "docked" (1080p and more) or "handheld", performance mode "boost", no pending exit → notification queue: empty → `account`: one user, opened → `fs`: package mounted, save data exists or can be created → `vi` and graphics.
