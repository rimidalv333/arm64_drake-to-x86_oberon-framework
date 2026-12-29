# 17. Checklists

## 17.1 Before a change
- [ ] Which build does the evidence come from (first line of the log)?
- [ ] Chapter 14 searched for the symptom, chapter 15 for the idea.
- [ ] One sentence: what will I see if I am right, and what if not?
- [ ] The file is not stamped (chapter 7.4), or there is a way around it.
- [ ] Nobody builds from this tree right now.

## 17.2 With a change
- [ ] Backup of each touched file outside the source tree.
- [ ] A switch that brings the old behaviour back without a rebuild, read once at start.
- [ ] A line in the log that says it is on, and one number that shows it works.
- [ ] A back-off if it takes memory.
- [ ] Compile check with the build's flags, trial link, tests.
- [ ] A note: what, why, measured, ruled out.

## 17.3 A new instruction form
- [ ] Decoded by mask and value, no overlap with an existing form (assert at start).
- [ ] Undefined fields and register 31 looked at: SP or zero?
- [ ] Upper half of the destination: scalar and 64-bit vector writes clear it.
- [ ] Flags, FPSR, NaN, −0, denormals, shift ≥ width, division by 0.
- [ ] Line in `examples/a64_forms/a64_forms_test.py` or your own table; ≥ 1,000 states.
- [ ] Both levels: exact and native floats; both register modes: context and locals.

## 17.4 A new SDK function
- [ ] All siblings that touch the same type (`Try…`, `Timed…`, internal variants).
- [ ] Used from inlined code? Look for loads from the struct in the lifted text.
- [ ] What does a failure look like? Which result codes does the title compare with?
- [ ] Can it block? Then it gives up the virtual core, if you have those, and never holds a host lock.
- [ ] Memory it hands to the kernel or the GPU is committed and pinned.

## 17.5 A new graphics call or path
- [ ] Immediate or deferred: when does the title fill what the pointer shows?
- [ ] Copied into the record: everything the title may change before the replay.
- [ ] Does it end a pass? How often a frame?
- [ ] Barriers: which caches hold something? (reference/radv-gfx1013.md)
- [ ] Lifetime: two frames, plus 20 ms for driver memory.
- [ ] Software driver with validation: silent.
- [ ] Extension asked for; the path without it still works.

## 17.6 A shader pass
- [ ] Refuses forms it does not know, leaves the module as it was.
- [ ] No vertex arithmetic changed.
- [ ] `spirv-val` over all outputs; 10,000 random inputs, bits equal.
- [ ] Its version number went up, the translator's stamp did not.

## 17.7 A new thread
- [ ] Priority and mask set in its first lines, written into the table of chapter 8.3.
- [ ] Not on the core of the replay or the title's main thread.
- [ ] Sleeps on a word somebody changes, not on a 1 ms timer.
- [ ] Alternate signal stack. Ends before the title does.

## 17.8 A run on the console
- [ ] Numbered list: build, settings, what to do, how long, which files.
- [ ] All questions this run can answer are on, none that disturb.
- [ ] Table prepared: result A means …, result B means …

## 17.9 Before a long build
- [ ] `elf_census` of new modules, chunk table kept, object cache there.
- [ ] Free RAM ÷ 2 GB = jobs. 60 GB free on the disk.
- [ ] Trial link with old lifted objects passed.
- [ ] Translator stamp unchanged.
