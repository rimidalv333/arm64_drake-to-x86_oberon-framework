# The guest graphics API, call by call, and its Vulkan side

Names are given without their prefix. The API is low level: state objects by value, explicit memory, no validation, no implicit synchronisation. Read together with [chapter 6](../docs/06-replay.md).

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
| `UpdateUniformBuffer` | address, bytes | ordered write: [chapter 6.4](../docs/06-replay.md) |
| `PushComputeConstants` | offset, bytes | the driver bank of the compute stage |
| `DrawArrays…`, `DrawElements…` | primitive, counts, bases | `vkCmdDraw(Indexed)`. Quads and polygons: index buffers |
| `Draw…Indirect`, `MultiDraw…IndirectCount` | argument address, count address, most, stride | `vkCmdDraw…IndirectCount`: argument layout is the same |
| `DrawMeshTasks`, `…Indirect`, `…IndirectCount` | count, first | compute, [guest-shaders.md](guest-shaders.md) section 7 |
| `DispatchCompute`, `…Indirect` | counts | `vkCmdDispatch` outside a pass |
| `Barrier` | bits: 0x01 order primitives, 0x02 order fragments, 0x04 the same for tiled, 0x08 order indirect data, 0x10 invalidate texture cache, 0x20 shader, 0x40 descriptors, 0x80 hierarchical depth | [radv-gfx1013.md](radv-gfx1013.md) section 2 |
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
| `SyncWait(timeout)` | chapter 6.2 and [9.4](../docs/09-native-60.md): what "done" must mean |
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
