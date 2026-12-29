---
name: add-instruction
description: Add or repair an AArch64 instruction form in a static recompiler and prove it against an emulator - decode, semantics, flags, NaN rules, AVX2 code for Zen 2, differential test. Use for "unknown instruction", a form that gives wrong results, or a slow scalar helper that shows up in samples.
---

# An instruction form, from word to tested C

Read reference/a64-to-zen2.md (the table) and docs/04-lift.md sections 4.3, 4.6. The bench is `examples/a64_forms/`.

1. **Decode.** Mask and value of the form from the Arm page (DDI 0602). `python3 tools/lift/elf_census.py mod.elf --decode` names the words that occur, with counts. Assert that no two patterns match one word. Extract every field, also those that must be zero.
2. **Semantics.** Write down from the pseudo-code before any C:
   - register 31: SP or zero? 32-bit form: upper half cleared.
   - vector: which bits above the result are cleared (all above 64 for a `D`, `S`, `.8B` form).
   - flags written, FPSR bits, rounding from FPCR or fixed, FZ.
   - NaN: which operand wins; default NaN; −0; saturation; shift amounts ≥ width.
3. **C in two versions if it is floating point:** exact, and native for hot code. Prefer one vector operation plus one test for the rare case over a loop over lanes. No detour through general registers for values that live in XMM.
4. **Bench.** Add a line to `FORMS` in `a64_forms_test.py`: text, word, C. Run `python3 examples/a64_forms/a64_forms_test.py 60000 --words`. It prints the first differing state with its operands. Think about which rule that is; do not add a special case for the number.
   A form with memory: test address, alignment, write-back order on a small mapped page the same way.
5. **Cost.** `clang -O2 -march=znver2 -ffp-contract=off -S`: count instructions on the usual path; look for `vmovd`/`vmovq` hops, `pdep`/`pext`, calls.
6. **In the lifter:** both register modes (context, C locals), liveness of flags, write marks for stores.
7. **Whole functions.** Old lift against new on every function that contains the form: `examples/lift_diff/`.
8. Rebuild only what changed: count the files first (`tools/build/compare_jobs.py`).

Report: the form, how often it occurs (in hot functions, too), the rule that was wrong, states tested, instructions before and after.
