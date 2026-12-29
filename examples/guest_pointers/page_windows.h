// SPDX-License-Identifier: Apache-2.0
// The CPU side of guest_pages.glsl: which guest addresses the shaders can follow, and the loud complaint when one is outside.
//
// The two worst "half the world is missing" bugs of the reference port were here. First the windows were those of the PC version, whose heap lay at 64 GB: on the console it lies at 16 GB, every
// pointer load read zero, props were black and grass was gone. The log had said so, in a line nobody read. Later one window was 4 GB short, and walls in some places were white.
// Hence: windows come from ONE list, every pool the title makes is checked against it when it is made, and an address outside is an error that nobody can overlook.
#pragma once
#include <cstdint>
#include <vector>

namespace guest_pages {
constexpr uint32_t kPageBits = 12, kPagesPerWindow = 1u << 20;       // (4 GB of 4 KB pages: 8 MB of table a window)

struct Windows {
    std::vector<uint32_t> high;                                       // (upper halves of the addresses covered, in the table's order)
    uint32_t miss() const { return (uint32_t)high.size() * kPagesPerWindow; }
    uint64_t table_bytes() const { return ((uint64_t)miss() + 1) * 8; }
    uint32_t entry(uint64_t addr) const {
        for (uint32_t w = 0; w < high.size(); w++)
            if (high[w] == (uint32_t)(addr >> 32)) return w * kPagesPerWindow + ((uint32_t)addr >> kPageBits);
        return miss();
    }
    bool covers(uint64_t addr, uint64_t size) const {                 // (all of it: a pool may begin inside and end outside)
        for (uint64_t a = addr >> 32; a <= (addr + size - 1) >> 32; a++) {
            bool in = false;
            for (const uint32_t h : high) in |= h == a;
            if (!in) return false;
        }
        return true;
    }
    // opens what a new pool needs, up to `most` windows. False: the shaders would read zeros there. Say so, with address and size, and count it on the status line
    bool open_for(uint64_t addr, uint64_t size, size_t most) {
        for (uint64_t a = addr >> 32; a <= (addr + size - 1) >> 32; a++) {
            bool in = false;
            for (const uint32_t h : high) in |= h == a;
            if (in) continue;
            if (high.size() >= most) return false;
            high.push_back((uint32_t)a);
        }
        return true;
    }
};
// (windows opened at run time change `miss` and the shaders' constants: give those as specialization constants, or fix the list at the start from where your heap lies on this platform)

inline void map(std::vector<uint64_t>& table, const Windows& w, uint64_t guest, uint64_t size, uint64_t device) {
    for (uint64_t off = 0; off < size; off += 1u << kPageBits) {
        const uint32_t e = w.entry(guest + off);
        if (e != w.miss()) table[e] = device + off;
    }
}
}   // namespace guest_pages
