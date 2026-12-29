---
name: bring-up-host
description: Implement or fix the host layer that answers the title's OS and SDK calls on the PS5 (threads, locks, events, time, files, saves, audio, input, video decoding). Use when a title stops at a stub, hangs at start, waits for ever, loses sound, or a missing SDK function has to be written.
---

# The host layer

Read docs/05-host.md for the machinery and reference/sdk-surface.md for what each family must answer. Priorities and cores: docs/08 section 8.3. Console calls: reference/console-calls.md.

## A title that stops or waits
1. Log: the last calls before it stops, and every generated stub's first call. The last stub named is the first suspect.
2. For a wait: which object, who should signal it, did that thread start, is it itself waiting? Draw the chain.
3. Typical causes: one function of a type replaced and its sibling still lifted; owner handle or current thread missing in the thread region (+0x110, +0x1F8); a stub returned 0 where a handle or "ready" was expected; a condition variable signalled between check and sleep; the vsync event is a sleep, not a clock; a manual-reset event treated as auto-reset.

## Writing a function
1. What does the title do with the result? Read the lifted caller. That tells more than any description.
2. Write a behaviour note (`templates/BEHAVIOUR-NOTE.md`): inputs, outputs, errors, blocking, order, who may call it at the same time.
3. Implement at the level of the SDK's public function, not of the kernel.
4. Answer the same way each time. "Not available" must be the error the title expects.
5. Test it in the PC build with threads: many writers, many waiters, ThreadSanitizer.

## PS5 traps
- A write call into the title's folder takes up to 60 ms whatever its size: collect, then one `write()`, on a thread that nobody waits for.
- `clock_gettime` is a system call (0.8 us), `mprotect` 26 to 43 us, `munmap` 40 to 54 us.
- Lower priority numbers are more important, and strict. A new thread gets a written reason for its number and its cores.
- Guest stack sizes are for guest code. Give the host thread its own large stack.
- `yield` in a spin loop burns a core in the kernel. Spin a little on the word, then sleep on it.
