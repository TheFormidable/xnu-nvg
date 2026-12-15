#version 450
// pb41vs oracle (NVGMetal graphics layout): otab.vert's reads plus the three kinds of vertex store Metal allows
// (vertexPipelineStoresAndAtomics): a storage texture of set 0 (480+n), the heap's storage images (set 2 binding 2)
// and device memory through the address table: the S3 state of a vertex stage that writes
#extension GL_EXT_buffer_reference : require
#extension GL_EXT_shader_explicit_arithmetic_types_int64 : require
#extension GL_EXT_scalar_block_layout : require
#extension GL_EXT_nonuniform_qualifier : require
layout(push_constant) uniform R { uint r0, r1, r2, r3, r4, r5, r6, r7, r8, r9, r10, r11; };
layout(set = 0, binding = 640, scalar) uniform T { uint64_t t[31]; };
layout(set = 0, binding = 32) uniform texture2D tx;
layout(set = 0, binding = 160) uniform sampler sm;
layout(set = 0, binding = 480, r32ui) uniform uimage2D st;
layout(set = 2, binding = 0) uniform texture2D ht[];
layout(set = 2, binding = 1) uniform sampler hs[];
layout(set = 2, binding = 2, r32ui) uniform uimage2D hi[];
layout(buffer_reference, scalar) buffer P { vec4 v[]; };
layout(location = 0) out vec4 col;
void main() {
    P p = P(t[0]);
    vec4 q = p.v[gl_VertexIndex];
    col = textureLod(sampler2D(tx, sm), q.zw, 0.0) + textureLod(sampler2D(ht[nonuniformEXT(r0)], hs[nonuniformEXT(r1)]), q.zw, 0.0)
        + vec4(imageLoad(hi[nonuniformEXT(r2)], ivec2(q.zw)).x);
    imageStore(st, ivec2(gl_VertexIndex, 0), uvec4(floatBitsToUint(q.x)));
    imageStore(hi[nonuniformEXT(r3)], ivec2(gl_VertexIndex, 1), uvec4(7u));
    p.v[gl_VertexIndex + 64] = q * 2.0;
    gl_Position = vec4(q.xy, 0.0, 1.0);
}
