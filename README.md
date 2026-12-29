# arm64_drake-to-x86_oberon-framework

Porting ARM64 titles of the NS2 generation (SoC "Drake") to **native x86-64 code on the base PS5 (SoC "Oberon")**: static recompilation AArch64 → C → Zen 2, the OS answered at SDK level, the graphics API recorded and replayed as Vulkan on GFX10.1.3. No interpreter, no JIT, no emulated GPU. Target: native 60 Hz, no generated frames.

Development only: chapters, reference tables, AI skills, tools and small tested code. It is not a library to link against: lifter, host layer and renderer come from the open project you build on ([references](docs/references.md)). The input is your own decrypted dump and a console that already runs homebrew. All *measured* numbers come from one finished port (open world, 1,500 to 4,600 draws a frame) on a base console.

## The target: Oberon, and what each limit does to a port

```
CCX0  4 MB L3    core 0 [cpu 0,1]   core 1 [2,3]     core 2 [4,5]     core 3 [6,7]       lifted title, host layer
CCX1  4 MB L3    core 4 [8,9]       core 5 [10,11]   core 6 [12|13]   core 7 [14,15]     13-15 belong to the system
                 recorder, submit   replay, alone    driver's kick, memory guard

GPU   2 shader engines × 2 arrays, 18 of 20 WGPs     WGP = 2 CUs = 4 × SIMD32, 128 KB LDS, 32 KB I-cache, 16 KB K-cache
      L0 16 KB a CU ─► GL1 128 KB an array ─► L2 4 MB, 16 slices ─► 256-bit GDDR6, 448 GB/s ◄─ CPU, 146 to 171 ns a miss
```

**CPU**

| | Value | Consequence |
|---|---|---|
| Cores | 8 × Zen 2, SMT2, 2 CCX of 4. 3.2 GHz measured. Title gets 13 logical CPUs, mask `0x1fff`: 0-7 on CCX0, 8-12 on CCX1 | guest threads on CCX0, replay and its recorder on neighbouring cores of CCX1 |
| L1 / L2 / L3 | 32 + 32 KB / 512 KB a core / **2 × 4 MB, not shared** | hot tables under 512 KB; the packet ring between two threads wraps at 256 KB |
| Memory latency | **146 ns** on 2 MB pages, 171 ns on small ones | no node-based maps, look-ahead prefetch, 2 MB lines for heaps |
| FPU | **cut down**: 2 arithmetic pipes + stores (desktop Zen 2: 4), 160 × 256-bit registers | a guest vector operation must be one or two host ones, never a loop over lanes |
| ISA | AVX2, FMA3, F16C, BMI2, `cmpxchg16b`. No AVX-512, no VNNI; `pext/pdep` microcoded | `-march=znver2`; `SDOT` is written out |
| Scheduler | strict priorities, 256 … 767, 700 default, FIFO among equals | a thread table on purpose; `nice` does nothing |
| System calls | `clock_gettime` 0.8 µs, `mprotect` 26-43 µs, file write up to 60 ms | clock from the TSC, no page protection on hot paths, one writer thread |

**GPU**

| | Value | Consequence |
|---|---|---|
| Family | GC 10.1.3, LLVM `gfx1013`, Mesa `GFX1013`: RDNA 1 shader core + ray tracing instructions | the driver takes it for GFX10.3: **NGG and native mesh paths hang**, `RADV_DEBUG=nongg`, task/mesh programs run as compute |
| Shader array | 2 SE × 2 SA, 18 WGPs = 36 CUs, 2,304 ALUs, 2.23 GHz, 10.28 TFLOPS. Wave32 / wave64 | guest warps are 32 lanes: pinned for compute, masked elsewhere |
| Caches | 32 KB instructions + 16 KB scalar a WGP, 16 KB L0 a CU, 128 KB GL1 an array, **4 MB L2** in 16 slices | translated programs over 32 KB of code stream from L2: a lean pass over the SPIR-V |
| Back end | 64 ROPs in 16 RBs, coherent through L2. HTILE yes, DCC no | barriers without source access: 345 L2 flushes a frame less |
| Formats | BC1-7. **No ASTC, no 24-bit depth** | ASTC → BC transcoder on the GPU |
| Missing | mesh stages, VRS, INT8 dot product, matrix units, required wave size for graphics | stand-ins in chapters 6, 7, 11 |

**Memory and output:** 16 GB GDDR6, 256 bit, 448 GB/s, one pool; **12,016 MiB** direct memory for the title, zero-filled program data at most ~188 MB. Screen 59.94 Hz, 8-bit SDR or 10-bit PQ from the same buffers.

Full tables with cycle and byte counts: [docs/02-oberon.md](docs/02-oberon.md). Driver behaviour: [reference/radv-gfx1013.md](reference/radv-gfx1013.md).

## The source: Drake

Drake (T239): 8 × Cortex-A78C (6 for the title, 998 MHz docked, ARMv8.2-A + LSE, RCpc, PAuth, DotProd), 4 MB L3; Ampere GPU, 1,536 ALUs at 1,007 MHz, 3.07 TFLOPS, mesh shaders, ASTC, tensor cores; 12 GB with 9 for the title, 102 GB/s. Paper ratio to Oberon: CPU 3.5 ×, GPU 3.3 ×, bandwidth 4.4 ×, **memory latency 1 ×**. The CPU's surplus is eaten by lifted code (1.5 to 3 times the instructions), by the replay, and by latency. That is what this framework is about. [docs/01-guest.md](docs/01-guest.md)

## How it works

```
AOT, on a PC
  modules ─► image, FDE table ─► functions, jump tables ─► C, 1.4 GB ─► clang -march=znver2 ─┐
  imports ─► 536 host functions + stubs ─────────────────────────────────────────────────────┤► lld ─► eboot.bin
  archives ─► shader census ─► translated + compiled at the console's first start            │
                                                    renderer (ThinLTO, PGO) + RADV archive ──┘
On the console
  CCX0 0x00ff                      CCX1 0x0c00               CCX1 0x0300                     GPU
  lifted title + host layer ─ops─► replay: state, handles ─► recorder: vkCmd*, submit ─PM4─► gfx1013
       guest memory is imported (VK_EXT_external_memory_host), not copied        flip at 59.94 Hz
```

A frame at 60 Hz: the title simulates N while the replay works on N−1 and the GPU finishes N−2, in the order the original console guarantees.

| Budget at 16.7 ms | Start of the reference port | End |
|---|---|---|
| title's longest chain | 6 ms of work, 8 and more of waiting | 6 to 16 |
| replay, a draw | 8.4 µs | **4.4 µs**, 0.41 on the short way |
| GPU | 25 to 47 ms in the worst rooms | 12 to 14.5 |
| result at 1,000-3,300 / 3,300-4,600 draws | 36-42 fps / not reached | **60 / 58-60 fps** |

## The problems this pair of machines forces, and where they are solved

| Problem | Core of the solution | Where |
|---|---|---|
| 17.6 M guest instructions, correct and fast | FDE-bounded discovery, flags and registers as locals, native floats with one NaN test | [4](docs/04-lift.md), [a64-to-zen2](reference/a64-to-zen2.md) |
| which pages did the CPU write? | a release store after each marked store, 5 to 7 instructions | [4.4](docs/04-lift.md#44-write-marks), `examples/page_marks/` |
| ~900 locks an actor thread and frame | index in the guest struct, one cache line a mutex, kernel-like hand-over | [5](docs/05-host.md) |
| 4,600 draws on one core | memo tables, look-ahead, self-checking short way, packet ring in L3 | [6](docs/06-replay.md), [9.5](docs/09-native-60.md#95-stage-2-what-one-draw-costs) |
| shaders follow raw 64-bit pointers | a page table in a buffer: 45,806 → 2,976 instructions in one program | [7.2](docs/07-shaders.md#72-memory-accesses), `examples/guest_pointers/` |
| no mesh stages | task and mesh as compute, batches of 16, indirect draws | [6.6](docs/06-replay.md#66-task-and-mesh-stages-as-compute) |
| title, replay and GPU take turns | overlap in the console's own order, owed waits, learned pages | [9.4](docs/09-native-60.md#94-stage-1-let-the-game-and-the-replay-overlap) |
| driver flushes 4 MB L2 at 400 barriers | which flush bits a barrier really needs | [radv-gfx1013](reference/radv-gfx1013.md) |
| a fence count that breaks for ever | order of two reads | [radv-gfx1013](reference/radv-gfx1013.md), `examples/progress_counter/` |
| 9 GB title + renderer in 12 GB | 64 KB units, zero reclaim, cold store, reserve and parachute | [10](docs/10-memory.md) |

## Contents

| | |
|---|---|
| **docs/** | [0 Architecture](docs/00-architecture.md) · [1 Guest](docs/01-guest.md) · [2 Oberon](docs/02-oberon.md) · [3 Feasibility](docs/03-feasibility.md) · [4 Lift](docs/04-lift.md) · [5 Host layer](docs/05-host.md) · [6 Replay](docs/06-replay.md) · [7 Shaders](docs/07-shaders.md) · [8 Platform](docs/08-platform.md) · [9 Native 60](docs/09-native-60.md) · [10 Memory](docs/10-memory.md) · [11 Picture](docs/11-picture.md) · [12 Build](docs/12-build.md) · [13 Testing](docs/13-testing.md) · [14 Symptoms](docs/14-symptoms.md) · [15 Dead ends](docs/15-dead-ends.md) · [16 Step by step](docs/16-step-by-step.md) · [17 Checklists](docs/17-checklists.md) · [18 Glossary](docs/18-glossary.md) · [19 With an AI](docs/19-working-with-ai.md) · [References](docs/references.md) |
| **reference/** | [a64-to-zen2](reference/a64-to-zen2.md) instruction forms and their host code · [guest-shaders](reference/guest-shaders.md) package, banks, opcodes, mesh interface · [gga-to-vulkan](reference/gga-to-vulkan.md) objects, calls, state words, formats · [radv-gfx1013](reference/radv-gfx1013.md) barriers, submission, pipelines · [console-calls](reference/console-calls.md) signatures, constants, limits · [sdk-surface](reference/sdk-surface.md) OS families and their semantics |
| **examples/** | small tested code: [list](examples/README.md). `a64_forms` (59 forms against an emulator), `block_linear` (AVX2), `recorder_ring`, `page_marks`, `lift_diff`, `guest_pointers`, `spirv_pass`, `mesh_as_compute`, `progress_counter`, `memory_guard`, `sampler`, HDR10 output, TLS linker fragment … |
| **tools/** | Python: [list](tools/README.md). Module census, hot lists from samples, critical path by time slices, log summaries, SPIR-V cost, ELF limits, PGO carry-over, frame model |
| **skills/** | 16 procedures for assistants: `bring-up-lift`, `add-instruction`, `bring-up-host`, `implement-gga-call`, `debug-shader`, `fix-wrong-picture`, `hunt-crash`, `overlap-frames`, `speed-up-frame`, `profile-gpu`, `keep-memory-safe`, `read-run-log`, `make-safe-change`, `carry-profile`, `assess-title`, `write-handover` |
| **templates/**, **tests/** | plan, notes, settings file; `bash tests/run_all.sh` runs every tool and example |

## Entry points

- New title: [3 Feasibility](docs/03-feasibility.md), then [16 Step by step](docs/16-step-by-step.md).
- Runs, but wrong: [14 Symptoms](docs/14-symptoms.md). Runs, but not at 60: [9](docs/09-native-60.md), and [15 Dead ends](docs/15-dead-ends.md) before a clever idea.
- **With an AI:** point it at [AGENTS.md](AGENTS.md) (what to read for which task). Claude Code: `claude --plugin-dir /path/to/arm64_drake-to-x86_oberon-framework` loads the skills into your port's folder. A chat that only takes uploads: [FRAMEWORK.md](FRAMEWORK.md) is docs and reference in one file.

## Credit and license

If you use this framework, in whole or in part, it should be credited by name: `arm64_drake-to-x86_oberon-framework`.

Apache-2.0: [LICENSE](LICENSE), [NOTICE](NOTICE). What it stands on: [CREDITS.md](CREDITS.md).
