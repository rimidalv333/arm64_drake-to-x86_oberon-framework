// SPDX-License-Identifier: Apache-2.0
// A load through a raw guest pointer (docs/07-shaders.md 7.2): the page table alone, no branch, no test against each bound buffer.
// The CPU side is page_windows.h: the same constants on both sides, in one place, checked by its test.
#extension GL_EXT_buffer_reference : require
#extension GL_EXT_shader_explicit_arithmetic_types_int64 : require

layout(buffer_reference, std430, buffer_reference_align = 8) readonly buffer GuestPageTable { uint64_t device[]; };   // (an entry a guest page of 4 KB: where it is for the GPU)
layout(buffer_reference, std430, buffer_reference_align = 4) readonly buffer GuestWord { uint word; };

// The guest addresses the table covers: windows of 4 GB, by the upper 32 bits of an address. WINDOW_OF gives the window's place in the table, or the page of zeros.
#ifndef GUEST_WINDOWS
#define GUEST_WINDOWS 4u                       // (count)
const uint kWindowHigh[GUEST_WINDOWS] = uint[](4u, 5u, 6u, 15u);     // (example: a heap from 16 GB to 28 GB, and one pool at 60 GB)
#endif
const uint kPagesPerWindow = 1u << 20;
const uint kMissEntry = GUEST_WINDOWS * kPagesPerWindow;             // (one entry past the last window: a page of zeros, so a miss reads 0 as an unmapped address did)

uint guest_page_entry(uvec2 addr) {            // addr.x: low 32 bits, addr.y: high
    uint at = kMissEntry;
    for (uint w = 0u; w < GUEST_WINDOWS; w++)  // (the compiler unrolls it; with two or three windows it is a handful of compares)
        at = addr.y == kWindowHigh[w] ? w * kPagesPerWindow + (addr.x >> 12) : at;
    return at;
}
uint guest_load(GuestPageTable table, uvec2 addr) {
    return GuestWord(table.device[guest_page_entry(addr)] + uint64_t(addr.x & 0xffcu)).word;
}
uvec4 guest_load4(GuestPageTable table, uvec2 addr) {                // (16 bytes that lie in one page: true for aligned data)
    const uint64_t page = table.device[guest_page_entry(addr)] + uint64_t(addr.x & 0xff0u);
    return uvec4(GuestWord(page).word, GuestWord(page + 4ul).word, GuestWord(page + 8ul).word, GuestWord(page + 12ul).word);
}
