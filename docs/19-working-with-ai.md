# 19. Running such a project with an AI assistant

On the reference port, assistants did most of the reading, writing and measuring, from "hangs on the first 3D frame" to a native 60. What made that work:

## 19.1 Who does what

| Human | Assistant |
|---|---|
| has the dump, the console, the decisions | reads, measures, writes, tests, explains |
| plays, watches, says what they *saw* | reads logs, says what they *mean* |
| builds and installs | prepares changes so that a build has the best chance |

## 19.2 Give it the right text, not all text

| Kind | Size | Way in |
|---|---|---|
| lifted C | 1.4 GB | never open a file. Function by address: index `address → file, offset`, print that function and the guest's disassembly beside it |
| renderer, host | 100,000+ lines | `grep` for the setting, the log text or the Vulkan call; read ±80 lines; then callers |
| logs | 5-50 MB | `tools/analysis/run_summary.py`, then the window of time that matters |
| samples | 100,000 | `samples.py`: top 40 self, top 40 with callers, one function by address |
| frame dumps | thousands of draws | a table (draw, program, targets, counts, hash of the target after it), pictures only for the suspects |
| driver | 300,000 lines | the function names in [reference/radv-gfx1013.md](../reference/radv-gfx1013.md) are entry points for `grep` |

## 19.3 Memory between sessions

Keep outside the source tree: `HANDOVER.md` (the state for somebody who knows nothing, rewritten each time), `SESSION-<date>-<topic>.md` (done, measured, ruled out, appended *while* working), and the rules that must never be broken, word for word, at the top of both. In the tree: a development log with a section for each change.

## 19.4 Working rules that paid off

- **Work in a copy**, check there, install into the real tree in one step with backup, checksums and restore (`tools/edit/safe_install.py`).
- **Exact edits with a uniqueness check** (`tools/edit/apply_edits.py`): they refuse when the place is not what was expected.
- **Run something.** A rule is a header with a test; a shader runs in software Vulkan; an instruction runs against an emulator. A claim about code that was never executed is a guess.
- **One build answers several questions:** switches, the lever test, counters for each hypothesis.
- **Numbers with their origin:** measured, estimated, read somewhere.
- **Break your own change** before the human does.
- **No quiet growth of scope.** Something else looks wrong: note it, do not fix it in the same change.

## 19.5 Typical failures

| Failure | Guard |
|---|---|
| fixes the named symptom, misses the regression it causes | switch, self-check, the ten places |
| believes a comment or an old note over the code | code, then log, then notes |
| writes Vulkan by the book where this driver differs | [reference/radv-gfx1013.md](../reference/radv-gfx1013.md) first |
| assumes desktop Zen 2: four FPU pipes, 16 MB L3, fast `clock_gettime` | [chapter 2](02-oberon.md) first |
| edits a stamped file "just a little" | stamp check in the build, a line in every handover |
| uses a header or call that exists on Linux only | compile check with the console's flags |
| claims a cause from one log line | chapter 13.7 |
| optimises what a PC profile shows | samples from the console |
| deletes while tidying up | move to `_to_delete/` |

## 19.6 A good request

```
Read AGENTS.md, then HANDOVER.md.
Build under test: 1.4.0 (first line of the log).
What I saw: in the second town at night the lamps go dark every other frame when a text box is open.
Files: town2.log, a video of 10 s.
Want: the cause and a fix behind a switch. Do not touch stamped files. I can test tonight, once.
```
