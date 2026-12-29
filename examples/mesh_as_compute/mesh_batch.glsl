// SPDX-License-Identifier: Apache-2.0
// Task + mesh shaders on a GPU without them (docs/06-replay.md 6.6): what the three programs of this folder share.
//
//   1. mesh_draws.comp     one workgroup a meshlet: drops what is not visible, writes the rest's vertices and indices into the records buffer, counts
//   2. a barrier           compute write -> indirect command read, index read, vertex shader read. ONE for the whole batch
//   3. mesh_draw.vert      an ordinary indexed indirect draw a batch entry: gl_VertexIndex says where the vertex's record is
//
// A batch is up to 16 draws in a row that each run other task/mesh programs. They share the records buffer and the barrier. Run the compute BEFORE the render pass that draws it: in the middle of a pass
// it would end it, 115 of 212 passes of a frame were only that.
//
// When the buffer is full: a depth pass and a colour pass of the same grass run out at different blades, and the sky shines through where a blade is in one of them only. So give it room (96 MB with grass),
// count what was refused, and if any was, run that batch again alone.
#ifndef MESH_BATCH_GLSL
#define MESH_BATCH_GLSL
const uint kMaxVerts = 64u, kMaxTris = 124u, kRecordWords = 8u;      // (a vertex: clip position 4, normal/uv packed 4)

struct Meshlet { vec4 sphere; vec4 cone; uint first_vertex, vertex_count, first_triangle, triangle_count; };   // (cone.xyz: axis, w: cutoff)
struct DrawArgs { uint index_count, instance_count, first_index; int vertex_offset; uint first_instance; };      // (VkDrawIndexedIndirectCommand)
struct Share { uint first_record, record_count, first_index, index_count; };                                      // (a draw's part of the buffers)
struct Used { uint records, indices, refused, visible; };                                                         // (counted up by the workgroups; the CPU reads it two frames later)
#endif
