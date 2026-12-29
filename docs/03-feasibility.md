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
- **Imports by family**, against [reference/sdk-surface.md](../reference/sdk-surface.md): what an existing host layer has, what is missing. A page of names is a plan for chapter 5.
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
