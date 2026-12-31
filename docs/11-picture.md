# 11. The picture: upscalers, textures, HDR, more frames

First exact, then beautiful: an upscaler hides faults you will meet again.

## 11.1 Replacing the guest's upscaler

The title renders at a lower size and enlarges with a network on matrix hardware (`HMMA` in a compute program, half floats, 16×16 blocks). This GPU has neither matrix units nor an INT8 dot product. Expanding the network's instructions with subgroup shuffles is exact and far too slow. Recognise the pass by its programs and put your own in its place.

| | Cost | Notes |
|---|---|---|
| FSR 3.1 | 1.1 to 1.2 ms at 1080p | the workhorse |
| FSR 4, small INT8 network | FSR 3.1 + ~5 ms at 1440p, up to 112 MB | replace each `OpSDot` with four multiplications and adds: bit-exact on hardware without the instruction. Unroll its loops over kernel taps in SPIR-V, or every index is a counter |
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
- FSR 4 costs by the *output's* pixels: 12.9 against 7.9 ms a frame at 1440p in the same place, so an estimated 11 ms more than FSR 3.1 at 4K. At 4K and 60 let FSR 3.1 draw.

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
