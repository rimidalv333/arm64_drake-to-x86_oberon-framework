---
name: debug-shader
description: Find out why a translated guest shader is wrong or slow on this GPU - missing opcode, wrong bank or handle, pointer that reads zero, NaN, subgroup size, positions that differ between passes, huge instruction counts. Use once a wrong picture has been narrowed down to one program, or a program tops the GPU list.
---

# One shader

Read docs/07-shaders.md and reference/guest-shaders.md.

## Get everything about it in one place
Guest code and control section by hash, captured banks c0-c3 and the questions with their answers, IR, SPIR-V before and after the lean pass, driver statistics (instructions, VGPRs, spills, code bytes, wave size), the draw's state. Name files by program key.

## Wrong
1. **Refused?** The log names the opcode and form. Table in reference/guest-shaders.md section 4; add it like a neighbour, then translate the whole census once: how many programs has it unlocked, how many changed?
2. **Reads zero.** Bank and offset right? Storage table of this *stage* (task 0x670, mesh 0x770, compute after its uniform table)? Pointer inside the page-table windows? Handle's texture registered and alive?
3. **Which value?** Build a variant that writes one SSA value as colour. Halve the program. Compare with an interpretation of the guest code on the CPU for one pixel, same banks.
4. **Only here, not on a PC GPU:** wave of 64 in a graphics stage, `min(NaN, x)`, derivatives in non-uniform flow, `R2UR`-like broadcasts, unwritten outputs.
5. **Flicker between two passes:** compare the position chains of both programs instruction by instruction. `NoContraction` everywhere? Same constants from the same bank?
6. **After a restart right:** an unrecorded question.

## Slow
1. Cost = invocations × instructions. `python3 tools/shader/spv_stats.py dir/ --weights uses.txt` sorts by instructions × draws.
2. Look for: chains of compares in front of loads, integer operations on floats' signs, private arrays with variable index, loops over tile pixels in compute, waterfalls, spills.
3. Rewrite in the lean pass (`examples/spirv_pass/`): one rule, a counter of how often it fired, refuse unknown forms, no vertex arithmetic.
4. `spirv-val`, same bits on random input in software Vulkan, statistics again, then GPU time on the console with the rule off and on.

Never edit files under the translator's stamp for a speed-up: every program would be translated again.
