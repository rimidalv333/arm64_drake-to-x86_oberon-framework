---
name: hunt-crash
description: Find the cause of a crash, a GPU hang, a freeze or a title that closes by itself on the PS5. Use when a log ends abruptly, the console resets, "GPU hang" or "page fault" appears, or the title dies after some minutes.
---

# Crash, hang, freeze

## First: which kind?
| Sign | Kind | Go to |
|---|---|---|
| crash record with registers | CPU crash | A |
| watchdog line, no finished submission for 3 s; console resets | GPU hang | B |
| "page fault" of the GPU | memory freed or reused too early | C |
| memory guard lines, free memory low, title closed cleanly | out of memory | skill `keep-memory-safe` |
| picture stands, sound goes on | a thread waits for ever | skill `bring-up-host` |
| never starts | loader, start-up order | docs/14 section 14.1, docs/08 sections 8.1 and 8.2, `tools/build/elf_report.py` |

## A. CPU crash
1. Name the addresses with the unstripped ELF **of that build** (its hash is in the log's first line).
2. In a lifted function: which guest address, which object did it follow, who made that object? An empty entry in a list is common.
3. In the driver or renderer: what was destroyed shortly before?
4. The same place each time: logic. Different places: memory overwritten or reused; think C.

## B. GPU hang
1. The watchdog's dump: last passes, last program, last barrier.
2. Known ones first: native mesh shaders, the NGG path (reference/radv-gfx1013.md section 1). GE, PA, SC, DB, CB busy with idle texture units is the NGG one.
3. Halve: skip passes, then draws, then programs. One run each. Keep the list of what was ruled out.
4. Compare with the open driver's workarounds for this GPU generation.

## C. GPU reads what is gone
1. Who freed it, and what told them it was no longer in use? Do not trust "the fence says so" blindly: on this platform the count of finished work itself was once broken (reference/radv-gfx1013.md section 3).
2. Add a two-frame delay to one kind of free after another. The crash rate tells which.
3. Client `CPF` in the fault: the front end prefetched the end of a buffer that was just freed. Hold freed driver memory 20 ms more.

## Rules
- After minutes and at random: look for races and counters, not at settings.
- One crash is a hint, three are evidence. Say which you have.
- Before the user tests again: a log line that will confirm or kill the theory.
