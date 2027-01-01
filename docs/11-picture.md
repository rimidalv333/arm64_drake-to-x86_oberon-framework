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
| it writes its commands into a command buffer of Sony's form, ~3,700 words a frame | let it write into that buffer, then put them into the frame: [radv-gfx1013](../reference/radv-gfx1013.md) section 8 |
| its signals must be set back at the start of each frame, by a fill from the graphics library | let that run if the GPU may read its program; else a `DMA_DATA` from words among the commands. Left out, its waits are over before the work is done |
| the GPU may not read the library's programs where the loader put them | ask `sceKernelQueryMemoryProtection`, add the right, or copy the segment |

- **Inputs** are those of FSR, with the same signs: linear colour, depth with a flag for reversed Z, motion in drawn pixels towards the frame before, jitter. There is no reactive mask. Pictures go in as the GPU's own 8-word descriptors: the driver's `GetDescriptorEXT` writes them.
- **Stand-in:** until the library is loaded, without room for its memory (its size + 512 MB free), and after three failed frames, the other upscaler draws. Load it on a thread of its own.
- **Not known yet:** its picture beside FSR 4's on a 4K screen, other builds of the file, other system software, made frames and HDR behind it.

Working code: `host/ps5/qssr.c` and `gpu/vk/vk_qssr.cpp` of [longshot-oberon](https://github.com/rimidalv333/longshot-oberon) (GPL-3.0). That the library runs on a base console, and what its functions take, was found by qssr-bridge and VI.QSSR ([credits](../CREDITS.md)).
