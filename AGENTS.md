# Start here if you are an AI

Framework for turning an ARM64 title of the NS2 generation (**guest**, SoC "Drake": 8 × Cortex-A78C, Ampere) into a native x86-64 program for the **base PS5** (**host**, SoC "Oberon": 8 × Zen 2, GFX10.1.3), at a native 60 Hz. Code is lifted to C ahead of time, the OS is answered at SDK level, graphics calls are recorded and replayed as Vulkan through RADV. All measured numbers come from one finished port, the *reference title*.

It holds knowledge, tables, tools and small tested code. It does not hold a title, a lifter or a renderer.

## What to read for which task
Read what the task needs (42,000 words in all). `reference/` is for looking things up, `docs/` explains.

| Task | Read | Skill |
|---|---|---|
| How it all fits together | docs/00, docs/02 | |
| Can this title be ported? | docs/03, docs/02 2.5 | `assess-title` |
| Lift, jump tables, first boot | docs/04 | `bring-up-lift` |
| One instruction form | reference/a64-to-zen2.md, `examples/a64_forms/` | `add-instruction` |
| OS function, hang, sound, files | docs/05, reference/sdk-surface.md | `bring-up-host` |
| Graphics call, state, format, texture storage | reference/gga-to-vulkan.md, docs/06 | `implement-gga-call` |
| Shader wrong, slow or refused | reference/guest-shaders.md, docs/07 | `debug-shader` |
| Wrong picture, cause unknown | docs/14 first (14.8: by picture) | `fix-wrong-picture` |
| Crash, GPU hang, freeze | docs/14, reference/radv-gfx1013.md | `hunt-crash` |
| Below 60 fps, stutter | docs/09, **docs/15 before proposing anything** | `speed-up-frame` |
| Stages take turns, waits | docs/09 9.4 | `overlap-frames` |
| GPU time, barriers, passes | reference/radv-gfx1013.md, docs/09 9.7 | `profile-gpu` |
| Memory, blurry textures, closes | docs/10 | `keep-memory-safe` |
| Console calls, threads, display, pad | reference/console-calls.md, docs/08 | |
| Upscalers (Sony's QSSR too), HDR, frame generation, movies | docs/11 | |
| Build, link, compiler profile | docs/12 | `carry-profile` |
| A log from the console, sampling, GPU timing | docs/13 | `read-run-log` |
| Any change to the code | docs/17 | `make-safe-change` |
| Plan a whole port | docs/16 | |
| Work with the human, hand over | docs/19 | `write-handover` |
| A word you do not know | docs/18 | |

Skills are `skills/<name>/SKILL.md`: short procedures. If your program does not load them by itself, open the file and follow it. `FRAMEWORK.md` holds docs and reference in one file for chats without folders: do not read both.

## Numbers to keep in mind
**CPU.** 3.2 GHz. Title: logical CPUs 0-12, 0-7 on CCX0, 8-12 on CCX1, 4 MB L3 each, not shared. Miss 146 to 171 ns. Two arithmetic vector pipes. No AVX-512, no VNNI, `pdep/pext` slow. Priorities 256 … 767, lower wins, strictly.
**System calls.** `clock_gettime` 0.8 µs, `mprotect` 26-43 µs, `munmap` 40-54 µs, fault + commit 35 µs, file write up to 60 ms, 64 KB read 0.5 ms.
**GPU.** 36 CUs at 2.23 GHz, 32 KB instruction cache a WGP, 4 MB L2, coherent back ends. No mesh stages, ASTC, D24, DCC, VRS, INT8 dot product. NGG hangs: `RADV_DEBUG=nongg`. Any write in a barrier's source access flushes L2.
**Memory.** 12,016 MiB direct for the title. Reserve 768 MB. Texture arrays ≤ 1,536 texels, single textures ≤ 2,048. `.bss` ≤ 176 MB, TLS alignment ≤ 32. Units of 64 KB, imports of 2 MB, 2 MB lines for heaps.
**Frame.** 16.68 ms at 59.94 Hz. Title, replay and GPU must *each* fit and overlap. Replay 4.4 µs a draw is excellent, 8 is where a correct renderer starts.

## Assumptions that are wrong here
- Desktop Zen 2 figures for FPU and L3. Linux costs for clocks, files and `nice`.
- The driver's own idea of the GPU (GFX10.3). Its L2 flushes are needed. Its "completed" counter is right.
- Task and mesh storage tables follow at 0x610/0x710 (they are at 0x670/0x770). Mesh draws start at 0. A negative viewport height needs a flipped front face.
- `minps` is `FMIN`. `V` by the xor formula is as fast. Exclusives need a lock.
- A PC profile shows what is hot on the console.

## How to work
1. **Look it up:** symptom in docs/14, idea in docs/15, table in reference/.
2. **Run something:** an instruction against the emulator, a shader in software Vulkan, a rule in a header with a test. Code that never ran is a guess.
3. **Evidence in files, summaries in your head:** logs through `tools/analysis/`, never whole. Never open a lifted C file whole.
4. **Work in a copy,** install in one step with a backup (`tools/edit/safe_install.py`). Delete nothing.
5. **One change, one switch, one log line, one number** that shows it works.
6. **One run on the console answers several questions:** 15 to 40 minutes of the human's time each.
7. **Files under the translator's stamp are frozen** (docs/07 7.4). Improvements go behind the cache.
8. **No experiments that can take a console down:** texture limits, reserves, `.bss`, `param.json` (docs/10).
9. **Say what is measured, concluded, guessed.** Answer briefly: result, evidence, next step.

Scope: the framework starts at a decrypted dump of the user's own copy and a console that runs homebrew. Getting either is not covered. A title's code, shaders and data stay on the user's machine.

## Adding to this framework
Symptom → cause → fix (docs/14), idea → why not (docs/15), a row in a reference table, a number with its origin, an example with a test. Generic words: guest, title, GGA. Then `python3 tools/docs/bundle.py . FRAMEWORK.md && bash tests/run_all.sh`.
