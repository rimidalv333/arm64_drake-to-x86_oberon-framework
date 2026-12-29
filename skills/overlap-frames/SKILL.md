---
name: overlap-frames
description: Let the title's CPU frame, the replay thread and the GPU work on different frames at the same time, in the order the original console guarantees - the largest single step towards 60 fps. Use when game time + replay time + GPU waits add up instead of overlapping, or when overlap causes flicker, garbage interface, flashing exposure or shadows.
---

# Overlap in the console's order

Read docs/09-native-60.md 9.4 completely. `tools/analysis/frame_model.py` tells what to expect from your numbers.

## 1. Read the title's frame loop
1. Log for some frames, with time and link register: submits, fence syncs, sync waits, event signals and waits, acquire, present, invalidate calls.
2. Name the points: which fence does the main thread wait for (frame N−1 or N−2)? What runs between that wait and the signal that lets the next command buffers start? Which reads of GPU results happen where, and does their data carry a frame number?
3. Open the lifted functions around those link registers. List the jobs in the "GPU is idle" block.

## 2. Change the answers, one switch each
1. The wait returns when the frame is *recorded*; the GPU part is owed.
2. The owed wait is paid at the first write of data the GPU may still read. Find those places by write marks on pages that the frame in flight has bound; patch them or pay at the end of the block.
3. Pages written in the idle block and bound by the frame in flight: learned, then bound as copies.
4. Reads of GPU results: never wait for something newer than the title has waited for. Give the last complete copy.
5. Interface draws (no depth target): copies at record time.
6. Frames under ~1,000 draws: the old way.

## 3. Test for what breaks first
Interface text and icons, exposure (brightness steps), shadows and culling at a distance, glow and lens effects, water, a menu opened and closed, a cutscene, a load. Ten minutes each with counters: owed waits and their ms, guarded pages, copies a frame, reads answered from an old copy.

| Seen | Missing |
|---|---|
| garbage icons, one frame old text | 5 |
| brightness steps | an empty result was used: repeat the last values |
| distant shadows flash | N−1 and N−2 mixed |
| single objects at an old place | a page not learned: look at pages written *before* the wait |
| GPU fault | memory freed at "recorded" instead of "done" |

## 4. Then the waits on your own side
Submit and present on their own thread, nothing on the replay thread that can block. Main thread's wait at the frame's end should be under 0.3 ms.
