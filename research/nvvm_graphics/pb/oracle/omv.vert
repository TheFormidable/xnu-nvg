#version 450
// M10 (15-dic): otab.vert in a multiview pass (view mask 3) reading gl_ViewIndex. pb41 oracle (NVGMetal graphics layout): a vertex function with its address table at set 0 binding 640, a sampled
// texture at 32+n and a sampler at 160+n (vertex texture reads), and the heap's sampled images and samplers; and
// (pb41v, 14-dic) a load from the heap's storage images (set 2 binding 2): the record words the ICD resolves for it
#extension GL_EXT_buffer_reference : require
#extension GL_EXT_shader_explicit_arithmetic_types_int64 : require
#extension GL_EXT_scalar_block_layout : require
#extension GL_EXT_nonuniform_qualifier : require
#extension GL_EXT_multiview : require
layout(push_constant) uniform R { uint r0, r1, r2, r3, r4, r5, r6, r7, r8, r9, r10, r11; };
layout(set = 0, binding = 640, scalar) uniform T { uint64_t t[31]; };
layout(set = 0, binding = 32) uniform texture2D tx;
layout(set = 0, binding = 160) uniform sampler sm;
layout(set = 2, binding = 0) uniform texture2D ht[];
layout(set = 2, binding = 1) uniform sampler hs[];
layout(set = 2, binding = 2, r32ui) uniform readonly uimage2D hi[];
layout(buffer_reference, scalar) buffer P { vec4 v[]; };
layout(location = 0) out vec4 col;
void main() {
    P p = P(t[0]);
    vec4 q = p.v[gl_VertexIndex];
    col = textureLod(sampler2D(tx, sm), q.zw, 0.0) + textureLod(sampler2D(ht[nonuniformEXT(r0)], hs[nonuniformEXT(r1)]), q.zw, 0.0) + vec4(imageLoad(hi[nonuniformEXT(r2)], ivec2(q.zw)).x);
    gl_Position = vec4(q.xy + vec2(float(gl_ViewIndex)), 0.0, 1.0);
}
