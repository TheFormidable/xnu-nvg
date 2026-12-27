// SPDX-License-Identifier: GPL-3.0-only
// The control stage of a quad patch (4 control points): passes the control points on and writes the levels from Metal's factor buffer
// (half, 6 per patch: 4 edges then 2 inside), whose address is in push words 10 and 11 and whose scale is the float in word 8.
#version 460
#extension GL_EXT_buffer_reference : require
#extension GL_EXT_shader_explicit_arithmetic_types_int64 : require
layout(vertices = 4) out;
layout(push_constant) uniform R { uint r0, r1, r2, r3, r4, r5, r6, r7; float scale; uint r9, flo, fhi; };
layout(buffer_reference, std430) buffer F { uint v[]; };
layout(location = 0) in vec4 cpin[];
layout(location = 0) out vec4 cpout[];
float fac(F f, uint k) { return unpackHalf2x16(f.v[k >> 1])[k & 1u] * scale; }
void main() {
    cpout[gl_InvocationID] = cpin[gl_InvocationID];
    gl_out[gl_InvocationID].gl_Position = gl_in[gl_InvocationID].gl_Position;
    if (gl_InvocationID == 0) {
        F f = F(uint64_t(flo) | (uint64_t(fhi) << 32));
        uint b = gl_PrimitiveID * 6u;
        for (uint i = 0u; i < 4u; i++) gl_TessLevelOuter[i] = fac(f, b + i);
        gl_TessLevelInner[0] = fac(f, b + 4u);
        gl_TessLevelInner[1] = fac(f, b + 5u);
    }
}
