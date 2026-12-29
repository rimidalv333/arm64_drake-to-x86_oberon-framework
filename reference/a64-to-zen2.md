# AArch64 forms on Zen 2

What each guest instruction becomes, and what it costs. The C is in `examples/a64_forms/`, held against an emulator form by form. "Host" is the number of instructions clang 18 leaves at `-O2 -march=znver2` when the flags are not used, on the usual path. Read together with [chapter 4](../docs/04-lift.md).

## 1. Registers and flags

| Guest | Host | Note |
|---|---|---|
| x0-x30, SP | fields of the context, or C locals in hot functions | a field costs ~5 cycles a store-load round trip; 16 host registers hold about six guest ones besides temporaries |
| N Z C V | four bytes, or C locals | packed into one word, each branch costs a mask and shift, and each compare a merge |
| v0-v31 | 16-byte fields; XMM locals where a chain stays inside a block | never two 64-bit halves in general registers: an XMM ↔ GPR hop is ~3 cycles each way and takes a slot of the FPU |
| FPCR, FPSR | fields; FZ mirrored into MXCSR (FTZ + DAZ) | FPSR's sticky bits are read by almost nobody: check once with a trap |

**Subtract:** `C` is "no borrow", the opposite of x86's CF. Written `v = n ^ ((int64_t)a < (int64_t)b)`, a `cmp; b.lt` pair compiles to `cmp; setl` or `cmp; jl`. Written with the xor formula from the manual it stays 7 instructions, at every loop test of the program.

## 2. Integer

| Form | Host | How |
|---|---|---|
| `ADD(S)`, `SUB(S)`, `ADC(S)`, `SBC(S)` | 1-2 | plain C; carry through `unsigned __int128` |
| `CCMP cond, nzcv` | 3-5 | `if (cond) flags(a - b) else flags = nzcv`: becomes a branch or cmov chain. The compiler joins them if flags are locals |
| `CSEL`, `CSINC`, `CSNEG`, `CSINV` | 1-2 | `cond ? a : b`: cmov |
| `UBFM/SBFM/BFM` (all of LSL, LSR, ASR, UBFX, SBFX, UBFIZ, BFI, BFXIL, UXTB, SXTW) | 1-4 | masks known when lifting: write the shift pair, not a helper with branches |
| `ROR`, `EXTR` | 1, 3 | `rorx`; `shr, shl, or` (`shrd` is slow on Zen) |
| `LSLV/LSRV/ASRV/RORV` | 1 | `shlx`, `shrx`, `sarx`: mask to 63 or 31 as the guest does |
| `CLZ`, `CLS`, `RBIT`, `REV` | 1, 4, 9, 1 | `lzcnt`; `sar xor lzcnt dec`; `bswap` + two `pshufb`; `bswap` |
| `UMULH`, `SMULH`, `UMADDL`, `SMADDL` | 1-2 | `mulx`, `imul` |
| `UDIV`, `SDIV` | 4-5 | test for 0 (result 0) and −1. A 64-bit `div` is ~15 to 45 cycles here: clang adds a 32-bit way if it knows the operands are small |
| `CRC32C*` / `CRC32*` | 1 / table | SSE4.2 has only the C polynomial |
| `MADD/MSUB` | 2 | `imul, add` |

## 3. Memory and atomics

| Form | Host | Note |
|---|---|---|
| `LDR/STR` all sizes, unaligned too | 1 + mark | window base is a constant: `mov reg, [base_const + x]` needs the base in a register: leave that to clang, one register for the function |
| `LDP/STP x` | 2 | mark once. Two 8-byte moves are not one 16-byte access: if two threads share a pair as one value (sequence + pointer), use `vmovdqa`, atomic on Zen 2 for aligned 16 bytes |
| `LDP/STP q` | 2 | `vmovups` |
| `LDRSW`, `LDRSB` … | 1 | `movsx` |
| pre/post index | +1 | write the base **after** a possible fault, as the guest would see it |
| `LDAR`, `LDAPR` | 1 | `mov` |
| `STLR` | 1 | `mov`; `xchg` if a later load of another address must not pass it (chapter 4.7) |
| `LDXR … STXR` loop | `lock cmpxchg` | remember address and value at the load, compare-and-swap at the store |
| `LDADD`, `SWP`, `LDSET`, `LDCLR`, `LDSMAX` … | `lock xadd`, `xchg`, CAS loops | with no result used: `lock add`, `lock or` |
| `CAS`, `CASP` | `lock cmpxchg`, `cmpxchg16b` (`-mcx16`) | ~20 cycles in L1 uncontended, 100+ from the other core complex |
| `DMB ISH` | `lock or dword [rsp], 0` | cheaper than `mfence` on Zen 2 |
| `DC ZVA` | 64-byte block | `DCZID_EL0` must say 64; two AVX stores |
| `DC CVAC`, `DC CIVAC`, `IC IVAU` | nothing | the GPU snoops the CPU's caches for write-back memory. GPU → CPU: chapter 8 |
| `PRFM` | `prefetcht0/1`, or nothing | the original's distances are for another machine |

## 4. Floating point

| Form | Host | Rule |
|---|---|---|
| `FADD FSUB FMUL FDIV FSQRT` | 1 + 3 | host result, then `cmpunord r,r; vtestps; jnz cold`. In the cold path give NaNs the guest's way |
| `FMADD` family, `FMLA`, `FMLS`, by element | 1 + 3, +1 | `vfmadd`; the element with one `vshufps`. Never split into multiply and add |
| `FMIN/FMAX` | 6 | min in both orders, **OR**; max in both orders, **AND**: this makes −0 and +0 come out right. NaN test on the operands |
| `FMINNM/FMAXNM` | 6 | the same; a quiet NaN beside a number loses |
| `FCMP` | 1-3 | `n = a<b, z = a==b, c = !(a<b), v = unordered`. `vucomiss` with the right jumps if flags are locals |
| `FCVTZS/ZU` scalar | 5-9 | `cvttss2si` gives 0x80…0 for everything out of range: saturate, and NaN → 0. Range known (indices, after a clamp): plain |
| `FCVTZS .4S` | 7 | `cvttps2dq ^ (a >= 2^31)`, then `& ordered(a)` |
| `FCVTNS/MS/PS/AS` | +1 | `roundps` first. `FCVTAS` (ties away) has no host mode: `trunc(x + copysign(0.49999997, x))` |
| `SCVTF/UCVTF` | 1-4 | unsigned 64-bit: clang's two-halves sequence rounds once |
| `FCVT` half ↔ single | 1 | `vcvtph2ps`, `vcvtps2ph` (F16C). The alternative half format bit is never set |
| `FRINTM/P/Z/N/I` | 1 | `roundps`. `FRINTA` as FCVTAS |
| `FRECPE`, `FRSQRTE`, `URECPE` | ~8 with a table | 8-bit estimate from the architecture's table. The two Newton steps behind it hide a wrong table almost completely: only the last bits of animations drift, for weeks |
| `FRECPS`, `FRSQRTS` | 2 | `2 − a·b`, `(3 − a·b)/2` fused; `0 · inf` gives 2 and 1.5 |

**NaN rule.** Guest: first signalling operand made quiet, else first quiet operand; for `FMADD` the addend is asked first; a NaN made from numbers is `0x7fc00000`. Host: first operand if it is a NaN of either kind, else the second; made from numbers `0xffc00000`. They differ only if a lane of the result is a NaN, hence one test.

**With native floats** (chapter 4.6, level 2) the `+3` goes away. What to keep exact: min, max, compares, conversions, estimates.

**Flush to zero.** Guest `FPCR.FZ` flushes inputs and outputs, tininess tested *before* rounding; MXCSR's FTZ tests *after*. A result that rounds up to exactly 2⁻¹²⁶ is the only difference.

## 5. Vectors

| Form | Host | How |
|---|---|---|
| `AND ORR EOR BIC ORN` | 1-2 | |
| `BSL BIT BIF` | 3, or 1 | `blendv` if the mask comes from a compare |
| `ADD SUB MUL ADDP` | 1 | `vphaddd` for `ADDP .4S` is several µops: no better than two shuffles and an add |
| `CMEQ CMGT CMGE CMHI CMHS CMTST` | 1-4 | unsigned: `min == a`, or flip the sign bits |
| `EXT` | 1 | `vpalignr` |
| `ZIP UZP TRN` | 1-2 | unpack; `shufps 0x88 / 0xdd`; shuffle + blend |
| `DUP`, `INS`, `UMOV`, `MOVI`, `MVNI` | 1 | `vpbroadcast`, `vpinsr`, `vpextr`, constant |
| `REV16/32/64`, `RBIT .16B`, `CNT` | 1, 6, 8 | `pshufb` tables. No `vpopcntb` on Zen 2 |
| `TBL` 1, 2, 3-4 registers | 2, 10, more | `pshufb` returns 0 for bit 7 set, the guest for index ≥ 16·n: add 0x70 with saturation first |
| `TBX` | +1 | blend with the old value |
| `SSHL USHL SRSHL …` by register | 8 | the shift is the low **signed byte** of the lane; negative is right. AVX2 has variable shifts for 32 and 64 bits only: 8 and 16 bits by multiply or widen |
| `SHRN RSHRN UQSHRN SQXTN UQXTN XTN` | 2-4 | `packus` saturates from *signed*: `pminud` first. `XTN`: `pshufb` |
| `SXTL UXTL SHLL` | 1 | `vpmovsx/zx` |
| `SMULL UMULL SMLAL .4S←.4H` | 3-4 | `mullo, mulhi, unpack`; from 32 bits: `vpmuldq` |
| `SQDMULH .8H`, `SQRDMULH .8H` | 10, 3 | `pmulhrsw`, fix 0x8000 · 0x8000 |
| `SDOT UDOT` | 5-8 | no VNNI: `pmaddubsw` saturates: split bytes into even and odd |
| `ADDV UADDLV SMAXV …` | 4-7 | `psadbw` for bytes; shuffle ladder |
| `LD1/ST1 {1-4}`, `LD1R` | 1 each | |
| `LD2 LD3 LD4` interleaved | 4-12 | shuffles; check whether the function is a known `memcpy`-like loop to replace whole |
| `AESE AESMC PMULL SHA256*` | 2, 1, 1, 2-4 | AES-NI: `AESE` = `aesenclast(x ^ k, 0)`; `AESMC` = `aesenc(aesdeclast(x,0),0)`, or fuse the pair |

**256 bits:** the pipes are 256 bits wide, but there are two for arithmetic instead of the usual four (chapter 2). Worth it in host code (`memcpy`, mixers, unswizzle), not for lifted 128-bit code.

## 6. What a hot function should look like

```
guest                          first lift                                            after
ldr  s1, [x8, #12]             mov rax,[c+x8]; mov ecx,[win+rax+12]; mov [c+v1],…     vmovss  xmm1, [win + r8 + 12]
fmul s1, s1, s2                movd ×2, mulss, ucomiss, jp, movd, mov [c+v1]…          vmulss  xmm1, xmm1, xmm2
fadd s0, s0, s1                …                                                     vaddss  xmm0, xmm0, xmm1
subs x9, x9, #1                … n,z,c,v stored                                       dec     r9
b.ne loop                      cmp byte [c+z],0; je                                  jne     loop
```
Get there in this order: flags as locals, registers as locals, floats as XMM values from statement to statement, one mark for a run of stores. Look at the disassembly of the ten hottest functions after each step: the numbers of loads from the context (`[rdi + …]`) and of `vmovd`/`vmovq` tell you what is missing.
