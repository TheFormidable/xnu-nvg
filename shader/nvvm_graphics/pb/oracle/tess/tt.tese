// SPDX-License-Identifier: GPL-3.0-only
#version 450
#extension GL_EXT_buffer_reference : require
#extension GL_EXT_shader_explicit_arithmetic_types_int64 : require
#extension GL_EXT_scalar_block_layout : require
// pb48: the post-tessellation vertex function of a triangle patch (barycentric gl_TessCoord)
layout(triangles, equal_spacing, cw) in;
layout(push_constant) uniform R { uint r0, r1, r2, r3, r4, r5, r6, r7, r8, r9, r10, r11; };
layout(set = 0, binding = 640, scalar) uniform T { uint64_t t[31]; };
layout(location = 0) in vec4 cp[];
layout(location = 0) out vec4 col;
void main() {
    vec3 w = gl_TessCoord;
    vec4 p = cp[0] * w.x + cp[1] * w.y + cp[2] * w.z;
    col = vec4(w, float(gl_PrimitiveID));
    gl_Position = vec4(p.xy, 0.0, 1.0);
}
