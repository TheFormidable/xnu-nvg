#version 450
// pb53 (ICB by GPU): a vertex function that finds its buffer table by PUSH CONSTANT (words 2-3), not by set 0 binding 640:
// push -> table of u64 -> buffer, the way a GPU-encoded ICB command would carry its own bindings
#extension GL_EXT_buffer_reference : require
#extension GL_EXT_shader_explicit_arithmetic_types_int64 : require
#extension GL_EXT_scalar_block_layout : require
layout(push_constant) uniform R { uint r0, r1, r2, r3, r4, r5, r6, r7, r8, r9, r10, r11; };
layout(buffer_reference, scalar) buffer T { uint64_t t[]; };
layout(buffer_reference, scalar) buffer P { vec4 v[]; };
layout(location = 0) out vec4 col;
void main() {
    T tab = T(uint64_t(r2) | uint64_t(r3) << 32);
    P p = P(tab.t[0]);
    vec4 q = p.v[gl_VertexIndex];
    col = q;
    gl_Position = vec4(q.xy, 0.0, 1.0);
}
