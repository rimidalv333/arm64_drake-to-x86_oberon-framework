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
