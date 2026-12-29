---
name: carry-profile
description: Keep the compiler's profile (PGO) useful after source changes without recording it on the console again. Use when functions of the renderer or of lifted code changed, when clang warns that profile data is out of date, or when a change made the hot path slower for no visible reason.
---

# Carry a compiler profile over

A function whose flow changed has another hash. Clang drops its record and builds it as if it never ran: small, slow, not inlined. On a hot path that can cost more than your change gained.

1. Keep a checkout of the sources the profile was recorded with, and both trees' `compile_commands.json`.
2. `python3 tools/pgo/carry.py --old OLD/compile_commands.json --new NEW/compile_commands.json --profile old.profdata --out new.profdata --report changed1.cpp changed2.cpp`
   Name every changed source, and the sources that include a changed header with inline functions.
3. Read the report: hottest first, how many counters were guessed. A hot function with more than a third guessed, or a hot new one without any record, deserves a look: is the new branch rare or usual? Edit the numbers in the text form if you know better.
4. Check: compile one changed file with `-Wprofile-instr-out-of-date -fprofile-instr-use=new.profdata`. No warning.
5. Ship the new profile **with** the sources. Note in the development log that it is carried, not recorded, and how much was guessed.
6. Record again on the console when guesses pile up.

Needs clang and llvm-profdata of the version that recorded it. Lambdas get other numbers when one is added before them: the tool sorts that out.
