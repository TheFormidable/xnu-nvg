#version 450
#extension GL_EXT_buffer_reference : require
#extension GL_EXT_shader_explicit_arithmetic_types_int64 : require
#extension GL_EXT_scalar_block_layout : require
#extension GL_EXT_nonuniform_qualifier : require
#extension GL_EXT_samplerless_texture_functions : require
layout(push_constant) uniform R { uint r0, r1, r2, r3, r4, r5, r6, r7, r8, r9, r10, r11; };
layout(buffer_reference, scalar) buffer U { vec4 v[]; };
layout(set = 1, binding = 32) uniform texture2D tx;
layout(set = 1, binding = 160) uniform sampler sm;
layout(location = 0) in vec4 col;
layout(location = 0) out vec4 o;
void main() {
    vec4 c = col;
    c += texture(sampler2D(tx, sm), gl_FragCoord.xy / 64.0);
    o = c;
}
