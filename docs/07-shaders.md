# 7. Shaders and pipelines

Formats, banks and the instruction table are in [reference/guest-shaders.md](../reference/guest-shaders.md), the driver's side in [reference/radv-gfx1013.md](../reference/radv-gfx1013.md). This chapter is about building the machine around them.

## 7.1 From guest binary to GPU code

```
control section + code area
  │ decode 128-bit words, walk branches, find the end
  ▼
control flow graph → structured (dominators; loops with one exit variable; EXIT, KIL as edges)
  │ SSA, one IR for all stages
  ▼
passes: constant propagation → global memory (7.2) → texture handles (7.3) → 64-bit integers to pairs where needed
        → half floats → dead code → info (what the stage reads and writes)
  ▼
SPIR-V, with a fixed binding order over all stages: uniform buffers, storage buffers, texel buffers, images, textures
  │ lean pass over the finished words (7.6)
  ▼
driver (ACO) → pipeline
```
Use an existing GPL recompiler for the older GPUs of the family and lower the new instruction set to its input language: the operations are nearly the same, the encoding is not. Uniform registers become a reserved block of ordinary ones, uniform predicates bits of one more. That is a few thousand lines instead of a compiler.

**The environment.** The translator asks questions whose answers are not in the code: value of a constant word (to fold a handle or a branch), type of the texture behind a handle, size of a buffer, format of a vertex attribute, types of colour outputs. *Record every question with its answer.* The program's cache key is `hash(code) + answers`; a second environment gives a second variant. An answer you forgot to record is a program that is right until the first restart.

## 7.2 Memory accesses

| Address comes from | Becomes | Test |
|---|---|---|
| c0's storage table | storage buffer load with offset | bounds by the size word, if the title relies on it |
| a pointer read from memory | page table + buffer reference | none: unmapped pages lead to zeros |
| constants of a uniform buffer beyond its size | 0 | robust buffer access does it (`VK_EXT_robustness2` semantics) |

```glsl
layout(buffer_reference, std430, buffer_reference_align = 4) readonly buffer Words { uint w[]; };
layout(push_constant) uniform P { uvec2 pages; };                        /* device address of the table */
uint load32(uvec2 a) {                                                    /* a: 64-bit guest address */
    uint i = page_index(a);                                               /* windows by the high word, miss → 0 */
    uvec2 base = Entries(pages).e[i];                                     /* device address of the 64 KB page */
    return Words(base + (a.x & 0xFFFFu)).w[0];
}
```
Two dependent loads instead of one. Keep the entry in a register across loads of the same page: programs read structures. Count the pools outside the windows and log each one.

## 7.3 Handles

A handle is `texture | sampler << 20` from c2, from the title's own uniform data, or computed (`handle = table[i] + slot`). Emit a small postfix program for each descriptor (`push cbuf(b, o); push const; add; and …`) and let the renderer evaluate it at the draw with the bound state. Handles that vary by pixel need descriptor indexing over the whole pool: rare, and slow through a waterfall loop.

The *type* of the texture (2D, array, cube, shadow, multisample) decides the SPIR-V. If the title binds another type later, translate another variant: log it, it is a common reason for black.

## 7.4 What is kept between runs

| File | Key | Contents | Dies with |
|---|---|---|---|
| program cache | FNV-1a 64 of control + code, then answers | SPIR-V, binding info, questions and answers | the **translator stamp** |
| pipeline notes | program key + state record | hashes and state only: 552 bytes a graphics pipeline (formats, blend, masks, topology, vertex layout, samples, dynamic flags) | nothing: independent of the build |
| pack a program | program key | the driver's pipelines | driver build, stamp |
| identifiers | program key | `VK_EXT_shader_module_identifier`: a cached pipeline is made without its SPIR-V | driver's identifier algorithm |

**The stamp** is a hash over every source that can change a translation. If it changes, the first start takes 75 to 90 minutes again. So: those sources live in folders of their own, frozen; the stamp is pinned in a file and checked by the build (`tools/build/stamp.py`); improvements go into the *lean pass* behind the cache, with its own version number, so that only pipelines whose code really changes are built again.

File rules: positioned reads, an index at the end, CRC a record, written by one thread through a temporary name. 117,000 seeks made a start take 24 s, positioned reads in file order 13.

## 7.5 Nothing compiles during play

1. **Census:** walk the title's archives, find all control sections by their magic, pair stages by the title's own program tables. 5,000 to 40,000 programs.
2. **States:** a program alone is no pipeline. Note every pipeline drawn (record above), merge notes of many sessions into one list.
3. **Prepare** at the first start: translate with 12 workers, build pipelines, write packs in 8 MB blocks (single small writes held it at 4 programs a second; then 120 to 200). Mesa's own disk cache off. Then *end the process*: the C heap keeps gigabytes of the compiler's garbage in its pages.
4. **At run time a program is a unit** with states `created → loading → ready → released`. The title creates programs seconds before it draws with them: that is the moment to queue the load. First draw of a unit still loading: move it to the front, wait up to 6 ms. Not known at all: compile on a worker.
5. Meanwhile: leave the draw out if its target keeps last frame's picture, *wait* for skinned characters (they flash) and for full-screen passes (they turn the frame black).
6. Release by count: only units whose programs the title has freed, oldest first, above a threshold. Never one that was loaded and not drawn yet.

## 7.6 Making programs lean

Rewrite the finished SPIR-V word by word (`examples/spirv_pass/` is the frame for it: parse once, collect definitions, uses and decorations, replace). What was worth it:

| Rule | Effect |
|---|---|
| pointer load tests 2-70 buffers, then the page table → page table alone | a vertex program 45,806 → 2,976 instructions. It had been 218 KB of code for an instruction cache of 32, and 0.2 ms for a draw of a few triangles. ~2,700 programs had such a stage |
| address is one buffer's own base plus an offset → read that buffer directly | light loops: five searches a light gone |
| sign flip and absolute value by integer operations → `OpFNegate`, `FAbs` | 200 to 350 a lit pixel program |
| `attribute · (1/w) · w` → attribute | three instructions and a dependency |
| constant loop with ≤ 8 rounds that indexes arrays → unrolled | no scratch array |

Rules of the game: touch **no arithmetic of a vertex stage** (a scene drawn twice must meet itself to the bit); if a form is not recognised exactly, leave the module as it is; `spirv-val` in tests; run old and new on random inputs in software Vulkan and compare bits.

Find candidates: `tools/shader/spv_stats.py` for size and loads by kind; the driver's executable statistics × draws a frame; then GPU timestamps by program.

## 7.7 Debugging a wrong program

1. Which draw? Skip draws by program hash until the fault disappears (binary search over a list in the settings file).
2. Which stage? Replace the fragment stage by a constant colour: shape right → the fragment stage is wrong.
3. Which value? Write an intermediate value as colour: build switch "output SSA id N".
4. Compare with an interpreter: evaluate the *guest* instructions for one invocation on the CPU with captured banks, and the SPIR-V in software Vulkan. First differing register = the instruction.
5. Typical results are in chapter 14.

| Picture | Look at |
|---|---|
| black, only in shade | pointer load outside the windows; shadow map bound late (a missing one must read 1.0) |
| white or see-through | pipeline left out; NaN in a target |
| noise that moves | registers of an output that is never written; uninitialised payload |
| facets flicker between two passes | positions differ in the last bit: contraction, or another order of operations |
| wrong only on this GPU | subgroup of 64 in a fragment stage; `min(NaN, x)`; implicit derivatives in a loop |
| right after a restart, wrong before | an unrecorded question (7.1) |
