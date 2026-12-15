#version 450
// M10 (15-dic): otab.frag reading gl_ViewIndex in a multiview pass (view mask 3): how the driver gives a fragment its
// view index when the vertex stage instances the views in the shader (fragment sreg 11 stops the compiler)
#extension GL_EXT_buffer_reference : require
#extension GL_EXT_shader_explicit_arithmetic_types_int64 : require
#extension GL_EXT_scalar_block_layout : require
#extension GL_EXT_nonuniform_qualifier : require
#extension GL_EXT_multiview : require
layout(push_constant) uniform R { uint r0, r1, r2, r3, r4, r5, r6, r7, r8, r9, r10, r11; };
layout(set = 1, binding = 640, scalar) uniform T { uint64_t t[31]; };
layout(set = 1, binding = 34) uniform texture2D tx;
layout(set = 1, binding = 162) uniform sampler sm;
layout(set = 2, binding = 0) uniform texture2D ht[];
layout(set = 2, binding = 1) uniform sampler hs[];
layout(set = 2, binding = 3) uniform textureBuffer hu[];
layout(buffer_reference, scalar) buffer U { vec4 v[]; };
layout(location = 0) in vec4 col;
layout(location = 0) out vec4 o;
void main() {
    U a = U(t[2]);
    uint k = uint(gl_FragCoord.x);
    o = col * a.v[0] + texture(sampler2D(tx, sm), gl_FragCoord.xy / 64.0)
        + texture(sampler2D(ht[nonuniformEXT(r4)], hs[nonuniformEXT(r5)]), gl_FragCoord.xy / 64.0) + texelFetch(hu[r4], int(k)) + vec4(float(gl_ViewIndex));
}
