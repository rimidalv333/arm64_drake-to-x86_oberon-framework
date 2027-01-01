# 15. Dead ends

Each of these looked good on paper. Most were built, measured on the console, and dropped. Rows marked † were only thought through or read about, and dropped before building. Read this before you propose an optimisation. If you still want to try one, say what is different this time.

## 15.1 The big one: replaying one frame on several threads

| Attempt | Result |
|---|---|
| Split the stream into parts, each replayed by its own thread into its own command buffer | 29 to 33 ms a frame instead of 13. A draw took 2 to 6 times as long: every look-up behind locks, and single frames flashed |
| Locks removed one by one, thread caches | 10 to 14 µs a draw on each thread against 7 on one; passes cut in the middle, so the GPU took 2.5 to 4 ms more. In all: no gain |
| Cuts only at clean borders | 0.2 to 1 of 2.3 cuts found one: the draws sit in a few long passes |
| Threads that resolve ahead of the replay | saved 0.42 ms, cost 2.80 ms: the resolving is the work, not the recording |

**Why:** most of the work of a draw is looking things up in shared tables that must be right *at that point of the stream*. The caches are warm on one thread and cold on five. And both 4 MB L3 are already full.

**What works instead:** overlap whole stages (game | replay | recorder | driver), and make the one thread faster (chapter 9.5).

## 15.2 CPU side

| Idea | Why not |
|---|---|
| Reuse the draws of the frame before | proving that nothing changed costs 1.75 µs a draw. Not much less than drawing |
| Snapshot all memory a frame reads | 12.6 MB and 4,300 copies: 4 ms |
| Descriptor buffers instead of push descriptors | a mere 0.27 ms; not worth a second code path |
| Smaller parts (80 draws) for an earlier GPU start | 52 % more command buffers, no gain |
| A 64 KB ring for the recorder | 33 % more CPU: the threads chase each other |
| Renderer threads at high priority in the game's cluster | −5 to −8 fps |
| A narrow core mask for the game | 9 % slower |
| `yield` in spin loops | more than a core spent in the kernel |
| Batching several submits into one | made nothing faster, delayed the GPU |
| 2 MB pages for every heap | a heap's footprint can double. Worth it for the title's own heap only |
| Lower resolution to help the CPU | it does nothing for the CPU |
| Rewriting the renderer in another language † | the time is in cache misses, not in the language |
| Answering the title's frame wait when the frame is *presented* | adds a frame of delay, gains nothing over 9.4 |
| Hand-written assembly for lifted functions † | thousands of functions share the time. Better input for the compiler helps all of them |

## 15.3 GPU side

| Idea | Why not |
|---|---|
| Native mesh shaders | hang on this GPU |
| Barriers for the fragment stage only | artefacts, no measurable gain |
| Depth layouts optimised by hand | the driver keeps depth compressed already |
| Colour compression (DCC) for all targets | little gain, a new class of errors |
| Leaving out draws by last frame's occlusion † | the title already does; twice means popping |
| Starting Sony's graphics library as the newer version that a console library asks for † | the driver was made for the old one, and a driver built anew makes every prepared pipeline void. Not needed: answer the call (chapter 11.6) |
| Keeping expensive passes for two frames (ambient occlusion, reflections) † | visible, unless the title itself does it |

Taken off this list on 31 December 2026: async compute on the second queue family. It does run beside graphics (chapter 2, the queue families).

## 15.4 Memory

| Idea | Why not |
|---|---|
| Halve all textures in steps as memory sinks | everything flickers between sizes, *more* memory in motion, emergencies |
| Keep textures as long as possible | no fewer hitches, less room, until the free memory decides the time |
| 2,048 texels for every texture, arrays too | crashed the console. Single textures at 2,048 have run since, but the reference title has hardly any that large: no proof yet |
| Smaller textures by how *fast* free memory falls | every area change looks like an emergency. Played back from logs, the blur in view (levels × seconds an area) was 24,098, against 14,066 with fixed lines and 4,347 with the rule of chapter 10.6 |
| Compress cold memory in RAM † | the CPU has no time for it in play |
| A swap file used all the time † | reads come back in the middle of play. Use it only while memory is short, at area changes |

## 15.5 Pictures between pictures

| Idea | Why not |
|---|---|
| Rendering extra frames with an interpolated camera † | needs the replay twice; there is no time for once |
| Extrapolating instead of interpolating † | errors at every edge |
| Frame generation on an uneven base | looks worse than the base |
| Optical flow alone, without the title's motion | wrong on repeating patterns and thin things |
| Leaving out the passes that keep the interface and fast turns clean, to afford 120 | the faults they were written for come back. Make them cheaper: whole groups of tiles first, single tiles only where a group moved, and what every pixel looked up by itself made once into an image: a third to a half less on a software GPU |

## 15.6 Method

| Habit | What it cost |
|---|---|
| Several changes in one test build without switches | days of not knowing which one did it |
| Averages over different walks | "gains" that were not there |
| Trusting a PC profile for the hot list | a quarter of the hot code stayed at `-O1` |
| Fixing a symptom with a cap (lights, sizes) | a new symptom elsewhere |
| Declaring a cause before the log showed it | evenings with the wrong thing |
| Repeating a test to be sure | half an hour each, and the same answer |
