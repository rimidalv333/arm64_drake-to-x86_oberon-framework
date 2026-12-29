// SPDX-License-Identifier: Apache-2.0
// The stand-in against a plain C++ model of the same meshlets: the same triangles, nothing outside a draw's share, and what does not fit is counted.
//   glslangValidator -V --target-env vulkan1.2 mesh_draws.comp -o mesh.spv && g++ -std=c++20 -O2 mesh_test.cpp -lvulkan && ./a.out mesh.spv
#include <algorithm>
#include <array>
#include <cmath>
#include <random>
#include "../vk_compute/vk_compute.h"
struct Meshlet { float sphere[4], cone[4]; uint32_t first_vertex, vertex_count, first_triangle, triangle_count; };
struct Args { uint32_t index_count, instance_count, first_index; int32_t vertex_offset; uint32_t first_instance; };
struct Share { uint32_t first_record, record_count, first_index, index_count; };
struct Used { uint32_t records, indices, refused, visible; };
struct Push { float to_clip[16], planes[4][4], eye[4]; uint32_t draw, first_meshlet; };
using Tri = std::array<std::array<float, 4>, 3>;
int main(int argc, char** argv) {
    if (argc < 2) return 2;
    const auto spirv = VkCompute::load(argv[1]);
    VkCompute vk;
    constexpr uint32_t kMeshlets = 300, kDraws = 4, kRecords = 40000, kIndices = 120000;
    std::mt19937 r(2);
    const auto f = [&](float a, float b) { return a + (b - a) * (float)(r() % 100000) / 100000.f; };
    auto meshlets = vk.buffer(kMeshlets * sizeof(Meshlet)), positions = vk.buffer(kMeshlets * 64 * 16), triangles = vk.buffer(kMeshlets * 124 * 4), records = vk.buffer(kRecords * 32),
         indices = vk.buffer(kIndices * 4), args = vk.buffer(kDraws * sizeof(Args)), shares = vk.buffer(kDraws * sizeof(Share)), used = vk.buffer(kDraws * sizeof(Used));
    Meshlet* m = (Meshlet*)meshlets.data; float(*pos)[4] = (float(*)[4])positions.data; uint32_t* tri = (uint32_t*)triangles.data;
    uint32_t nv = 0, nt = 0;
    for (uint32_t i = 0; i < kMeshlets; i++) {
        m[i] = {{f(-30, 30), f(-30, 30), f(-30, 30), f(.5f, 3)}, {0, 0, 1, f(-1, 1.2f)}, nv, 3 + (uint32_t)r() % 62, nt, 1 + (uint32_t)r() % 124};
        for (uint32_t k = 0; k < m[i].vertex_count; k++, nv++) for (int c = 0; c < 4; c++) pos[nv][c] = f(-30, 30);
        for (uint32_t k = 0; k < m[i].triangle_count; k++) tri[nt++] = (uint32_t)r() % m[i].vertex_count | r() % m[i].vertex_count << 8 | r() % m[i].vertex_count << 16;
    }
    Push p{};
    p.to_clip[0] = p.to_clip[5] = p.to_clip[10] = 1, p.to_clip[15] = 1;     // (the model does without a matrix)
    const float planes[4][4] = {{1, 0, 0, 20}, {-1, 0, 0, 20}, {0, 1, 0, 20}, {0, -1, 0, 20}};
    std::memcpy(p.planes, planes, sizeof planes);
    Share* s = (Share*)shares.data; Args* a = (Args*)args.data;
    for (uint32_t d = 0; d < kDraws; d++) {
        s[d] = {d * 10000, d == 2 ? 500u : 10000u, d * 30000, 30000};       // (the third has too little room on purpose)
        a[d] = {0, 1, s[d].first_index, 0, 0};
    }
    std::vector<Tri> want[kDraws];
    std::memset(indices.data, 0xff, kIndices * 4);
    for (uint32_t d = 0; d < kDraws; d++) {
        p.draw = d, p.first_meshlet = d * 75;
        vk.run(spirv, {meshlets, positions, triangles, records, indices, args, shares, used}, &p, sizeof p, 75);
        for (uint32_t i = d * 75; i < (d + 1) * 75; i++) {
            bool in = true;
            for (const auto& q : planes) in &= !(q[0] * m[i].sphere[0] + q[1] * m[i].sphere[1] + q[2] * m[i].sphere[2] + q[3] < -m[i].sphere[3]);
            const float len = std::sqrt(m[i].sphere[0] * m[i].sphere[0] + m[i].sphere[1] * m[i].sphere[1] + m[i].sphere[2] * m[i].sphere[2]);
            in &= m[i].sphere[2] < m[i].cone[3] * len + m[i].sphere[3];
            if (in) for (uint32_t k = 0; k < m[i].triangle_count; k++) {
                const uint32_t v = tri[m[i].first_triangle + k];
                Tri t;
                for (int c = 0; c < 3; c++) { const float* q = pos[m[i].first_vertex + (v >> (8 * c) & 255)]; t[c] = {q[0], q[1], q[2], 1}; }
                want[d].push_back(t);
            }
        }
    }
    int bad = 0;
    const Used* u = (Used*)used.data; const uint32_t* ix = (uint32_t*)indices.data; const float(*rec)[4] = (float(*)[4])records.data;
    for (uint32_t d = 0; d < kDraws; d++) {
        std::vector<Tri> got;
        for (uint32_t k = 0; k + 2 < a[d].index_count; k += 3) {
            Tri t;
            bool flat = ix[s[d].first_index + k] == 0 && ix[s[d].first_index + k + 1] == 0 && ix[s[d].first_index + k + 2] == 0;
            if (flat) continue;                                              // (the hole of a refused meshlet)
            for (int c = 0; c < 3; c++) {
                const uint32_t v = ix[s[d].first_index + k + c];
                if (v < s[d].first_record || v >= s[d].first_record + s[d].record_count) { std::printf("draw %u: index %u points outside its share\n", d, v); return 1; }
                std::copy(rec[v * 2], rec[v * 2] + 4, t[c].begin());
            }
            got.push_back(t);
        }
        std::sort(want[d].begin(), want[d].end()), std::sort(got.begin(), got.end());
        const bool same = got == want[d], some = std::includes(want[d].begin(), want[d].end(), got.begin(), got.end());
        std::printf("draw %u: %zu triangles of %zu, %u meshlets drawn, %u refused%s\n", d, got.size(), want[d].size(), u[d].visible, u[d].refused, d == 2 ? " (too little room: run it again alone)" : "");
        bad |= d == 2 ? !(some && u[d].refused) : !(same && !u[d].refused);
    }
    std::printf("mesh as compute on %s: %s\n", vk.name, bad ? "FAILED" : "ok");
    return bad;
}
