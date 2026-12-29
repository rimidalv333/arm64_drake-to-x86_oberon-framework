---
name: fix-wrong-picture
description: Find out why something is drawn wrongly in a replayed renderer - black, white, see-through or missing objects, flicker, flashes, wrong light, broken shadows, garbage interface, smearing with an upscaler. Use for any visual bug report, screenshot or video.
---

# A wrong picture

First look the symptom up in docs/14-symptoms.md. Most have happened before. Section 14.8 lists wrong assumptions about formats and calls by the picture they give. docs/06 and docs/07 explain the parts.

## 1. Describe it exactly
From the screenshot or video, before any theory:
- What is wrong: colour, light, place, missing, too much?
- When: always, every other frame, every Nth, only the first time, only after minutes, only on turns?
- Where: one object, one material, one place, everywhere? With which settings?
- Since which version? What changed there (`tools/build/compare_jobs.py` on two trees)?

## 2. What the pattern says
| Pattern | Look at |
|---|---|
| everything of one kind is black or gone | an address that reads zero: pools outside the shaders' page-table windows (docs/07 7.2, `examples/guest_pointers/`) |
| every other frame | two buffers, one of them stale; a cache that checked only part |
| every 3rd or 4th frame | jitter of the upscaler |
| the first look only | pipeline or texture not ready: the prepared list |
| only after minutes | a counter that breaks, memory reused too early (reference/radv-gfx1013.md section 3, `examples/progress_counter/`) |
| single frames, at random | a race between the title's writes and the replay or the GPU (docs/09 9.4) |
| one place | one program or one resource: skip programs by hash |

## 3. Narrow it down with what the port has
In this order, cheapest first: switches off (halve them), program filter by hash, frame dump with every draw's state, shadow run (fast and slow way side by side), the PC build with the validation layer.
One question for each console run. Say before the run what each result would mean.
One program left: skill `debug-shader`. State wrong at a draw: skill `implement-gga-call`.

## 4. Fix
- The cause, not the symptom. A cap or a clear that hides it comes back elsewhere.
- Behind a switch, with a log line that proves it is active (skill `make-safe-change`).
- Never edit files under the translator's stamp (docs/07 7.4). Work on the finished SPIR-V or around it.
- Write down what was ruled out: it saves the next person those runs.
