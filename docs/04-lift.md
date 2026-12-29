# 4. The lift: AArch64 → C → Zen 2

Input: executable modules from your own decrypted dump. Output: C that behaves the same, function by function, and an executable's worth of objects. Reference title: 4 modules, 294,522 functions, 17.6 million instructions, 1.4 GB of C, lift 8 min, compile 45 to 75 min.

## 4.1 The guest model

```c
typedef struct Ctx {
    uint64_t x[32];            /* x[31] = SP */
    uint8_t  n, z, c, v;       /* flags, one byte each */
    uint64_t vreg[32][2];
    uint64_t tpidr_el0, tpidrro_el0, fpcr, fpsr;
    uint64_t excl_addr, excl_lo, excl_hi; uint32_t excl_size; int excl_valid;
    volatile uint32_t poll;
    void *thread;
} Ctx;
#define NOESC __attribute__((noescape))
typedef void (*Fn)(Ctx *NOESC);
#define MEM(a) ((uint8_t *)0x1000000000ull + (a))
```

- One C function a guest function: `void f_80012340(Ctx *__restrict NOESC c)`. Guest calls are host calls, so host backtraces are guest backtraces.
- The window's base is a **compile-time constant**. As a global it would be reloaded after every guest store (`-fno-strict-aliasing`: any store may have changed it).
- `noescape` on every context parameter, plus `-mllvm -capture-tracking-max-uses-to-explore=5000`. Without both, LLVM assumes a guest store may hit the context and reloads registers after each one. One hot function: context loads 539 → 278, stores 1,068 → 893.
- `BL` writes LR and calls. `RET` returns; a debug build checks that LR is what the caller set.
- Tail calls: `__attribute__((musttail)) return f_y(c);` keeps the guest's call depth.

## 4.2 Function discovery

Entry points, in order of trust: FDE starts of `.eh_frame_hdr`, dynamic symbols, `BL` targets, `init_array`, RELATIVE/ABS64 relocations that point into code, then code addresses built by code (`ADR`, `ADRP`+`ADD`).

The last group finds callbacks nobody calls directly, and is poison if taken whole: most are jump-table bases and landing pads *inside* functions. Each false entry lifts the rest of its function again. In one title 1,512 of them added 1.68 M instructions (+9.5 %) and one 122 MB file. Rule: drop every built address that lies strictly inside an FDE's `[pc_begin, pc_begin + pc_range)`.

A function's body is everything reachable from its entry without crossing another entry. Branches and fall-through into another entry are tail calls.

**Jump tables.** At each `BR Xn` walk back in the block, then through its dominators:

| Shape | Found by |
|---|---|
| `ADRP/ADD Xt; LDRSW Xo,[Xt,Xi,LSL#2]; ADD Xn,Xt,Xo; BR Xn` | table of 32-bit offsets relative to itself |
| `ADR Xb; LDRB/LDRH Wo,[Xt,Xi]; ADD Xn,Xb,Wo,SXTB/SXTH#2; BR` | byte and halfword tables relative to a code label |
| table register hoisted out of the loop, spilled, or shared by two switches | constant propagation over the function, not only the block |
| bound | `CMP Wi,#n; B.HI default` before it; else the function's end or the next label that is a table |

Everything else is an indirect tail call: virtual calls (`LDR Xn,[vtable,#o]; BR Xn`) are 98 % of those. In one title 2,858 tables were recognised, 27,126 `BR` stayed indirect.

**Indirect calls** go through a call-site cache: 16 bytes of static data a site, `{guest target (high 32) | function offset (low 32)}` × 2. A hit is one compare and a direct-ish call with its own branch predictor slot; a miss searches the sorted function table. An address with no function lands in a handler that logs target, LR and thread: in the first week that log line is your work list.

## 4.3 Instruction semantics that go wrong

| Form | Do | Not |
|---|---|---|
| `SUBS/CMP` flags | `n = r>>63; z = r==0; c = a>=b; v = n ^ ((int64_t)a < (int64_t)b)` | `v = ((a^b)&(a^r))>>63`: clang cannot see `a < b` through it, every signed loop test costs 7 instructions instead of `cmp/jl` |
| dead flags | backward liveness inside the function; flags are dead at `BL` and `RET` | |
| `LDADD`, `SWP`, `LDCLR`, `CAS`, `CASP` | `__atomic_fetch_add`, `exchange`, `fetch_and(~x)`, `compare_exchange`, `cmpxchg16b` | load + store |
| `LDXR/STXR` | `LDXR` remembers (address, size, value); `STXR` compare-and-swaps against that value | a lock: real threads run beside it. ABA is possible and harmless in practice: guests retry |
| `UDIV/SDIV` by 0 | result 0. `INT_MIN / -1` = `INT_MIN` | host `idiv` traps |
| shifts by register | mask to 5 or 6 bits | C's undefined behaviour |
| `FCVTZS/ZU` | saturate, NaN → 0 | `cvttss2si`'s 0x80000000 |
| `FMIN/FMAX`, `…NM` | order −0 < +0, NaN rules of each form | `minss`: returns the second operand on NaN and on equal zeros |
| `FMADD` | one rounding: FMA3 | multiply, then add |
| `FRECPE/FRSQRTE` + steps | the architecture's table, bit for bit | `rcpps`: other bits, drifting animations |
| `TBL/TBX` | index ≥ 16·n gives 0 (or keeps): `pshufb` needs indices with bit 7 set for zero: add `0x70` saturating first | plain `pshufb` |
| `MRS CNTPCT/CNTVCT` | TSC scaled to **31.25 MHz** (NS1: 19.2) by a 128-bit multiply. The SDK checks the frequency at start and aborts on another one | a system call |
| `SVC` | only in SDK code you should have replaced: log and stop | |

Compile flags for lifted files: `-march=znver2 -O1 -fwrapv -fno-strict-aliasing -ffp-contract=off -mcx16 -fno-omit-frame-pointer -mllvm -rotation-max-header-size=0`. LoopRotate alone was 120 s of a 306 s file.

## 4.4 Write marks

The renderer must know which pages the CPU wrote (converted textures, captured buffers). Page protection costs 26 to 43 µs a fault. Instead each lifted store marks its page:

```c
static inline void mark_page(uint32_t p) {                  /* 5 to 7 instructions */
    if (gpu_reads[p >> 3] >> (p & 7) & 1) {                 /* only pages the GPU can see */
        __atomic_store_n(&page_mark[p], 1, __ATOMIC_RELEASE);
        if (!group_mark[p >> 8]) group_mark[p >> 8] = 1;    /* 256 pages: where to look */
    }
}
static inline void mark(uint64_t a, unsigned n) {           /* behind the store. a and n are plain: a store may cross into the next page */
    mark_page(a >> 12);
    if (n > 1) mark_page((a + n - 1) >> 12);                /* a test for "crosses" saves 0.3 ms a frame and costs 20 MB of code */
}
```

- A mark is a **release store after the data**: a reader that sees the mark sees the data (free on x86, but stops the compiler from reordering).
- Do not test the page's byte before writing it: `data in store buffer, mark read as set, reader clears it` loses the write (`examples/page_marks/`). Measured as slower, too (+1.1 ms). The group's byte *is* tested: it is shared by many threads and rarely changes. So it has that race, and the reader looks at a group again in its next two hand-overs.
- **One mark for several stores** through the same base register to the same page. In the reference title 680,000 store sites have 156,000 mark groups.
- Stores through SP are never marked: the guest's stack is not GPU memory. They are a quarter of all store sites.
- Table size follows the address space the title really uses: over 64 GB instead of 512, `.bss` went from 172 to 46 MB.

## 4.5 Registers in host registers

`Ctx` in memory costs 5 cycles a round trip and blocks every optimisation. For functions that run hot, keep the most used guest registers and all flags as C locals:

```c
void f_80a1b2c0(Ctx *__restrict NOESC c) {
    uint64_t x0 = c->x[0], x1 = c->x[1], x8 = c->x[8], x19 = c->x[19], x20 = c->x[20], x21 = c->x[21];
    uint8_t n, z, cf, v;
    ...
    c->x[0] = x0; c->x[19] = x19; f_80a1c000(c); x0 = c->x[0]; x8 = c->x[8];     /* write back what a callee can see, reload what it may change */
```

- Six registers are the sweet spot on 16 host registers. More spill.
- Write back before: calls, tail calls, indirect branches, polls, traps, returns. After a call reload `x0`-`x18`; `x19`-`x28` survive by the ABI **only if every callee keeps them**: lifted code does, host functions must.
- Functions with spliced host code, `setjmp`, or patches keep the context form.
- Only for functions seen running (`tools/lift/hot_list.py`), or the compile time doubles.

## 4.6 Vectors and floats

Naive lifting goes lane by lane through integers. The console's core has two vector pipes, so this is where time goes (27 to 33 % of a busy area's game code before the changes).

| Guest | Naive | Better | Cycles |
|---|---|---|---|
| `FMLA V.4S` | 4 × scalar helper | `vfmadd231ps` + NaN test on the result | 40-60 → 10 |
| `FMUL V.4S, V.S[i]` | loop | `vshufps` + `vmulps` | 45 → 7 |
| `TBL`, `EXT`, `DUP`, `ZIP`, `REV` | byte loops | `pshufb`, `palignr`, `vpbroadcast`, `unpck` | 20-40 → 1-3 |
| `FMIN/FMAX V.4S` | integer compare a lane | `minps` both ways, or/and, NaN blend | 50 → 6 |
| chain of scalar `FMADD` | XMM → GPR → memory → GPR → XMM | the result stays an XMM value from one statement to the next | 70 → 20 for four |
| `LDP Q, Q` / `STP Q, Q` | four 8-byte moves | two `vmovups` | |

**Three levels of float exactness**, chosen by a build switch:

0. *Exact*: NaN payloads, FPSR, denormals as Arm has them. The host operation runs first and its result is kept if it is finite, normal and raised no new flag; else a software path (~180 ns).
1. *Exact in cold code, native in hot functions.*
2. *Native everywhere*: SSE results as they are, `MXCSR.FTZ|DAZ` follow `FPCR.FZ`. Conversions, min/max and estimates stay exact. Differences left: NaN encodings, results that round up to exactly 2⁻¹²⁶.

Go to level 2 only after a differential run (4.8). A trap met there: `x == 0.0f` on bits that came from an integer register is turned by the compiler into an integer test, which a denormal fails while the title has flush-to-zero on.

## 4.7 Memory order

x86 keeps load-load, load-store, store-store. What it does not keep is **store → later load of another address**: the store waits in the 48-entry buffer. Every "set my flag, then look at yours" protocol needs a full fence or a locked instruction on both sides: Dekker-style locks, sleeper counts, epoch schemes, write marks with a summary.
`LDAR/STLR` → plain `mov`. `STLR` followed by `LDAR` in the same function → `xchg` for the store. `DMB ISH` → `lock or [rsp],0` (cheaper than `mfence`), `DMB ISHLD/ISHST` → compiler barrier. `ISB`, `DSB` → compiler barrier, plus an instruction-cache question you do not have.

## 4.8 Testing a lift

1. **Per form:** each distinct instruction form × random states against an emulator library: registers, NZCV, V, FPSR, memory. 574 forms × 60 states took minutes.
2. **Per function:** old lift against new lift. Same random registers and memory, every call answered from a hash of what a callee may see, loops cut by a budget (`examples/lift_diff/`). Compare calls, `x0`, `x19`-`x31`, `v8`-`v15`, memory, marks. A list of ~3,400 functions covers every form the title has.
3. **Step mode:** log the vector registers after each instruction in both, print the first difference.
4. **On the console:** a build switch for each optimisation, so that a wrong animation can be halved to one pass.

## 4.9 Keeping the build alive

- **Chunk boundaries by guest address**, saved beside the image. Cut by size, one longer function moves every boundary behind it: a two-function fix cost 45 minutes.
- **Giant functions** (2 MB of C) take 4 to 7 times the seconds for each MB. Between two top-level labels only `*c` and memory are live, so cut them there into `static uintptr_t s_<addr>_<n>(Ctx *c, uintptr_t label)` pieces and a loop that calls the piece owning the next label. Exact, and 30 % of a first build saved.
- **Hot file in 16 pieces**, callers with callees: 83 MB in one file took 79 minutes.
- **Object cache** keyed by hash of flags + source + every header.
- **Patches** (title-specific edits of the lifted text) match a pattern exactly once, report themselves, and a guard compares the list with the last good lift. A patch that silently does not match any more costs an evening of play.
- **setjmp/longjmp:** wrap the call of the function that calls `setjmp` in a host `__builtin_setjmp` slot; the guest's `longjmp` ends in a `BR` to the saved LR: the miss handler recognises it and jumps to the slot.
- **Entry hooks:** `if (hook_memcpy(c)) return;` as the first line of the lifted function. The host's AVX2 version answers when it can prove the ranges are plain guest memory and the size is worth it (≥ 32 bytes), else the lifted body runs.
- **Polls** (`if (c->poll) …` before each backward `goto`) only if guest threads are multiplexed on virtual cores. Put them at the back edge, behind the body's stores, and pass no context: at the loop header they stop register promotion.

## 4.10 First boot

| Symptom | Usually |
|---|---|
| miss handler: target inside a known function | jump table not recognised |
| miss handler: target outside any | built address of a callback (4.2) |
| abort in the first `malloc` | thread region fields (owner handle, current thread) not filled: every free mutex looks held by the caller |
| wrong `thread_local` values in threads | the SDK's thread start hook sets up the DTV; if you replace thread start, call it |
| endless loop at a counter | `CNTPCT` stub returns a constant |
| works alone, dies with workers | a non-atomic LSE form, guest stack used as the host's, 128 KB host stack under a 2 MB frame |
