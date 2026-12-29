---
name: speed-up-frame
description: Raise the frame rate or remove stutter of a native port on the base PS5 - find the pacemaker (game threads, replay thread, GPU), pick the next worthwhile change, avoid known dead ends. Use for "below 60", "drops in busy places", "GPU too slow", hitches, or when somebody proposes an optimisation.
---

# Speed up a frame

Read docs/09-native-60.md for the method and docs/15-dead-ends.md before proposing anything.

## 1. Who sets the pace?
From a log (skill `read-run-log`), at the draw counts where the target is missed:
- **GPU longest** -> skill `profile-gpu`, docs/09 9.7.
- **Replay longest** -> 9.5: time a draw. Over 8 us: something is wrong. 5 to 8: memo tables, look-ahead, short way for similar draws, clock calls. Under 5: near the floor, fewer draws or better locality.
- **Neither** -> waits. Sample all threads at the same moments (`examples/sampler/`, `tools/analysis/timeline.py`). The list "alone at work while main waits" is the critical path.
- **Averages fine, feels bad** -> pacing: `tools/analysis/frame_times.py`, `tools/analysis/pace_sim.py`.

## 2. Is the structure right?
If game, replay and GPU still run one after the other, nothing else matters: skill `overlap-frames`. `tools/analysis/frame_model.py` shows on paper what overlapping gives with the numbers of this title.

## 3. Choose
- Write down what the change should give in ms, and from which number that follows.
- Prefer removing a wait over speeding up work, and speeding up what runs for every draw over what runs once.
- Look for the idea in docs/15. If it is there, stop or say what is different this time.

## 4. Do it
Skill `make-safe-change`. In addition:
- One change, one switch, one number in the log that proves the effect.
- A risky shortcut checks itself while people play: `examples/self_check/`.
- New threads: priority and cores chosen on purpose (9.8).

## 5. Judge
Same buckets, same place. Did the pacemaker change? Then the next step is another one. No gain: take it out, and add a line to the dead ends with the numbers.
