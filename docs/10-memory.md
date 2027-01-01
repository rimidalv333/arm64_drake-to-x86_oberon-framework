# 10. Memory: a 12 GB title in 12 GB, plus a renderer

A title sees 12,016 MB of direct memory here. The guest had ~9 GB for itself on its own console, with one copy of everything. You carry the same heap **plus** converted textures, render targets, pipelines, a driver, a compiler and 400 MB of lifted code. Running out is not an error code: it is a GPU fault, and sometimes the system's interface restarts.

## 10.1 Where it goes (reference title, in play)

| | GB |
|---|---|
| guest heap, regions, stacks | 5.2 to 6 |
| driver: textures up to 1.5, then targets, staging, rings, code, descriptors | 3 to 3.5 |
| host heap: programs, pipelines, tables, C++ | 1 to 1.7 |
| executable | 0.4 |
| free | 1 to 2; 0.6 for moments while an area loads |
| the same at 4K output | driver 3.4 to 4, free 0.7 to 1.5. Under the 384 MB line for moments in two runs of four |

## 10.2 The unit table

Guest memory is managed in units of 64 KB, physical memory in blocks of ≥ 64 MB cut into them.
```c
enum { FREE, RESERVED, COMMITTED, OUT };                     /* OUT: its contents are in the cold store */
uint8_t  state[UNITS];                                       /* 64 GB / 64 KB = 1 M entries */
int64_t  phys[UNITS];                                        /* where it lies: needed to move, alias, release */
uint8_t  pinned[UNITS];                                      /* uses by kernel calls and by the GPU in flight: a COUNT, not a flag */
```
- Commit = physical unit → mapped at a private address → zeroed → `MAP_FIXED` into the guest window. Never map first and zero after: another guest thread reads old bytes in between.
- Decommit = reserve over the mapping in one call. No moment without a mapping, or a stranger's `mmap` moves in.
- Keep up to 256 MB of given-back units for the next commits: 64 while under 1 GB free, 32 under 512 MB.
- **Pins as a flag** (set at a file read or a GPU import, never cleared) blocked 62 % of all 4 MB chunks at start, 87 % after a session: nothing could be reclaimed any more, and free memory sank by 100 MB an area. As a count, released with the submission's fence, that stops.
- GPU imports pin whole pieces: 2 MB pieces 1.2 GB pinned, 16 MB pieces 2 to 3.1.

## 10.3 Thresholds

| Free direct memory | What happens |
|---|---|
| > 1,792 MB | textures age 30 s, best formats |
| < 1,792 MB | cold store starts with what was untouched for 7 min |
| < 1,280 MB | BC1 instead of BC7 where it does not hurt |
| < 1,024 MB | cold store ages 180 → 90 s; unused textures go after 5 s |
| < **768 MB**, the reserve | new textures at reduced size; cold age 60 s; no optional allocation |
| < 384 MB, *emergency* | drop everything not used in the last frames, up to 64 textures or 64 MB a pass |
| < 192 MB for 2 s after the parachute, or 64 MB at once | save caches, close the title properly |

- **Leave the emergency late:** 3 s above its line. Otherwise 450 to 660 textures are dropped and made again every 2 to 3 s.
- **Parachute:** 128 MB allocated at start, freed at the first sign of the last line. It buys the second in which everything else reacts.
- **Closing must work:** the first thing the guard does is a flag that stops the replay and makes `new` fail at once; else closing took 80 s of failing allocations.
- **One owner of the number.** A thread walks the memory map five times a second. Between walks everyone subtracts what they take from the shared value *at once*. A decision on a number 250 ms old closed the title on area changes: the first frames of an area take 400 MB.

`examples/memory_guard/` has the state machine with a test that plays the bad cases.

## 10.4 Zero reclaim

An eighth of a guest heap can be zeros (915 MB of 7.2 GB; 490 of them pinned).
```
every 200 ms, a few hundred units:
  look 1: unit all zero? note the time
  look 2, ≥ 20 s later, still zero, not pinned:
     lock its slot; mprotect(unit, READ)               a writer now faults and waits for the lock
     read it once more
     zero → reserve over it, give the physical unit back; state = RESERVED   (next touch commits a zeroed one)
     else → rights back
  a unit that came back soon after: next look after 40, 80, 160 s
```
270 to 400 MB in play, ~0.1 ms of CPU a look, no harm when wrong: a fault of 35 µs.

## 10.5 Cold store

Areas left behind stay in the guest heap for a long time. Units nobody touched go to a file.

- **Watching:** take the CPU's rights from a unit (GPU rights stay), remember when. A fault gives them back and marks it warm: 35 µs, so watch only while free memory comes near the threshold. A sequential reader opens 2, 4, 8, 16 units at a time; upload code opens its range first (28 → 3.4 ms for 40 MB).
- **Choosing:** physical memory is only useful in 4 MB pieces. Prefer *chunks of physical memory* whose units are nearly all cold; move the one or two warm ones elsewhere (copy, remap) first.
- **Writing:** sequentially, by one thread, in pieces, with a look at "does somebody wait for the disk?" in between.
- **Reading back:** on a fault, in runs up to 2 MB: one unit alone costs 0.48 ms. Stop writing for 3 s after a read-back.
- Never while the unit is pinned. All-zero units are not written, only freed.
- Up to 4 GB of file. It gives 1 to 2 GB at area changes.

## 10.6 Textures

- Budget 1.5 GB. Longest side 1,536 texels for arrays and 2,048 for single textures, **in code**, not as a setting: 2,048 for all of them crashed consoles. Dedicated allocations only from 1 MB (256 Ki texels) up *and only while memory is short*: one for each large image sent a console into safe mode.
- Suballocate: images in 32 MB blocks, buddy or TLSF; targets in their own; images whose size changes every frame (49 a second!) in 8 MB blocks apart: mixed in, they had left 31 blocks of 16 MB for 198 MB of images. Frames over 40 ms went from 7.8 to 4.8 per 5 s.
- Age counts in *frames drawn*, not in seconds: a menu otherwise evicts the world.
- Camera turn: past 24 MB of new textures in a frame, make the rest at 256 texels first, full size when it settles, largest on screen first.
- Made small under pressure → later at full size again, a few a second, only above the reserve + 256 MB.
- What a new texture may take goes by the room left and by what the area already has in view, not by how fast the room goes. Played back from logged area changes: the lowest free memory 566 MB on average, against 392 with fixed lines, and less than a third of the blur.
- Let the old area's textures go while the screen is dark.
- Staging: a ring of 64 to 96 MB, one use a frame in flight; never an allocation for a texture.

## 10.7 The host's own heap

- Mesa and C++ make millions of small blocks. See chapter 8.4 for lines and segments.
- A pipeline compiled in play leaves 0.6 to 2 MB, one read from the cache ~160 KB. 38,000 pipelines loaded at once: 454 MB. Load packs by program, release units of programs the title freed, above a threshold.
- SPIR-V in memory only while translating: read it from disk by offset. ~300 MB.
- Reflection data, names, debug strings: strip after pipeline creation.
- 100 to 130 MB of growth an area became 24 MB over 12 areas.
- Growth that goes on in *one* area is another thing: ask the heap by caller. In the reference port the table of mutexes and events took 4 MB a minute (chapter 5.2).

## 10.8 Fragmentation, seen

300 MB free in 290 pieces, the largest 14 MB, and a 32 MB block fails. Physical fragmentation cannot be undone by unmapping, only by moving: every consumer allocates from its own large blocks and returns whole blocks. Log *free*, *largest*, *pieces* together.

## 10.9 Failure pictures

| Seen | Was |
|---|---|
| system interface restarts, title gone | driver allocation failed at 5 MB free, a buffer without memory was used by the GPU |
| GPU protection fault, client `CPF`, "Unmapped page access" | freed a submission's buffer while the front end still prefetched it: delay 20 ms |
| fps fine, then every few seconds a hitch | emergency on and off |
| slow sinking over an hour | pins never released, or a pool made for each area |
| title dies at the third area change | free memory looked up, not counted |

One line a minute: free, largest, guest committed, pinned, out, driver by kind, heap mapped and used, textures, pipelines, guard's state. Compare minute 10 with minute 60. **Memory that sinks slowly is a bug.**
