---
name: implement-gga-call
description: Implement or fix a call of the guest graphics API in the host layer and its Vulkan replay - object layout, record op, deferred binds, state words, barriers, formats, copies. Use when a title stops at an unimplemented graphics function, a new record op is needed, or state arrives wrongly at a draw.
---

# A graphics call, from the title to a VkCommandBuffer

Read reference/gga-to-vulkan.md, then docs/06-replay.md for the part it touches.

1. **Who calls it, when, with what?** Log the first 40 calls: arguments, link register, thread, recording or not. Read the lifted caller: is the result used, what happens to the arrays afterwards?
2. **Class of the call**
   - object: answer in place, no host pointer in the object, it may be copied by value
   - state or work: becomes a record op
   - query: from the property table or the object
   - hint of the original hardware: accept, do nothing, log once
3. **Immediate or deferred?** If the title fills the array after the call, store its *address* and read it at submit. If it changes it right after, copy now. Wrong here = garbage every other frame.
4. **Record op:** `{op, size}`, 8-byte aligned, by value, no pointers into the title's stack. Update the op-name table and the dump at the same time.
5. **Replay:** which version counters move? Does it end the pass (copies, compute, some clears do)? Can it go into the upload command buffer in front? Dynamic state or pipeline key: a new key word changes every stored pipeline key, so prefer dynamic.
6. **Memory effects:** mark what it writes: images as GPU-owned, pages for the CPU's reads, the "memory written by the command processor" bit for barriers.
7. **Defaults:** what is the state before the first call of this kind? (section 4 of the reference)
8. **Test:** a small stream made by hand through software Vulkan, `examples/vk_compute/` as the frame; validation layers silent; a frame dump before and after in a scene that uses it.

Traps that were paid for: texture serial, not address, is identity · a view's swizzle and format apply to copies differently · scissor applies to clears · counts may come from GPU memory · `[first, count)` for mesh draws · 3D, cube and 1D arrays keep their layers in different fields.
