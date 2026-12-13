#version 450
// pb53: a fragment function with its table by push constant (words 4-5): table[1] -> buffer, read
#extension GL_EXT_buffer_reference : require
#extension GL_EXT_shader_explicit_arithmetic_types_int64 : require
#extension GL_EXT_scalar_block_layout : require
layout(push_constant) uniform R { uint r0, r1, r2, r3, r4, r5, r6, r7, r8, r9, r10, r11; };
layout(buffer_reference, scalar) buffer T { uint64_t t[]; };
layout(buffer_reference, scalar) buffer C { vec4 c[]; };
layout(location = 0) in vec4 col;
layout(location = 0) out vec4 o;
void main() {
    T tab = T(uint64_t(r4) | uint64_t(r5) << 32);
    C cb = C(tab.t[1]);
    o = col * cb.c[0];
}
