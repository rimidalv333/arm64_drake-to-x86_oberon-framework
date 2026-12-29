# 16. A new title, step by step

Each phase ends with a test that passes or does not. Durations: one experienced person with an AI assistant, on top of an existing lifter, host and renderer.

## Phase 0. Look (1-2 days)
Census of modules, imports and shaders; score; plan (chapter 3). Unpack to `image.bin`, symbol list, FDE table.
**Exit:** you can list what is new compared with the last title: instruction forms, SDK functions, graphics calls, shader opcodes.

## Phase 1. Lift (3-10 days)
1. Layout and relocations of all modules; imports bound by name.
2. Every instruction word decodes. New forms: skill `add-instruction`, test against an emulator.
3. Jump tables: none unresolved, or each explained. False entries: none inside an FDE.
4. All of it compiles at `-O1`. Giants cut.
5. Differential test of 1,000 random functions, lifter's reference mode against its fast mode.
**Exit:** links against a host of stubs; code size within 5 % of the prediction (guest code × 3 to 4).

## Phase 2. Host to the first frame call (1-3 weeks)
Run on a PC, headless, under a debugger. Stop → read the miss or stub line → implement → again. Usual order: TLS and thread region → `malloc` → mutexes → threads → memory → files → time → account → display → graphics device.
Then the console: start-up order of chapter 8.2, log, clean exit.
**Exit:** the main loop runs and submits frames with an empty replay for 5 minutes on both, no thread waits for ever.

## Phase 3. First picture (2-4 weeks)
1. Record everything, print an op histogram of a frame. Unknown calls stop with their name.
2. Clears and copies → the right colour on the screen. 2D → logos. Then the first 3D scene.
3. Textures the slowest right way (CPU decode, no cache) as the reference for every faster one.
4. Frame dump, draw filter by program, "stop after draw N": now, not later.
**Exit:** title screen and first area right on a PC with validation silent.

## Phase 4. On the console (1-2 weeks)
`RADV_DEBUG=nongg`, mesh as compute, ASTC transcoder, page table windows at the console's addresses, imports of 2 MB, `.bss` under 176 MB. Watchdog, crash record and memory guard **before** long play.
**Exit:** 30 minutes in the first area.

## Phase 5. The whole title (4-8 weeks)
Play through, or saves at many places. Every wrong picture gets a number, a place, a reason. Area changes, menus, cutscenes, saves, sleep and wake. Pipeline notes collected.
**Exit:** it can be finished; an hour without a memory emergency.

## Phase 6. An even 30 (2-4 weeks)
Pacing by the screen's 59.94 Hz. Hitches one by one (chapter 9.9). Upscaler. Counters and slow-frame lines of chapter 13.
**Exit:** 95 % of frames on time.

## Phase 7. Native 60 (4-10 weeks)
Chapter 9 in its order: overlap → waits → lifted hot code → cost of a draw → GPU by pass.
**Exit:** 10 minutes of play with 90 % of two-second windows at 59.5 or more, no frame over 40 ms outside loading.

## Phase 8. Keep it
Ten places that once broke, as a walk after every larger change. Differential and form tests in every build. Updates of the base project by hand, one change at a time, each with its commit noted.

## When everything is wrong at once
1. crashes and hangs 2. memory 3. missing or black 4. wrong light 5. pacing 6. speed 7. beauty

## Stop and think when
- you add the third special case for the same symptom,
- the fix needs a number nobody can explain,
- the same build behaves differently twice (chapter 14.6),
- you are about to change a stamped file (chapter 7.4).
