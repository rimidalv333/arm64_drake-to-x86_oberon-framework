---
name: make-safe-change
description: The routine for every change to a console port's source - backup, off switch, tag, log line, checks without the console, installing into the user's tree, notes. Use whenever code of the port is edited, a fix is prepared for testing, or files are installed into a working folder.
---

# A change that can be tested once and taken back

## Before
- [ ] Is the user building from this tree now? Then not now.
- [ ] Is the file under the translator's stamp? `python3 tools/build/stamp.py check <list> <pin>`. If so: another way, or ask.
- [ ] Work in a copy, not in the user's tree.

## The change
- [ ] One purpose. Something else that looks wrong gets a note, not a fix.
- [ ] A tag of two to six characters, the same in code, setting, log and notes.
- [ ] A switch, read once at start: `NAME=0` brings the old way back without a rebuild. The default is what you would ship.
- [ ] One log line at start ("on"/"off"), one number that shows it works.
- [ ] Edits as exact texts: `tools/edit/apply_edits.py` refuses when the place is not what you think.

## Check without the console
- [ ] `tools/build/check_files.py` with the build's own flags.
- [ ] Trial link with the last build's objects, then `tools/build/elf_report.py`.
- [ ] Rules and threads: a test on the PC. Cut the real function out (`tools/edit/cut_function.py`), test it against a simple model, plant a mistake and see it found.
- [ ] If the build itself changed: from an empty folder, over the last state, over an old one.
- [ ] `tools/build/compare_jobs.py`: does it rebuild three files or three hundred? Tell the user.

## Install
- [ ] `tools/edit/safe_install.py plan`, `install`, `check`. It backs up, verifies, and can restore.
- [ ] Nothing deleted: moved into the backup.

## Hand over
- [ ] What it does, how to switch it off, what to look at in the test, how long the build takes. Five lines.
- [ ] Development log: what, why, measured, ruled out (`templates/CHANGE-NOTE.md`).
