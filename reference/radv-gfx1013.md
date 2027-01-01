# RADV on GFX10.1.3: what the driver does with what you give it

Mesa's Vulkan driver, built for the console as a static archive with a small platform layer (memory, submission, flip). Upstream knows the family as `gfx1013`: RDNA1 with ray tracing instructions. Mesa's names are used below, so that you can search for them. Read together with [chapter 6](../docs/06-replay.md) and [chapter 2](../docs/02-oberon.md).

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
