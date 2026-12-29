---
name: bring-up-lift
description: Get ARM64 machine code lifted to C, compiled and running, and make it fast. Use for unresolved jump tables, false function entries, "indirect call to an address with no function", first-boot crashes, lifted code that behaves wrongly, or hot lists and compiler flags for lifted code.
---

# Bring up the lift

Read docs/04-lift.md. Single instruction forms: skill `add-instruction`.

## A new title
1. `python3 tools/lift/elf_census.py mod.elf --imports --decode` on every module. No unknown words, or each explained as data.
2. Load as the guest's loader would: fixed addresses, RELA, RELR and JMPREL applied, imports bound by name. All at lift time.
3. Entries: FDE starts, symbols, `BL` targets, `init_array`, code addresses in relocated data, `ADRP+ADD` results, the last group only if *not strictly inside an FDE*. Compare the number of functions with the FDE count: more than 5 % above means false entries.
4. Jump tables: list `BR` that are neither a known table, a PLT stub, nor a tail call through a vtable. Each is a crash waiting.
5. Compile at `-O1 -fwrapv -fno-strict-aliasing -mcx16`, jobs = free GB / 2. Files over 20 MB: cut.
6. Keep census, chunk table and patch list with the build. A guard stops it when a patch no longer finds its place.

## First boot
Table in docs/04 section 4.10. The handler for calls to unknown addresses must print target, LR, thread and the nearest function below the target.

## A lifted function does the wrong thing
1. Name the guest address. Look at the original instructions, not at the C.
2. Lift it once in reference mode (context only, exact floats) and once as it is. Run both on the same random state: `examples/lift_diff/`. Compare calls, x0, x19-x31, v8-v15, memory, marks.
3. They differ: step mode, first differing register, that is the instruction or the pass. They agree: the fault is in what the function was given.
4. Then test all functions that contain the form.

## Make it fast
docs/04 sections 4.4 to 4.6, one step at a time, each behind a build switch and tested against the step before: native floats → flags as locals → registers as locals (six, hot functions only) → scalar floats as XMM values → one mark for a run of stores.
- Hot list from the console: `examples/sampler/` in the title, `python3 tools/lift/hot_list.py <elf> <samples...> --cover 0.96 --with <old list>`.
- A lifter change gives functions another shape: carry the profile over (skill `carry-profile`) or record it again.
- Count loads from the context and `vmovd`/`vmovq` in the ten hottest functions before and after.
