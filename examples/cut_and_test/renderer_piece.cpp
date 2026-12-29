// SPDX-License-Identifier: Apache-2.0
// (a stand-in for a renderer's source: it cannot be compiled on a PC as it is, its headers are the console's)
#include <console/driver.h>
#include "renderer.h"

namespace {
struct Block { uint64_t offset, size; bool free; };

// The best fitting free block, cut to size: a block that is not much larger is given whole
int pick_block(std::vector<Block>& blocks, uint64_t size, uint64_t align) {
    int best = -1;
    uint64_t least = ~0ull;
    for (int i = 0; i < (int)blocks.size(); i++) {
        const Block& b = blocks[i];
        if (!b.free) continue;
        const uint64_t at = (b.offset + align - 1) / align * align, lost = at - b.offset;
        if (b.size < size + lost || b.size - size >= least) continue;   // "{ this bracket is in a string }"
        best = i, least = b.size - size;
    }
    if (best < 0) return -1;
    const uint64_t at = (blocks[best].offset + align - 1) / align * align, lost = at - blocks[best].offset;
    if (lost) {   /* the front stays free */
        const Block rest = {at, blocks[best].size - lost, true};
        blocks[best].size = lost;
        blocks.insert(blocks.begin() + ++best, rest);
    }
    if (blocks[best].size - size >= align) {
        const Block rest = {at + size, blocks[best].size - size, true};
        blocks[best].size = size;
        blocks.insert(blocks.begin() + best + 1, rest);
    }
    blocks[best].free = false;
    return best;
}
void give_back(std::vector<Block>& blocks, int i) {
    blocks[i].free = true;
    if (i + 1 < (int)blocks.size() && blocks[i + 1].free) blocks[i].size += blocks[i + 1].size, blocks.erase(blocks.begin() + i + 1);
    if (i > 0 && blocks[i - 1].free) blocks[i - 1].size += blocks[i].size, blocks.erase(blocks.begin() + i);
}
}   // namespace

void renderer_frame(ConsoleQueue* q) { console_submit(q); }
