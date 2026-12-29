---
name: write-handover
description: Write down the state of the project so that a person or an AI with no memory of it can go on - at the end of a session, before a long pause, or when asked for a handover, summary or "bring the next AI up to speed".
---

# Handover

The reader knows nothing and has little time. The test: could they do the next step without asking?

Use `templates/HANDOVER.md`. In this order:
1. **Where things stand, in five lines.** What works, what is being done, what is the very next step.
2. **Rules that must not be broken**, word for word, with the reason.
3. **State of the tree:** branch, last commit, what is changed and not committed and why, where the backups are.
4. **What was seen working on the console**, in which build and log. What was only checked on the PC. What was not checked.
5. **Open questions**, each with what is known, what was ruled out, and the cheapest next experiment.
6. **How to:** build, install, test, read a log. Commands that work, not descriptions.
7. **Where things are:** files, notes, tools.

Rules:
- Rewrite the old one, do not append to it. Keep the old file under its date.
- Facts with their source. No "should work".
- Check every command and path in it once before you hand it over.
