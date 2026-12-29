#version 460
// SPDX-License-Identifier: Apache-2.0
layout(set = 0, binding = 3, std430) readonly buffer Records { vec4 record[]; };
layout(location = 0) out vec4 attributes;
void main() {
    gl_Position = record[gl_VertexIndex * 2];
    attributes = record[gl_VertexIndex * 2 + 1];
}
