---
name: assess-title
description: Judge whether an NS2 (ARM64) title can become a native base PS5 port, and write the plan. Use before any code is written, when someone asks "could this game be ported", "will it reach 60", or starts a new port.
---

# Assess a title

Goal: a score with evidence, the riskiest unknowns, and a plan of one page. Not an opinion.

The framework lies two folders above this file (`docs/`, `tools/`, `templates/`).

## Before you start
- Needed: a decrypted dump of the user's own copy and a console that runs homebrew. How to get either is outside this framework.
- Ask at most once for what is missing: the executable modules' paths, the frame rate on the original console, and what "done" means for them.

## Steps
1. Read docs/03-feasibility.md. Only that; docs/02 if you need hardware numbers.
2. Census of the code, for each module:
   `python3 tools/lift/elf_census.py <module.elf> --imports --decode --json census.json`
   (a flat image: `--raw --base <hex>`). Note: instructions, functions, jump tables, "what that means", imported families.
3. Compare the imported families with what the base project's host layer already answers. The rest is work: count it.
4. Shader side, if the title's archives can be read: scan for the control section's magic (reference/guest-shaders.md section 1); count by stage, mesh and task stages, programs with matrix instructions or pointer loads.
5. Memory: the largest pools the title asks for at start, if known. Add 2.5 to 3.5 GB for driver, textures and pipelines.
6. Fill the ten lines of the scorecard. Each line gets its evidence, or "not known, guessed as 1".
7. Rough frame times: `python3 tools/analysis/frame_model.py --game .. --draws .. --gpu ..`. Say that it is a model.
8. Write `templates/PORT-PLAN.md` filled in: score, base project and its license, five riskiest unknowns each with the cheapest experiment that settles it, what done means, what will not be done.

## Say plainly
- A zero for JIT code or needed online services ends it, whatever the sum.
- Under 9 points: 30 fps is the honest goal.
- What you could not find out.
