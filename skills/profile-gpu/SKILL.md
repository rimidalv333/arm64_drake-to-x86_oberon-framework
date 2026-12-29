---
name: profile-gpu
description: Find where GPU time goes on the PS5's gfx1013 and cut it - passes, programs, barriers, pass breaks, idle gaps between submissions, mesh and compute batches. Use when the GPU sets the pace, when it idles although work exists, or before any change to barriers, passes or compute shaders.
---

# GPU time

Read reference/radv-gfx1013.md sections 2, 3, 6 and docs/09-native-60.md 9.7.

1. **Busy or idle?** Timestamps at both ends of each command buffer. Sum of gaps in a frame. Split a gap: nothing was handed over (replay late) or handed over and started late (kick thread). Over 1 ms idle at a missed target: fix that first, it is free.
2. **Passes.** Top ten by time, with targets, size, draws, load and store. Two passes with the same targets in a row: why was it cut? Reasons by count: compute in between, copy, target sampled, barrier.
3. **Programs.** A few a frame in turns, both ends serialised, × draws. Beside them: instructions, VGPRs, spills, code bytes.
4. **Barriers.** Count by (source, destination, reason). For each kind: what was written, by whom, does it go through L2? Only the command processor and the CPU are outside it.
5. **Choose** by ms, not by beauty:
   | Finding | Do |
   |---|---|
   | many full barriers | no source access; keep one behind copies and at the end |
   | passes cut by compute | hoist or batch the compute in front of the pass |
   | indirect draws one by one | headers by one compute, batches of 16 |
   | compute with loops over a tile | one invocation a pixel, shared memory, two lines of cache a group |
   | a program with thousands of instructions | skill `debug-shader`, "Slow" |
   | full-screen passes back to back | merge, or half size where the title already blurs |
   | fill rate at 1440p | dynamic resolution by GPU time only |
6. **Prove it:** same scene, the lever test (docs/13 13.2): off, on, off, on. A gain under 0.2 ms that needs a new class of hazards is not worth it.
7. Look again who sets the pace. Often it is the replay now.
