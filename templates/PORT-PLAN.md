# Port plan: <plain working name, not the title's>

**In one sentence:** what it is, how far it should get, by when.

## Score (docs/03)
| # | Line | Points | Evidence, or "guessed" |
|---|---|---|---|
| 1 | frame rate on the original | | |
| 2 | draws in a busy frame | | |
| 3 | mesh programs | | |
| 4 | memory | | |
| 5 | engine | | |
| 6 | shader programs | | |
| 7 | CPU threads | | |
| 8 | JIT or downloaded code | | |
| 9 | online features needed | | |
| 10 | ray tracing, ML upscaler | | |
| | **Sum** | | |

## Census
Modules, instructions, functions, jump tables, special forms (`tools/lift/elf_census.py`). Imported SDK families: N functions, M already answered by the base project (reference/sdk-surface.md). Shader programs by stage; pointer loads, matrix instructions, mesh stages. Formats and graphics calls not met before.

## Base
Project, commit, license, what is taken, what is written anew. Lifter, host, renderer, driver build.

## The five riskiest unknowns
| Unknown | Cheapest experiment | Result that stops the project |
|---|---|---|

## Done means
Resolution, frame rate, an hour without a crash, features that may be missing.

## Not done
What this port will not do.

## Phases and dates (docs/16)
