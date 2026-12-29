# Guest shaders: package, constant banks, instruction set, mesh interface

What a renderer has to know about the programs it gets. Bit numbers count from the least significant bit. Read together with [chapter 7](../docs/07-shaders.md).

## 1. The package of a stage

A program is up to six stages. For each the title passes two addresses: `data` (GPU address of the code area) and `control` (CPU address of the **control section**, 0xd8 bytes).

| Control section | Size | Meaning |
|---|---|---|
| +0x00 | u32 | magic `0x98761234` |
| +0x38 | u32 | length of header + instructions in the code area |
| +0x40, +0x44 | u32, u32 | start and end of the program's constants (bank c1) in the code area |
| +0x50 | u32 | compute: local memory of a warp (32 × +0x68) |
| +0x56 | u16 | stage: 0 vertex, 1 fragment, 2 geometry, 3 tessellation control, 4 tessellation evaluation, 5 compute, 6 task, 7 mesh |
| +0x58 | 3 × u32 | compute: workgroup size |
| +0x58, +0x5a | u16, u16 | task, mesh: threads a workgroup, payload bytes |
| +0x5f | u8 | mesh: output topology, 1 points, 3 triangles |
| +0x60, +0x62 | u16, u16 | mesh: most primitives, most vertices. **Not reliably in this order.** Size both arrays by the larger one, or models get holes |
| +0x64, +0x68 | u32, u32 | compute: shared memory of a workgroup, local memory of a thread (0 means none: a program that spills and reads 0 here has no array to spill into) |
| +0xa9 | u8 | compute: push constants, in words |
| +0xb1, +0xb2, +0xb3, +0xb6 | u8 each | compute: number of uniform buffer, storage buffer, texture and image slots |
| +0xba | u8 | compute: size of its c0 bank |

Code area: a graphics stage starts with a 128-byte header, then instructions of 16 bytes, then c1. Compute has no header. A stage that has a header and no code (`length ≤ 144`) is the per-primitive output map of a mesh program.

Identity of a program: 64-bit FNV-1a over control section, then code area. **Every cache is keyed by it.** Lay a program over the whole code area up to c1's end: titles reuse the memory of freed programs.

**Header, the parts that matter** (the same layout as on older GPUs of the family, public in the vendor's documentation): fragment: 2 bits a component of each input (unused, constant, perspective, screen-linear), 4 bits a colour target of written components, bits for sample mask and depth; `kills pixels`. Vertex-like stages: maps of read and written attributes. Geometry: output topology and most vertices. Local memory size in words 1 and 2.

## 2. Constant banks

| Bank | Holds |
|---|---|
| **c0** | driver bank: addresses of storage buffers, draw parameters |
| **c1** | constants the compiler took out of the code (from the code area) |
| **c2** | texture, sampler and image handles |
| **c3** … | the title's uniform buffers, slot 0 = c3, 14 a stage |
| c24 | read by some full-screen vertex programs and never bound: reads 0 |

**c0, graphics.** A storage buffer entry is 16 bytes: `{u32 address_lo, address_hi, size, 0}`, 16 entries a stage:

| Stage | Vertex | Tess. control | Tess. eval. | Geometry | Fragment | Task | Mesh |
|---|---|---|---|---|---|---|---|
| Table at | 0x110 | 0x210 | 0x310 | 0x410 | 0x510 | **0x670** | **0x770** |

Task and mesh do *not* continue the 0x100 steps (0x610, 0x710). With the wrong base each task program reads a null buffer, finds nothing to draw, and grass, fences and doors are simply missing. c0+0x610 of a vertex stage must read as the float 2047.9375.

**c0, compute** is packed by the counts in the control section:
```
0x00          3 × u32 workgroup counts, padding
0x10          push constants, rounded up to 16 bytes
then          16 bytes a uniform buffer slot   {lo, hi, size, 0}
then          16 bytes a storage buffer slot
then           8 bytes a texture handle
then           8 bytes an image handle
```
Translators written for the older GPU look for the storage table at 0x310: give them this layout.

**c2, graphics:** 8 bytes a slot, handle in the low word: combined textures from 0x20 (32 slots), images from 0x120, separate textures from 0x168 (128 slots), separate samplers from 0x568.

**Handle** (low 32 bits): bits 0-19 index into the texture pool, bits 20-31 index into the sampler pool. The first 256 entries of both pools belong to the driver. A handle stored in the title's own uniform buffers is normal ("bindless"): the translator must track `TEX`'s register back to the constant words and emit "read (bank, offset)" as a small **handle program**, which the renderer evaluates at each draw.

A driver bank word is nearly always a copy of one word of the bound state. Find out *which* once for each program (fill the state with markers, ask, compare), then copy directly: asking anew took most of a dispatch's 8 µs.

## 3. Instruction word

| Bits | Field |
|---|---|
| 0-8 | operation |
| 9-11 | operand form (arithmetic): 1 `Rb,Rc` · 2 `Rb,imm` as third · 3 `Rb,c[]` as third · 4 `imm32` as second · 5 `c[]` as second · 6 `UR` as second · 7 `UR` as third |
| 12-14, 15 | predicate P0-P6, 7 = always true; bit 15 inverts |
| 16-23 | destination, 255 = none |
| 24-31 | first source, 255 = zero |
| 32-39 / 32-63 / 38-53 + 54-58 | second source: register / immediate / byte offset + bank |
| 62, 63 | absolute, negate of the second source (of the constant form) |
| 64-71 | third source, or second destination of texture instructions |
| 72-104 | modes: saturate, rounding 78-79, flush denormals 80, predicates in and out 81-90, uniform form 91 |
| 105-125 | scheduling: stall cycles, yield, write and read barriers, wait mask, reuse. **Ignore it**: dependencies are in your IR |

255 general registers a thread, 63 uniform registers (one value a warp, `UR63` = 0), 7 predicates, 7 uniform predicates. A warp has 32 threads. Constants can be addressed through a register (mode bits 78-79) or a uniform register.

## 4. Operations met, and what they become

Low 12 bits as they appear with the common forms.

| Group | Opcodes | Notes for the translation |
|---|---|---|
| Moves | `MOV` 202 802 a02 c02 · `UMOV` 882 c82 · `ULDC` ab9 abb · `LDC.64` b82 · `S2R` 919 · `S2UR` 9c3 · `CS2R` 805 · `R2UR` 3c2 · `P2R` 803 · `R2P` 804 · `UP2UR` 883 | `R2UR` = first active lane: `subgroupBroadcastFirst` |
| Integer | `IADD3` 210 810 a10 c10 · `IMAD` 224 424 624 824 a24 c24 e24 · `IMAD.WIDE` 225 825 a25 · `UIMAD.WIDE` 2a5 · `LEA` 211 811 a11 c11 · `LOP3` 212 812 a12 c12 · `PLOP3` 81c · `UPLOP3` 89c · `SHF` 219 819 a19 · `USHF` 299 499 899 · `SGXT` 81a · `IABS` 213 · `IMNMX` 217 817 · `ISETP` 20c 80c a0c c0c · `UISETP` 28c 88c · `SEL` 207 807 · `USEL` 287 887 · `FLO` 300 · `POPC` 309 · `BREV` 301 · `PRMT` 816 | `IADD3` has two carry predicates out and in: 64-bit addresses are built with them, so keep carry exact. `LOP3` carries its truth table in bits 72-79: recognise and/or/xor/not and `a & b \| c`, else emit the sum of minterms |
| Float | `FADD` 221 421 621 821 a21 · `FMUL` 220 820 a20 c20 · `FFMA` 223 423 623 823 a23 c23 e23 · `FMNMX` 209 809 · `FSETP` 20b 80b · `FSET.BF` 20a 80a · `FSEL` 208 808 · `MUFU` 308 b08 d08 · `FRND` 307 · `F2F` 304 · `F2FP` 23e · `F2I` 305 311 · `I2F` 306 312 · `I2FP` 245 | `FFMA` is a true fused multiply-add. `MUFU` operation in bits 74-79: 0 cos, 1 sin, 2 exp2, 3 log2, 4 rcp, 5 rsq, 8 sqrt. **sin and cos take turns, not radians** (×1/2π is already in the program). `FMNMX` picks max when its predicate is false |
| Half floats | `HADD2` 230 430 630 · `HMUL2` 232 832 · `HFMA2` 231 431 831 · `HMNMX2` 240 · `HSETP2` 234 | two values a register, swizzle bits 60-61 a source |
| Textures | `TEX` b60 f60 361 · `TXD` b6c · `TLD` b66 367 · `TLD4` b63 f63 · `TMML` b69 f69 36a · `TXQ` b6f 370 | f60: handle in a uniform register, 361/370/36a: in a register. Bits 61-63 dimension: 0 1D, 1 2D, 2 3D, 3 cube, +4 with an array index (first operand). 72-75 component mask, 76 offsets, 78 depth compare, 87-89 LOD mode. Results are packed: two registers from Rd, two from the second destination. Operands likewise: array index, coordinates, LOD or bias, offsets, reference value, spread over Ra and Rb. `TMML` returns 8.8 fixed point |
| Images | `SULD` b97 · `SUST` b9b · `SUATOM` 593 · `SURED` 59f | `.IGN`: out-of-range coordinates are ignored: clamp or test |
| Memory | `LDG` 381 981 · `STG` 386 986 · `ATOMG` 3a8 9a8 3a9 · `RED` 98e · `LDS/STS` 984 388 · `ATOMS` 38c f8c · `LDL/STL` 983 387 987 · `MEMBAR` 992 | 64-bit addresses: section 5 |
| Fragment | `IPA` 326 526 · `KIL` 95b · `FSWZADD` 822 · `ALD` 321 · `AST` 322 | `IPA` gives attribute / w; the program multiplies by w itself (`MUFU.RCP` of position.w). The pair cancels: section 6 |
| Warp | `VOTE` 806 · `VOTEU` 886 · `SHFL` 589 989 f89 · `MATCH` 3a1 · `REDUX` 3c4 | needs a subgroup of 32: section 6 |
| Control | `BRA` 947 · `BRX` 949 · `BRXU` 958 · `CALL.REL` 944 · `RET.REL` 950 · `EXIT` 94d · `BSSY` 945, `BSYNC` 941, `BREAK` 942, `WARPSYNC` 948 · `BAR` b1d | reconvergence instructions are no-ops for a structured translator. `CALL/RET` keep the return address in a register pair: inline or outline by following the copies. `EXIT` under a predicate in a loop is a second way out |
| Matrix | `HMMA` 23c · `LDSM` 83b · `MOVM` 23a | small neural networks in the title's upscaler. 16×16 by 16×8 half floats, spread over the warp. Expand with shuffles (slow), or replace the pass |
| Mesh | `ISBERD` 923 · `ISBEWR` 927 | section 7 |

Capture a program by walking from the first instruction, following branches, until an unconditional `EXIT` or the closing branch to itself with no branch target behind it. A word that would branch out of the program is padding or data: stop before it.

## 5. Pointers

Everything the title reads that is not in c3-c16 is a 64-bit address: storage buffers via c0's table, and pointers stored *inside* buffers.

1. **Follow the address back.** Low and high word come from `c[bank][o]`, `c[bank][o+4]` through `IADD3`+carry, `LEA`, `IMAD.WIDE`. If they end at a c0 storage entry, emit a storage buffer load at `address − base`. The driver aligns buffer offsets to 16 or 256 bytes, the title does not: mask on both sides of the subtraction.
2. **All others go through a page table** in a storage buffer: `entry = pages[(address − window_base) >> 16]`, 8 bytes each, a device address; then a 64-bit buffer reference load. `examples/guest_pointers/`.
3. Windows (two or three pieces of 4 to 8 GB) must cover every place your platform puts guest memory. An address outside goes to entry `miss`, whose page is full of zeros. **No branches.**
4. The first translator written for this tested the address against each bound buffer first: 2 to 70 compares *a load*. The driver inlines it at every call: 45,806 instructions for a vertex shader that reads light probes. With 2 alone: 2,976.
5. Unaligned and sub-word loads: load 32-bit words, shift. 128-bit loads: four words; the vectoriser of the driver puts them back together if the reference is declared with 16-byte alignment and really has it.

## 6. Rules for the SPIR-V

| Topic | Rule |
|---|---|
| Contraction | `NoContraction` on every `FMUL`, `FADD`. `FFMA` → `Fma`. Positions computed by two programs (depth pass, colour pass) must be equal **to the last bit** |
| Denormals | flush flag set in the program → `DenormFlushToZero 32`, half floats preserve |
| NaN and infinities | `SignedZeroInfNanPreserve 32`. `min(NaN, x) = x` on the guest: `NMin`, `NMax`. Colour targets: a NaN written to a half-float target spreads through bloom; guard the outputs |
| `F2I` | saturates, NaN → 0: clamp before `ConvertFToS` |
| Division | `RCP` + `FMUL` in the program: keep, do not "simplify" into a division |
| Perspective | a raw `IPA` is the interpolated attribute × `gl_FragCoord.w` (= 1/w). The program then multiplies by `RCP(1/w)`. Recognise the pair and leave both out: one instruction instead of three |
| Sign tricks | `x ^ 0x80000000`, `x & 0x7fffffff` on a value only used as float → `FNegate`, `FAbs`: free modifiers on this GPU. **Fragment stages only**, and only when no integer use exists |
| Warp size | ask for 32 (`VkPipelineShaderStageRequiredSubgroupSizeCreateInfo`). This GPU allows it for compute only: other stages may run with 64, so lane masks have to be cut to "my half": `ballot >> (lane & 32)` |
| Shuffles between quads | `FSWZADD` and quad `SHFL` = derivatives. `OpDPdxFine`, or quad broadcasts |
| Early tests | early depth test unless the program writes depth, kills or stores: then late |
| Kill | `OpDemoteToHelperInvocation`, or neighbours lose their derivatives |
| Loops | structured control flow must be built from arbitrary jumps: use dominators and *selection with an extra variable*; keep the number of phis low (a mesh program ended with 80,000 phis, 14 s and 2.9 GB in the driver) |

## 7. Task and mesh programs

They talk to the hardware through a *stage buffer*, byte-addressed with `ISBERD` (read) and `ISBEWR` (write). Mode bits: 75 `.32` (else 8 bits), 76-77 = 3 `.ATTR` (attribute region, else map region), 78 `.SKEW` (32 vertices interleaved), 79 `.O` (own output; a read with it reads back what the program wrote). `ISBERD`: destination 16-23, address register 24-31, offset 40-63. `ISBEWR`: data in 32-39. Addresses are plain byte offsets in the region.

**Task input:** byte 0 is the task workgroup's index **plus the draw's first workgroup**. A draw is `[first, first + count)`. Without `first` each foliage draw shows the first records again.

**Task output region**

| Byte | |
|---|---|
| 0 | the reader's own workgroup index: a mesh workgroup finds its number here |
| 4 | number of mesh workgroups to start. Memory holds old values: **set it to 0 before the program runs** |
| 8 … | payload, as large as the control section says |

**Mesh output, map region:** the number of primitives as a 32-bit write at byte 3 (the map is filled from its end), and one 8-bit vertex index a corner: 3 for a triangle, 1 for a point.
**Mesh output, attribute region:** groups of 32 vertices; in a group one *line* of 32 words for each component that the header's output map marks, in attribute order (position 0x70, generics from 0x80). `word = (vertex >> 5) · 32 · lines + line · 32 + (vertex & 31)`. A header-only stage names the lines that are per primitive.
Components the program does not write must read as (0, 0, 0, 1) in the fragment stage, or colours sparkle.

**On this console (no mesh hardware you can reach)** it becomes compute:
```
task compute     1 workgroup a guest workgroup → payload[task], list of started mesh slots, count
mesh compute     indirect by that count, 32 threads → vertices and primitives in workgroup memory,
                 then an epilogue takes room in the record buffer (atomic add of 3 × primitives) and writes one record a corner
draw             vkCmdDrawIndirect(count = records) with a vertex shader: gl_Position = records[gl_VertexIndex] …
```
Sizes that were too small once and showed it: 1,024 slots (grass lost 13 of 14 meshlets) → 65,535; 64 MB of records → 96 MB (colour pass left out blades the depth pass had drawn: white grass). A record is 7 words for depth, 22 to 31 for colour. Indexed output with the primitive's own index list saves a third of the records where vertices are shared.

**Culling in the task stage** reads a depth pyramid of the last frame and matrices through pointers inside small storage buffers. If a pointer cannot be followed it reads 0, and everything is culled: no picture and no error.
