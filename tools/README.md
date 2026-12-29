# Tools

Python 3.9 or newer, nothing to install unless a line says so. Each prints its help with `-h` (or without arguments). They work on any title and any port: paths and log formats are arguments.
`bash tests/run_all.sh` runs every one of them on made-up data; read it as a list of examples.

| Before a port | |
|---|---|
| `lift/elf_census.py` | what is in an ARM64 module: instruction groups, atomics, pointer authentication, jump tables, functions, imported SDK families. `--decode` needs capstone |
| `analysis/frame_model.py` | game, replay and GPU milliseconds in: fps for three frame structures out, and what a millisecond less in each stage would give |

| Reading a run | |
|---|---|
| `analysis/run_summary.py` | a log on one screen: fps by draw count, cost of a draw, who holds the frame, slow frames, memory. Two logs: side by side |
| `analysis/patterns.json` | the regular expressions it uses. Copy and adapt for your log format |
| `analysis/frame_times.py` | pacing from a per-frame CSV: percentiles, refreshes a frame stayed, hitches by cause |
| `analysis/samples.py` | names the samples of `examples/sampler/`: self time and time with callers |
| `analysis/timeline.py` | a frame in slices: who works, who waits, and what the main thread waits for |
| `analysis/pace_sim.py` | a frame cap, a queue and a screen on paper: shows why 60.00 is not 59.94 |
| `lift/hot_list.py` | the functions worth `-O2`, from samples; how much an old list really covers |

| Changing code | |
|---|---|
| `edit/apply_edits.py` | exact text edits that refuse when the place is not unique. All or nothing |
| `edit/cut_function.py` | cuts real functions out of a real source for a test |
| `edit/safe_install.py` | puts a change into a working tree with backup, checksums and a way back |
| `build/check_files.py` | compiles chosen files with the build's own flags (`compile_commands.json`), objects elsewhere |
| `build/compare_jobs.py` | what differs between two trees' compile lists |
| `build/source_list.py` | explicit source lists; names files left over from an older state |
| `build/stamp.py` | pins a hash over files that must not change by accident |
| `build/elf_report.py` | limits a console sets: zero-filled data, thread-local alignment and size, new imports; largest symbols |
| `pgo/carry.py` | carries clang profile records over to changed functions. Needs clang and llvm-profdata |

| Shaders | |
|---|---|
| `shader/spv_stats.py` | instructions as inlined, pointer loads, sign flips, loops for many SPIR-V modules, weighted by use |
| `shader/spv_to_header.py` | SPIR-V to a C array |

| This folder | |
|---|---|
| `tools/docs/links.py` | dead links and headings in Markdown |
| `tools/docs/bundle.py` | writes `FRAMEWORK.md`: docs and reference in one file |

## The samples' file format
`# place <n>` begins a place. `<count> <thread> 0x<offset> 0x<offset> ... | <outermost callers>`: offsets from the program's start, the instruction first, then its callers. `~d <moments> <ms>`, `~t <thread> <codes>` (three characters a moment: which line of that thread), `~m <mark> <codes>` (how often a mark had been passed).
