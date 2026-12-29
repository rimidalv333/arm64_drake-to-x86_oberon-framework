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
