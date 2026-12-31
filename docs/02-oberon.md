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
