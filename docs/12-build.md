# 12. The build

From an executable image to a title folder. 1.4 GB of C, 45 to 75 minutes the first time, 2 minutes after a change in the renderer. Same input, same bytes, on Linux and Windows.

## 12.1 Steps

| Step | Output | Time on 8-16 threads |
|---|---|---|
| unpack modules, relocate, merge | `image.bin`, symbol and FDE tables | 1 min |
| lift | ~70 C files, chunk table, function table | 8 min |
| pieces for giants, hot files | +16 to 32 files | in the above |
| compile lifted code | objects, cached | 40-70 min |
| compile host, renderer, driver glue | bitcode + objects | 3-5 min |
| link, convert | `eboot.bin`, map, unstripped ELF | 1-3 min |

## 12.2 Flags

```
all        -target x86_64-sie-ps5 -march=znver2 -ffp-contract=off -fno-omit-frame-pointer -g0
           -ffunction-sections -fdata-sections -ffile-prefix-map=$ROOT=. -ffile-reproducible -fno-plt
           -fno-emulated-tls -ftls-model=local-exec
lifted     -O1 (hot files -O2) -fwrapv -fno-strict-aliasing -mcx16 -w
           -mllvm -rotation-max-header-size=0                       LoopRotate copied huge headers: 306 → 197 s for one file
           -mllvm -capture-tracking-max-uses-to-explore=5000        the context does not escape: chapter 4.1
host       -std=gnu11 -O2 -mcx16
renderer   -std=c++20 -O2 -flto=thin -fprofile-instr-use=renderer.profdata -Wno-profile-instr-out-of-date
hot lifted -fprofile-instr-use=game.profdata
counting   -fprofile-instr-generate -mllvm -disable-vp=true         counters only: a small runtime of your own can write them to a file
link       --gc-sections --exclude-libs=ALL --eh-frame-hdr -z max-page-size=0x4000 -Map=… --wrap=… -T tls.ld
           -mllvm -emulated-tls=0                                   only for ThinLTO code generation
```
`-march=znver2` allows AVX2, FMA, BMI2, F16C, `movbe`. BMI2's `pext/pdep` are microcoded on Zen 2 (18 to ~300 cycles): never in hot code.

## 12.3 1.4 GB of C

- Memory decides the number of jobs: a 20 MB file needs up to 2 GB in clang. `jobs = min(cores, free_GB / 2)`.
- `ulimit -s unlimited`, on Windows a compiler with a large main-thread stack: SelectionDAG and register allocation recurse on functions of 100,000 lines.
- Files over 20 MB, functions over 1 MB: cut (chapter 4.9). Compile time grows faster than size.
- **Object cache:** key = hash(compiler id, flags with paths made relative, source bytes, bytes of every header it read). Headers from the last `-MMD` list, checked again. Never time stamps, never absolute paths. Leave include *folders* out of the key only if every header's identity is in it: an object compiled against another copy of a header with the same name once gave two layouts for one struct.
- Order of work: longest first, by last time's seconds, or one 20-minute file runs alone at the end. `tools/build/compare_jobs.py` tells before a build how many files a change touches.
- **A step that crashes** is started again, twice at most, and the build says so at its end. A generated file that does not compile is made again, not kept: kept, it stops every later run at the same place. In a batch file look at the builder's own exit code, or its crash ends in "Done".

## 12.4 Source lists

A folder tree that is unpacked over an old one keeps files that no longer exist. A build by wildcard compiles them and fails at the link with missing or doubled symbols, or worse, links. Keep `sources.txt` in each folder, compile exactly that, name what lies there and is not listed (`tools/build/source_list.py`). Test three ways: empty folder, over the last state, over a much older one.

## 12.5 Profiles

**Renderer:** instrumented build on the console, counters written at a button (not only at exit), `llvm-profdata merge`, use: 11.4 → 10.7 µs a draw; ThinLTO on top 10.1.
**Lifted hot files:** instrument only those: counters for everything were 103 MB of `.bss` and the title did not start.

Another clang version recorded it: `llvm-profdata merge --text` with the newer tool, then `llvm-profdata merge` of that text with the build's own.

What costs a profile its effect:
- Records are matched by function name + a hash of the control flow. Change the flow and the function counts as never executed: `-O2` turns into `-Os`-like code for it. Ten changed hot functions cost more than the change brought. Re-record, or carry the counts over by structure (`tools/pgo/carry.py`, skill `carry-profile`).
- Static functions carry their file name: keep relative names identical.
- Nobody notices. One test build had lost the records of its texture check, its dynamic state and its hazard check, all on the path of every draw. List what has no record after each change, by the old counts, before a build goes to the console.
- `p ? *p : make()` on class objects gets no branch count in clang 18: choose between pointers, dereference after.
- Compare the *disassembly* of the hot path before and after: `llvm-objdump --disassemble-symbols=`, count instructions, calls, spills.

**Hot list for `-O2` of lifted code:** from samples of all threads on the console (`examples/sampler/`, `tools/analysis/samples.py`, `tools/lift/hot_list.py`): 4,157 functions = 96 % of the lifted code's time. A list from another platform had covered 73 %.

## 12.6 Link and checks

1. Link once. List undefined dynamic symbols. Weak ones that no module exports: link again with `--defsym=name=0`. Strong ones: stop, they would be null calls at run time.
2. `.bss` = Σ (memsz − filesz) of writable segments: stop above 176 MB.
3. `PT_TLS` size (every thread carries it: 34 KB here) and alignment ≤ 32.
4. Section sizes against the last build: a program 30 MB larger has false entries (chapter 4.2) or lost `--gc-sections`.
5. Build id, version, driver revision, translator stamp into a string that the title logs first.

`tools/build/elf_report.py` does 1 to 4 for any ELF. A trial link with yesterday's lifted objects takes a minute and finds missing names before a long build.

`--wrap` list and why: [reference/radv-gfx1013.md](../reference/radv-gfx1013.md) section 7. To check that a wrap catches calls inside the archive: `llvm-objdump -dr` of the member, look for a relocation to the name. If there is none, the call was resolved inside the object.

## 12.7 The same bytes twice

Sort by code point (`LC_ALL=C`), write `\n`, no dates, no absolute paths, no hash-order iteration in generators, archive members in list order. Then a difference between two machines is a real difference. `tools/build/compare_jobs.py` compares the job lists of two builds.

## 12.8 Stamps

| Stamp | Over | If it changes |
|---|---|---|
| translator | sources that can change a translated shader | all users of the build translate again (75+ min): the build says so and stops until confirmed |
| lean pass | its version number | only pipelines whose code changes |
| lift | lifter sources, patch list, hot list | lifted files that differ are compiled |
| driver | archive's hash | all pipelines are compiled again |
