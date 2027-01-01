# 14. Symptom, cause, fix

Real cases from the reference port. Search here first. "Ruled out" saves you the runs that were spent on wrong ideas. 14.8 lists wrong assumptions about formats and calls by the picture they give.

## 14.1 It does not start, or takes the console with it

| Symptom | Cause | Fix |
|---|---|---|
| "Not enough flexible memory to load executable"; on one firmware the console's system process crashed | `.bss` larger than the console's flexible memory (about 188 MB) | big tables on the heap; the link fails above 176 MB |
| The loader refuses the file: "alignment of segment ... must be less than 32" | thread-local segment aligned to 64 | linker script, at most 32 |
| Black screen on the first 3D frame, GPU reset | native mesh or task shaders on a GPU without them | run them as compute (chapter 6.6) |
| Freeze on passes with many lit draws, then the title is killed. GE, PA, SC, DB, CB busy, texture units idle | the driver's NGG geometry path on this GPU generation | `RADV_DEBUG=nongg`. *Ruled out, a run each:* resolution, single models, compaction, eviction, light lists, memory, queries, vertex data, single programs, shader loops, primitive binning |
| Console restarts when many textures load | textures of 2,048 texels allowed | cap in code (1,536) |
| Console ends in safe mode | a dedicated memory allocation for every image of 2 MB and up | dedicated only while memory is short |
| Title closes at the first area change | 7 to 8 GB of title memory + driver + textures over 12 GB | chapter 10, all of it |
| "duplicate symbol" or strange missing ones at the link | files of an older state still lie in the tree and are compiled | explicit source lists (chapter 12.4) |
| Every free lock looks held, the first allocation aborts | owner handle in the thread region (+0x110) not filled | [reference/sdk-surface.md](../reference/sdk-surface.md) section 4 |
| `thread_local` data shared by all threads, or not initialised | TLS segment behind `.data`, or emulated TLS mixed with native | chapter 8.1; the check at start |
| A library of the console is refused at load | marked for a newer SDK than the title | a copy with the title's mark (chapter 11.6) |
| Title waits for ever before its first frame | an audio, vsync or focus event never comes | log every wait over 2 s with the object's creator |

## 14.2 Objects and light

| Symptom | Cause | Fix |
|---|---|---|
| Black props, black boxes, missing grass, everywhere | pointer loads in shaders read 0: the page table's windows did not cover the heap's address on this platform | put the window where the heap is; warn about pools outside |
| Walls and floors white, black or see-through in some places, after making shaders leaner | the second window of the same table was 4 GB short, what lay beyond read as zeros | add the window; test with addresses in *every* 4 GB step your pools use |
| Faces and hands black in shade | an empty shadow map slot read as "in shadow" | bind a 1×1 image that reads "lit" |
| Single flashing white frames, worst in busy places | an experiment that read the title's render conditions a second time, later than the title did | read once, at the title's moment |
| The whole picture steps in brightness | an exposure result came back empty and was used, or replaced by zero | repeat the last complete values |
| Clouds vanish for single frames | a recreated half-size depth image cleared to 0.0 instead of the far value; hierarchical depth rejects everything until the next clear | start at 1.0. *Took 23 runs*, because every other rule tried changed something else |
| One wall lights up when you come close | a light list held far more lights than on the original | find who fills it; a cap only as a last resort, it made water flash |
| Icicles dark every other frame | a cached constant bank was marked as checked although only its first part was compared, so another draw's lights were read | remember **how much** was compared. *Ruled out:* light tables, culling, late readbacks, queries, barriers |
| Reflections on water flash on turns | two reflection cubes updated in turns got out of step | redraw faces in rounds, keep both complete |
| White clumps in dense grass | the mesh stand-in's record buffer was full in the colour pass: blades in depth, not in colour | 96 MB instead of 64. *Ruled out:* depth bias, LOD, culling, barriers |
| Dashed bright lines along edges | forced anisotropic filtering on images with a single level | never force it there |
| Distant shadows flash with overlapped frames | GPU culling results of frame N-1 and N-2 mixed by timing | always the older complete one |
| Icons and text turn into garbage with overlapped frames | the CPU writes the interface's data for the next frame while the GPU still draws this one | draws without depth read copies made when recorded |
| A character flashes when a new one appears | a skinned draw left out while its shader compiles | wait for those instead |

## 14.3 Flicker with upscaling or made frames

| Symptom | Cause | Fix |
|---|---|---|
| Water or a glow layer gone every 3rd or 4th frame | the upscaler's jitter: effect layers drawn without the scene's jitter miss their depth test in some steps | all layers jittered, or none |
| Rain fades when the camera stands still | thin streaks give a reactive value of 0.02 to 0.04 | a boost for thin bright things, not for broad mist |
| Walls switch brightness every other frame when a text box opens | the made frame's fade model applied to a spotlight that does not move | only for fades that move |
| Shards and wobble on walls close to the camera | the title fades near objects out of colour, but not out of depth and motion | test the title's motion against both pictures before using it |
| The character doubled in fast turns | picture moves too far to be followed | build those frames from motion and depth alone |
| Judder although fps are right | made and real frames shown at uneven distances | present on a thread of its own, against a clock |
| Jagged edges with FSR 3.1, none with FSR 4 | the title's own edge smoothing left out for both, and only one of them jitters the camera | leave it out only with a jitter |
| The picture softer for a moment at each step of the render scale | the upscaler's images made anew, its history gone | chapter 11.1 |

## 14.4 It stutters or is slow

| Symptom | Cause | Fix |
|---|---|---|
| 30 to 100 ms frames on camera turns | hundreds of textures in one frame | budget per frame, first small then full; read in place; encode on the GPU |
| A stall after closing the pause menu | textures aged during the pause and were evicted | menu frames do not age textures |
| 8 frames over 40 ms every 5 s with larger textures | short-lived targets fragmented the large blocks | small targets in blocks of their own |
| 16 fps in one place, GPU at 42 to 47 ms, 290 to 510 passes | draws that read the target they write, a pass each | keep such runs in one pass |
| 3 to 10 ms a frame lost while the GPU is *not* late | the driver's submit blocks, and a lock was held over it | submit thread |
| 3 ms waiting on the present's copy | a submission of its own | into the frame's last one |
| 57 to 58 fps where 60 held before, stalls up to 8 ms, 226 times in 9 minutes | a service thread with high priority moved a game thread onto the recorder's core | chapter 9.8 |
| Bright flash the first time an effect is seen | its pipeline is not ready | pipeline list, chapter 7.5 |
| Hitches the first time anything new is drawn | a tiny file write per new note on the replay thread | writer thread |
| Late controls | the frame cap ran a thousandth faster than the screen, the swapchain was always full | cap at the screen's real rate |
| The title screen's movie stops at the same places | a slow picture of the movie decoder held the title's thread | decode ahead |
| Freezes of 1 to 2 s only while testing | the recorder of the test wrote byte by byte (`setvbuf(_IONBF)`) | one big write |
| The replay waits on a ring that is nearly empty | the recorder's core was taken by a thread of equal priority, up to 8 ms | chapter 8.3 |
| fps falls in step with a wait of up to 1 ms | the driver sleeps 1 ms between looks at the fence | make it 20 to 100 µs |
| 30 to 50 fps for as long as a loud note goes into the microphone | the title's filters, lifted tap by tap, fill a core | `examples/ring_filter/` |

## 14.5 Memory

| Symptom | Cause | Fix |
|---|---|---|
| Free memory sinks from 1.5 GB to 700 MB over an hour, then blurry ground | pages read from files or handed to the GPU stayed marked as in use for good | count uses and let go |
| 100 to 130 MB more per new area | pipelines and modules of every area kept | let go of areas left behind |
| Some 4 MB a minute gone for as long as one plays, and a hitch of 5 ms now and then | finalized mutexes and events kept until their table doubles | `examples/object_table/` |
| Free memory dips when the render scale steps, most at 4K | the upscaler's images are there twice for some frames | chapter 11.1 |
| Thousands of textures made small although "enough" is free | large imports pinned 2 to 3 GB of the title's heap | imports of 2 MB |
| Title closes at 60 MB free while an area loads | the free number was up to 250 ms old, and the guard gave up at the same look at which its reserve would have saved it | count takings at once; reserve first |
| Title closes after the first start's preparation | gigabytes of translator heap not returned | end the process after it, start again |

## 14.6 It breaks after minutes, at random

| Symptom | Cause | Fix |
|---|---|---|
| Single frames of a wrong picture or without the interface, the picture shakes, then a crash, only after 5 to 20 minutes | the driver's count of finished GPU work broken by two reads in the wrong order; from then on everything counts as finished | chapter 8.3, `examples/progress_counter/` |
| GPU page fault right after a frame | the front end still read a command buffer already freed | hold freed driver blocks for 20 ms |
| Crash in the title's job threads when an area starts | an empty entry in a job list was followed | skip empty entries |
| Hangs with a lost wake-up | condition variable signalled between check and sleep | sequence word, checked again after registering |
| Title waits for ever at one place | a dropped movie frame, and the cutscene counts frames | the clock follows the picture shown |
| An area's neighbour is loaded and dropped in a loop | the preload choice flickers between two | hold the choice for some frames |
| A texture keeps old contents, once in a while | the index of GPU writes: a leaf whose first range was cut kept its old start, and the search by start took the wrong leaf | move the start, too; test the index against a plain list (18 of 1.4 million looks were wrong) |
| Letters missing after memory was short | an upload that failed was marked as done | keep its ranges and try again 30 frames later |
| Something shows through after a clear in the middle of a pass | the record of where draws have been was kept across the clear | begin it again |

## 14.7 Sound and input

| Symptom | Cause | Fix |
|---|---|---|
| Voices missing | file paths with `//` | normalise |
| Voices or surrounds missing in stereo | 5.1 channels dropped instead of mixed | fold down |
| Crackling only in busy places | audio thread below the game's in priority, or a ring too short | priority, 3 to 4 blocks |
| Motion control dead | the pad's sensors never switched on | switch on after each connect |
| Trigger effects do nothing | the plain call refuses some modes | read the return code, use the raw form |
| Triggers shake all the time | the rumble's strength given to them as a steady vibration | short pulses, only while a trigger is held |
| Triggers stay heavy in menus | the guest's pause flag covers only some of its menus | ask for each kind of menu, your own too |
| A buzz in the pad at strong rumble | the limiter jumped where it set in (0.16 between two samples) | clamp |
| A menu amount always moves by one | all edits went into one slot read once a frame | a queue |

## 14.8 Wrong assumptions about formats and calls

| Picture | What was assumed | What is right |
|---|---|---|
| everything drawn by mesh programs is missing: doors, fences, grass | storage tables of task and mesh stages continue in steps of 0x100 | they are at c0+0x670 and +0x770 |
| the same few plants everywhere, trees without leaves | a mesh draw starts at workgroup 0 | it is `[first, first + count)` |
| holes in models, see-through walls, only in mesh-drawn things | "most vertices, most primitives" come in that order | size both by the larger |
| long thin dark stripes on ground and characters | output topology 1 is lines | it is points; one index a primitive |
| skinned and instanced models collapse into spikes; or everything is culled | pointers *inside* small storage buffers can be ignored | follow them: whole pools reachable |
| sparkling colours in foliage | outputs a program does not write are 0 | set (0, 0, 0, 1) |
| black lines in some BC textures, sizes all right | 1.5 × height rounded up to GOBs | truncated |
| a texture shredded into block-sized noise, colours right | order inside the GOB, or a home-made ASTC decoder | dump the *decoded* texture before any draw; compare with a known decoder |
| black frame, no error, thousands of draws | front face must be flipped because the viewport is | a negative viewport height already does it |
| halos of blocks around things; one texture slot never has an image | descriptor registrations hold guest addresses | some are host copies: never translate a pointer twice |
| logos and text missing on a *first* start only | depth mode is known while shaders are prepared | assume −1..1 until the device says otherwise, record it as a question (chapter 7.1) |
| one storage buffer reads another's data | offsets are aligned as the driver wants them | mask address and base in the shader *and* in the binding by the same alignment |
| things drawn into the wrong half-size target | an address identifies a texture | address + serial: memory is reused inside a frame |
| a pass behaves as if state was reset | "defaults" are Vulkan's | cull none, depth write on, alpha test always: see [reference/gga-to-vulkan.md](../reference/gga-to-vulkan.md) section 4 |
| text of the title's own network upscaler loses a colour | any matrix extension gives the guest's results | exact expansion, or another upscaler |

## 14.9 The general lessons

1. **"Everything is black" is almost always an address that reads zero.** Look for the table that turns guest addresses into host ones.
2. **"Every other frame" means two buffers, one of them stale.**
3. **"After some minutes" means a counter, a leak or a race.** Look for numbers that wrap, and for things that are only added.
4. **"Only in one place" means one program or one resource.** Skip programs by hash until it is gone.
5. **"Only on the first look" means not ready yet.**
6. **A fault that comes and goes with unrelated switches is timing.** Stop changing switches, look for the race.
