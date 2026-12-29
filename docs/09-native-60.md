# 9. The road to a native 60

Goal: the title at its own 60 frames a second on the base PS5, with no made-up frames. All numbers come from one finished port (the *reference title*: an open-world action adventure, 1,500 to 4,600 draws a frame) unless a line says *estimate*. Use them to judge your own, not as promises.

## 9.1 The budget

A frame has 16.7 ms. Three things run through it, and **all three must fit at once**:

| Pacemaker | What it is | Reference title, busy places, at the end |
|---|---|---|
| The game | its own threads: simulation, culling, jobs, recording GGA commands | 6 to 16 ms on its main thread and 5 workers |
| The replay | one host thread that turns the recorded GGA stream into Vulkan calls | about 4.4 µs a draw: 9.6 ms at 2,000 draws, 15.9 at 4,600 |
| The GPU | everything drawn | 12 to 14.5 ms |

When each is near 16 ms, speeding up one of them gives almost nothing. Early on, one is far over: work on that one. Later you go round all three again and again.

`tools/analysis/frame_model.py` plays this through with your own numbers.

**First law:** a frame is as long as its longest chain of things that wait for each other, not as the sum of the work. Look for waits before you look for slow code.

## 9.2 Where the reference title started and ended

Native frame rate by draws in the frame. Each row is a round of work, days apart.

| After | 1,000 to 2,000 draws | 2,000 to 2,600 | 2,600 to 3,300 | 3,300 to 4,600 |
|---|---|---|---|---|
| A correct, tuned, "one after the other" renderer | 42 fps | 40 | 36 to 39 | not reached |
| Present and submit on their own thread, barriers trimmed | 47 to 53 | 39 to 46 | 35 to 40 | |
| Game and replay overlapped in the console's order (9.4) | 52 | 37 to 42 (the game itself) | 42 to 46 | 42 to 46 |
| No GPU wait at the frame's end, faster lifted code (9.4, 9.6) | 60 | 60 | 55 to 57 | 49 |
| Look-ahead, short way for similar draws (9.5) | 60 | 60 | 57 to 60 | 51 to 57 |
| Better hot list, locks, 2 MB lines, GPU programs made leaner (9.6, 9.7) | 60 | 60 | 60 | 58 to 60 |

Before any of that, the same port ran at 30 with frame generation, and the common opinion was that 60 is impossible on this CPU. The three beliefs that were wrong:
1. *"The CPU is too slow."* The game's own CPU work was about 6 ms a frame. The rest was waiting.
2. *"The replay must be spread over threads."* Four attempts were all slower (chapter 15). One thread with warm caches wins.
3. *"The GPU is fine."* It was, until the CPU stopped holding it back.

## 9.3 Stage 0: correct first, then measurable

Do not start here with a renderer that still draws wrong things. You need:
- a **log line every 120 presents** with fps, draws, and the replay's milliseconds,
- fps **by draw-count bucket** (never compare averages of two walks),
- for each slow frame **who held it**: game, replay or GPU,
- an **off switch for every change**, read at start from a text file on the console. No rebuild to compare.

Chapter 13 has the formats. Without these four you will argue with noise.

## 9.4 Stage 1: let the game and the replay overlap

This is the largest single win: 8 ms and more a frame.

**The problem.** A simple replay runs *after* the game: the game records frame N, hands it over, then waits on the fence of the frame before, which the host signals when the GPU is done. The replay reads the game's memory in place (uniforms, vertices, descriptor pools), so the game must not change it meanwhile. Result: game time + replay time + GPU waits, one after the other.

**What does not work well:** copying everything the game may change ("snapshots"). It is correct if you are careful, but on the reference title it was 4,300 copies, 12.6 MB and 6,000 look-ups a frame: 4 ms of the replay's 20.

**What works: answer the game's calls in the console's order.** The game was written for hardware that has two frames in flight. It already knows what it may touch when. So:

1. Read the game's frame loop in the lifted code. Find: the fence wait, the block of CPU work right after it (things that may only change while the GPU is idle), and the event it then signals so the next frame's command buffers may start.
2. **Let the game go on when its frame is recorded** by the replay, not when the GPU is done.
3. The game signals the next frame. Only then make it wait for the GPU, and as late as possible: at the first place where the next frame writes something the GPU may still read. In the reference title these were five functions.
4. Pages the game writes in its "GPU is idle" block, although the frame in flight has bound them: **learn them at run time and bind copies of just those** from then on. There were about 20 pages.
5. Small frames (under about 1,000 draws) wait at once, as before. There is nothing to win and less can go wrong.

**The handshake**, for a title that works like the reference one. Frame N−1 has just been recorded by the title, N−2 is on the GPU:
```
title's main thread                        host's answer                                             replay, GPU
submit(N−1); fence F[N−1]                  number it, push                                           N−1's stream stops at "wait for event E"
sync_wait(F[N−2])                          return when N−2 is RECORDED; owed = F[N−2]
"GPU is idle" block, ~20 pages             note what it writes (write marks, window_begin/end)
signal(E)                                  push                                                      replay starts N−1 now, GPU still at N−2
simulates N …
first write of data the GPU may read       if (owed) wait_gpu(owed), owed = 0                        N−2 is done by now, nearly always
invalidate(range) before a CPU read        wait for the range's writer, but NEVER for a submission
                                           newer than the last fence the title itself waited for
```
```c
/* replay thread: which pages must be bound as copies */
on_bind(a, n, frame):        for (p in pages(a, n)) last_bound[p] = frame;
on_window_end(frame):        for (p in written since window_begin) if (last_bound[p] == frame - 1) guarded[p] = 1;      /* wrong once, right from then on */
bind_buffer(a, n):           return any_guarded(a, n) ? copy_to_frame_stream(a, n) : in_place(a, n);
```
How to find the places in the lifted code: log the link register of `sync_wait`, `signal` and the first `submit` of a frame, open the function around them, and list what the jobs between wait and signal store to (write marks tell you at run time).

**Reads of GPU results** (culling depth, exposure, visible-pixel counts) are the traps:
- The contract is "the results of frame N-2 are there, those of N-1 may or may not be". Things that must match carry their frame's number. Always give the older one, consistently. Mixing N-1 and N-2 by the GPU's timing makes distant shadows flash.
- **Copy a result right after the program that writes it** and hand the CPU the last complete copy. If there is no new copy, give **the last values again, never zeros**: an empty exposure meter makes the whole picture step in brightness. (743 of 40,000 reads had nothing new. Enough to see it.)
- If the game resets the result buffer after reading, let the GPU do the reset itself, in order.

**The interface is a special case.** The GPU draws it last; the CPU writes its data first in the next frame. With real overlap, icons and text turn into garbage, and panels that are drawn once and kept stay wrong. Draws without a depth target (interface, small pictures, full-screen passes) read copies made when they are recorded.

**Then remove the waits on your own side:**
- Submit on a thread of its own. On this platform `vkQueueSubmit2` does not return while the GPU is still at earlier work: 3 to 10 ms a frame were lost under a lock.
- Present from that thread too, right after the submit: 3.5 ms off the replay thread.
- Free memory, write files and compile on other threads. Always.

**Check:** log what the game waits for at its frame's end, in ms. It went from 3.5 to 5.7 ms down to under 0.3.

## 9.5 Stage 2: what one draw costs

From 8.4 to 4.4 µs a draw. In the order of what they gave:

| Technique | Why it helps | Measured or estimated |
|---|---|---|
| **A short way for a draw that is nearly the last one.** If program, pipeline class and render targets are the same, bind only the buffers and textures that differ and draw | in heavy scenes the program changes ~400 times among 3,500 draws | 0.41 µs a draw against 3.95 |
| **Extend it** to programs that follow pointers, and across changes of cull mode, depth bias, vertex format, viewport, scissor | those broke most runs | 4 to 6 ms of 19 in the heaviest place (*estimate*, confirmed in direction) |
| **Fetch ahead.** Note once what a program's draw touches. While making one draw, prefetch for the next | over half of the thread's time was the first look at something not in the cache; a miss is 150 ns | 2,550 → 2,100 ns for a made-up draw on a PC |
| **Memo tables** for program and pipeline look-ups, a few hundred to 4,096 entries, on the heap, with a one-entry "same as last time" in front | the state is hashed for every draw otherwise | −0.4 to −0.85 ms a frame |
| **Record into a ring for a second thread** that makes the driver calls. Let the ring go round in **256 KB**, not 8 MB | it stays in the L3 the two threads share | |
| **Pack a draw's descriptors** into one piece in that ring | | |
| **Your own clock from the time stamp counter** | `clock_gettime` is a system call here, 0.8 µs; 200 a frame, 3.4 % of the thread | |
| **Side work off the thread:** motion notes for the upscaler, looking for written pages, freeing | | 0.8 to 1.3 ms for the motion notes alone |
| **Clear less.** Do not zero 1.25 KB of handle state or copy 27 KB of saved state for each draw | | 32 → 15 ns for the handles |

**The short way, in order of its tests** (each a compare of words that sit in one or two cache lines):
```
same program serial?  same targets and pass open?  same state words except {cull, bias, stencil ref, viewport, scissor}?
same vertex formats?  no program part pending?     no uniform overlay over a changed range?
→ for each changed slot (bit mask from the bind ops):  buffer → {VkBuffer, offset}  from the import table, one-entry memo a slot
                                                       handle → descriptor           from the slot's version, one-entry memo a slot
→ push only those descriptors, set only the dynamic state that moved, draw
anything else → whole way, which also refreshes the short way's record
```
The record of a program (stages, descriptor list, pipeline memo, dynamic masks) is laid out for this path: 12 cache lines, fetched while the draw before it is made.

**Make shortcuts prove themselves.** The short way for similar draws compares its result with the whole way: the first 2,000 draws, the first 16 of each program, then one in 64, later one in 256 and 1,024. A difference is a line in the log; the third one turns the shortcut off for good. This let a very risky optimisation ship without a single wrong picture. `examples/self_check/` has it.

**When nothing large is left,** the profile is flat, the top line is 0.14 ms, and half of everything waits for memory. Then only fewer draws, better locality or a better compiler profile help.

## 9.6 Stage 3: the game's own lifted code

- **Find the hot functions on the console, not on a PC.** The list taken over from a PC version had 680 functions; samples of all threads on the console showed it covered 73 % of the lifted code's time. A list of 4,157 functions covered 96 %. Those are built at `-O2` with a profile, split into 16 files so that they compile side by side. The rest at `-O1`.
- **Registers and flags as C locals** in hot functions instead of loads and stores to a context struct. With it scalar floats kept in vector registers, one write mark for several stores to a page. 45 % fewer instructions, 41 % fewer memory operands in the functions counted, 0.83 of the time on a PC.
- **Host floats for guest floats** (no status flag bookkeeping), if your title does not depend on it. Test it: 9 of ~4,060 functions differed, in the sign or payload of a NaN or in denormals. One real trap: the compiler turns `x == 0.0` on bits that came from an integer into an integer test, which a denormal fails while the game has flush-to-zero on.
- **Splice in host `memcpy`, `memset`, `memcmp`, `strlen`, `strcmp`** at the entry of the guest's versions (`examples/fast_memcmp/`).
- **Job systems:** the guest's workers spin and yield. Let barriers wait on their mask word (a futex-like wait), spin 60 µs before sleeping. That alone gave 44 → 46.6 fps in one place.
- **Locks:** give each guest mutex a fixed index and keep its words in one cache line. Prefetch the mutex that was locked after this one last time. Big shared lists (recorded command buffers) go under many small locks by address.
- **Heap on 2 MB lines:** a cache-missing look costs 146 ns there, 171 on small pages. Worth it for the title's own heap, not for everything (it can double a heap's footprint).

## 9.7 Stage 4: the GPU

Measure by pass and by program before touching anything (GPU timestamps, a report every 600 presents).

- **Barriers.** The driver turns *any* write in a barrier's source access into a full L2 write-back. This GPU's colour and depth caches go through L2, so between passes it is never needed. 345 full barriers a frame were trimmed. Drop colour and depth flushes where nothing was drawn.
- **Passes cut in two.** Compute in the middle of a pass ends it. Batch the compute before the pass; resume the pass without a full barrier if its targets are the same and nothing it wrote is read. 115 of 212 passes only continued the one before.
- **Mesh shaders.** The base PS5 has none, so task/mesh programs run as compute (chapter 6). One at a time each cost a pass break, 8 barriers and ~60 µs. In batches of up to 16 with headers made on the GPU: 3.5 ms a frame in all, from about 9.
- **Your shader translator can be the bug.** Every pointer load tested its address against each of 2 to 70 storage buffers. With a page table alone one vertex shader went from 45,806 instructions to 2,976. A single such program was 15 of 25 ms in one room. Look at instruction counts per program, sorted by draws × cost.
- **Compute shaders you add:** a thread per 8×8 tile that reads its 64 places one after another misses the 4 MB L2 on nearly every read. One thread per pixel that shares through group memory is several times faster for the same result: 5.66 → 1.6 ms, 2.43 → 0.4, 1.61 → 0.11.
- **Dynamic resolution** as the safety net only: step down (never under 75 % of the output's lines at 1080p, 60 % at 1440p) only while the *GPU* is what holds the frame, and back up after. If it reacts to CPU-bound frames, you lose quality for nothing.
- Effects that hide 30 fps (motion blur) are pure cost at 60.

## 9.8 Threads and cores

The CPU has two clusters of 4 cores / 8 threads with **4 MB of L3 each**. Crossing between them is the hidden tax.

- Game threads on cluster 0. Replay thread and its recorder on cluster 1, **on neighbouring cores of the same cluster**, so the ring stays in their L3.
- Never pin renderer threads into the game's cluster at a high priority: −5 to −8 fps in light scenes, because they push the game's main thread off its core.
- **Priorities are strict.** A lower number is more important here. A service thread that wakes 20 times a second above everything else moves a game thread each time, which lands on the recorder's core, which then stalls the replay for 6 to 8 ms. Symptom: rare long waits on a ring that is almost never full. Give service threads cores of their own and a low priority, and raise it only in the emergency they exist for.
- The driver starts helper threads (it kicks the GPU, it flips the screen). They inherit the priority of whoever called first. Find them and place them on purpose.

## 9.9 Hitches

Average fps hides them. Log every frame over 25 ms with what it did. In the reference title they were, in the order found:

| Cause | Fix |
|---|---|
| Pipelines compiled when first drawn | everything seen once is prepared before play, notes of all sessions go into one list (chapter 7) |
| Small files written on the replay thread when something new was learned, 30 to 60 ms each | a thread of its own writes everything of a second in one write |
| An unbuffered C stream (`setvbuf(_IONBF)`) for a test recording: a system call per byte, all file access stood still for 1 to 2 s | one big write, one writer |
| Descriptor pools made in the middle of a frame, up to 300 in a burst | a worker makes them ahead |
| Counting free memory by walking the console's memory map on the replay thread, 4 times a second | one low-priority thread does it |
| Textures freed and loaded again when the camera turns back | keep them 5 to 30 s, longer while memory is free |
| Pipelines loaded from disk on first use after a start | load everything likely before play; the rest stays (49 loads, 406 ms in the first minute) |

## 9.10 A ladder for a new title

1. Correct picture, 30 fps, no crash for an hour. Metrics of 9.3 in place.
2. Submit and present off the replay thread. No file, no free, no compile on it.
3. Read the frame loop. Overlap in the console's order (9.4). Test the interface, exposure, shadows and glows first: they break first.
4. Console samples of all threads. Hot list from them, `-O2` and a compiler profile for game and renderer.
5. Per-draw work: memo tables, look-ahead, the short way with its self-check.
6. GPU by pass: barriers, pass breaks, mesh batches, the three most expensive programs.
7. Hitches, one cause at a time.
8. Only then: fewer draws (shadow distance, foliage radius), as options, because they can be seen.

**Exit test:** 10 minutes of normal play with 90 % of the two-second windows at 59.5 or more and no frame over 40 ms outside loading. The reference title reached 93 % and none.
