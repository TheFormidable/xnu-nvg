#version 450
// S6/rogbuf oracle (19-dic): ofst with a store and no load of device memory (a fragment that only writes a buffer)
#extension GL_EXT_buffer_reference : require
#extension GL_EXT_shader_explicit_arithmetic_types_int64 : require
#extension GL_EXT_scalar_block_layout : require
layout(push_constant) uniform R { uint r0, r1, r2, r3, r4, r5, r6, r7, r8, r9, r10, r11; };
layout(set = 1, binding = 640, scalar) uniform T { uint64_t t[31]; };
layout(buffer_reference, scalar) buffer B { uint v[]; };
layout(location = 0) in vec4 col;
layout(location = 0) out vec4 o;
void main() {
    B b = B(t[0]);
    b.v[uint(gl_FragCoord.x) + 64u * uint(gl_FragCoord.y)] = floatBitsToUint(col.x) + r6;
    o = col;
}
