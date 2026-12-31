---
name: keep-memory-safe
description: Keep a title inside the base PS5's 12 GB - out-of-memory closes, consoles that crash or restart, memory that sinks over a session, blurry textures for lack of room, or any change that takes more memory. Use before raising texture sizes, budgets, caches or resolutions.
---

# Memory

Read docs/10-memory.md. A shortage here is not an error code: it closes the title or takes the console down.

## A change that takes memory
1. How much, worst case, and when (at an area's load?).
2. The back-off first: it asks for the free room before it takes, and steps down under the 768 MB reserve. `examples/memory_guard/` has the rules and a test that plays the bad cases.
3. Hard limits stay in code, not in settings: texture arrays at most 1,536 texels (single textures 2,048), dedicated allocations only while memory is short, `.bss` under 176 MB.
4. A log line with what it holds.

## A report "it closed" or "it gets blurry"
1. Memory lines of the log: lowest, trend, what grew (title pages, driver, heap, textures).
2. Falls in one step at an area change: the first frames take 400 MB. Was the free number old? Did the reserve go first?
3. Sinks slowly: something is only ever added. Uses that are never let go, pipelines of old areas, imports that pin whole blocks.
4. Enough free, yet refused: fragmentation. Look at the largest free piece; short-lived images among long-lived ones.

## Never
- Try a larger limit on a user's console "to see". Two such tries took consoles down.
- Remove a guard because it fired. Find out what it saw.
