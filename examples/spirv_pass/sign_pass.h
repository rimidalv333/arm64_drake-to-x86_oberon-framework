// SPDX-License-Identifier: Apache-2.0
// A pass over finished SPIR-V, outside the translator and so outside its stamp (docs/07-shaders.md 7.6 and 7.4).
//
// A shader recompiler that thinks in the guest's integer registers flips a float's sign with an XOR of its bits:   u = bitcast<uint>(f); v = u ^ 0x80000000; g = bitcast<float>(v)
// The GPU has a negate for free in every float instruction, but not for a value that went through an integer one. A lit pixel shader had 200 to 350 of these.
// This turns   OpBitwiseXor %uint %u 0x80000000   whose operand is a bitcast of a float, and all of whose uses are bitcasts to float, into OpFNegate + the bitcast's name.
// The bits are the same but for a NaN, whose sign some drivers do not keep: so not for values that end in memory or in a vertex position.
//
// What every such pass needs: a version number (the pipelines kept on the disk are made for it), "did anything change" as its result, no change at all when in doubt,
// spirv-val over everything it wrote, and the same picture bit for bit on random inputs. pass_test.cpp shows the last two.
#pragma once
#include <cstdint>
#include <unordered_map>
#include <vector>

namespace sign_pass {
constexpr uint32_t kVersion = 1;
enum : uint32_t { kTypeInt = 21, kTypeFloat = 22, kConstant = 43, kBitcast = 124, kFNegate = 127, kXor = 198, kFunction = 54, kName = 5, kDecorate = 71 };

// changes `words` in place; returns how many flips it took out
inline int run(std::vector<uint32_t>& words) {
    struct Def { size_t at; uint32_t op, type, a; };
    std::unordered_map<uint32_t, Def> def;                 // (what made an id)
    std::unordered_map<uint32_t, int> uses, float_uses;   // (how often an id is read at all, and by bitcasts to float32)
    std::unordered_map<uint32_t, uint32_t> type;           // (of the ids of arithmetic, loads, calls: what a bitcast may read)
    uint32_t f32 = 0, u32 = 0, sign = 0;
    if (words.size() < 5 || words[0] != 0x07230203) return 0;
    for (size_t i = 5; i < words.size();) {
        const uint32_t n = words[i] >> 16, op = words[i] & 0xffff;
        if (!n || i + n > words.size()) return 0;          // (not as expected: hands off)
        const uint32_t* w = &words[i];
        if (op == kTypeFloat && w[2] == 32) f32 = w[1];
        else if (op == kTypeInt && w[2] == 32 && !w[3]) u32 = w[1];
        else if (op == kConstant && n == 4 && w[1] == u32 && w[3] == 0x80000000u) sign = w[2];
        if (op != kName && op != kDecorate)
            for (uint32_t k = op == kBitcast || op == kXor ? 3 : 1; k < n; k++) uses[w[k]]++;     // (words that are numbers, not ids, only make it more careful)
        if (op >= 55 && n > 2 && op != 62 && op != 71 && op != 72 && op != 247 && op != 248 && op != 249 && op != 250) type.try_emplace(w[2], w[1]);
        if (op == kBitcast) { def[w[2]] = {i, op, w[1], w[3]}; if (w[1] == f32) float_uses[w[3]]++; }
        if (op == kXor && w[1] == u32) def[w[2]] = {i, op, w[1], w[3] == sign ? w[4] : w[4] == sign ? w[3] : 0};
        i += n;
    }
    if (!f32 || !u32 || !sign) return 0;
    int done = 0;
    for (size_t i = 5; i < words.size(); i += words[i] >> 16) {
        if ((words[i] & 0xffff) != kXor || words[i + 1] != u32) continue;
        const Def& x = def[words[i + 2]];
        if (!x.a) continue;
        const auto from = def.find(x.a);
        if (from == def.end() || from->second.op != kBitcast || from->second.type != u32) continue;
        const auto src = from->second.a;
        if (type[src] != f32) continue;                     // (the bits of something else)
        if (uses[words[i + 2]] != float_uses[words[i + 2]] || !float_uses[words[i + 2]]) continue;
        // XOR %uint %v %a %sign  (5 words)  ->  OpFNegate %float %v %src (4 words) + OpNop; its bitcasts to float become copies
        const uint32_t v = words[i + 2];
        words[i] = 4u << 16 | kFNegate, words[i + 1] = f32, words[i + 2] = v, words[i + 3] = src, words[i + 4] = 1u << 16 /* OpNop */;
        for (size_t k = i + 5; k < words.size(); k += words[k] >> 16)
            if ((words[k] & 0xffff) == kBitcast && words[k + 3] == v) words[k] = 4u << 16 | 83u /* OpCopyObject */;
        done++, i += 4;                                     // (stand on the OpNop: the loop goes on behind it)
    }
    return done;
}
}   // namespace sign_pass
