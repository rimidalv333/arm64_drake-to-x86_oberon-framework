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

Track two bits a command buffer: *memory written by CP*, *targets written*. That trimmed 345 full barriers a frame. A source access of 0 behind a write is outside the Vulkan specification: it is right for this driver on this chip. Keep it behind a check of both, and off under validation. Details: [reference/radv-gfx1013.md](../reference/radv-gfx1013.md) section 2.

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
