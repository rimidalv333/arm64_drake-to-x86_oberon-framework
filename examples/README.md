# Examples

Small pieces for the parts that are hard to get right. Each file begins with what it is for, how to build it, and what went wrong without it. All run on a Linux PC (or WSL); `bash tests/run_all.sh` builds and runs them. Written for reading and adapting, not as a library.

| Folder | Shows | Chapter |
|---|---|---|
| `a64_forms/` | 59 instruction forms in C with AVX2, each against an emulator on random states: flags, NaN rules, −0, saturation, exclusives. Add a line for your own form. Needs `pip install unicorn` | 4, [table](../reference/a64-to-zen2.md) |
| `lift_diff/` | an old and a new form of a lifted function, compared from random states: calls, registers, memory, page marks | 4 |
| `page_marks/` | which pages the CPU wrote: marks in every lifted store, a summary, and the two races in it. The wrong forms can be built, too | 4 |
| `settings_file/` | switches from a text file, with the rules users need | 8 |
| `guest_pointers/` | shaders that follow raw guest pointers: the page table in GLSL and its windows on the CPU side, tested with addresses everywhere | 7 |
| `spirv_pass/` | a pass over finished SPIR-V outside the translator's stamp, checked bit for bit on a software driver | 7 |
| `block_linear/` | the guest GPU's texture storage: sizes, mips, layers, and unswizzling whole GOBs with AVX2 | 6 |
| `recorder_ring/` | driver calls as packets for a second thread, in a ring that stays in L3; the lifetime mistake can be built, too | 6 |
| `mesh_as_compute/` | mesh shaders on a GPU without them: culling, shared record buffer, indirect draws, overflow | 6 |
| `vk_compute/` | a header that runs any compute shader without a window, for tests | 13 |
| `progress_counter/` | a count of finished GPU work that breaks for ever, and one that cannot | [driver](../reference/radv-gfx1013.md) |
| `ps5/` | HDR10 in front of an SDR driver; the linker script changes for native thread-local storage | 8 |
| `fast_memcmp/` | whole registers at every size, no loop over bytes, never past either end | 5 |
| `self_check/` | a risky shortcut that proves itself while people play | 9 |
| `frame_pacer/` | a cap at the screen's real rate that never fills the queue | 6 |
| `memory_guard/` | the rules that keep 12 GB from running out, and a test that plays the bad days | 10 |
| `object_table/` | host objects by guest address: lookups without a lock, and a table that does not grow with every hour of play. The growing one can be built, too | 5 |
| `ring_filter/` | a lifted filter loop eight taps at a time, by a call in front of it that leaves the last tap to the loop | 5 |
| `sampler/` | who does what and who waits for whom, without a profiler | 13 |
| `cut_and_test/` | a real function out of a source that cannot be compiled on a PC, against a slow model | 13 |
| `logs/` | made-up logs in the format of chapter 13, and the script that makes them | 13 |
