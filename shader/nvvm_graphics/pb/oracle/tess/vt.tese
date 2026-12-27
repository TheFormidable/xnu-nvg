// SPDX-License-Identifier: GPL-3.0-only
#version 450
#extension GL_EXT_buffer_reference : require
#extension GL_EXT_shader_explicit_arithmetic_types_int64 : require
#extension GL_EXT_scalar_block_layout : require
// pb48 variants: the evaluation stage. D_QUAD/D_TRI/D_ISO; SPACING (equal_spacing | fractional_even_spacing |
// fractional_odd_spacing); WINDING (cw | ccw); POINTM (empty | , point_mode); NCP: control points it reads; PATCHVAR; EXTRA.
#if defined(D_QUAD)
#  define DOM quads
#elif defined(D_TRI)
#  define DOM triangles
#else
#  define DOM isolines
#endif
#ifndef NCP
#  define NCP 4
#endif
layout(DOM, SPACING, WINDING POINTM) in;
layout(push_constant) uniform R { uint r0, r1, r2, r3, r4, r5, r6, r7, r8, r9, r10, r11; };
layout(set = 0, binding = 640, scalar) uniform T { uint64_t t[31]; };
#ifdef RES
// RES (pb50): what a post-tessellation vertex function reads under the widened layout: a vertex-set texture (32) and sampler (160),
// the heap's sampled images and samplers (set 2, bindings 0 and 1, indexed non-uniformly by push words), a buffer through the table
#extension GL_EXT_nonuniform_qualifier : require
layout(set = 0, binding = 32) uniform texture2D tx;
layout(set = 0, binding = 160) uniform sampler sm;
layout(set = 2, binding = 0) uniform texture2D ht[];
layout(set = 2, binding = 1) uniform sampler hs[];
layout(buffer_reference, scalar) buffer Q { vec4 v[]; };
#endif
#if defined(STG) || defined(SST) || defined(SLD)
// 20-dic (M43): an evaluation stage that stores to device memory (STG, through the table), writes a storage texture
// of set 0 (SST, 480) or only reads one (SLD)
#extension GL_EXT_buffer_reference : require
layout(buffer_reference, scalar) buffer W { vec4 v[]; };
layout(set = 0, binding = 480, r32ui) uniform uimage2D sti;
#endif
layout(location = 0) in vec4 cp[];
layout(location = 0) out vec4 col;
#ifdef EXTRA
layout(location = 1) in vec4 cp2[];
layout(location = 1) out vec4 col2;
#endif
#ifdef PATCHVAR
layout(location = 4) patch in vec4 pv;
#endif
void main() {
    vec4 p, c;
#if defined(D_QUAD)
    vec2 uv = gl_TessCoord.xy;
    vec4 a = mix(cp[0], cp[1], uv.x), b = mix(cp[NCP > 3 ? 3 : 2], cp[2], uv.x);
    p = mix(a, b, uv.y);
    c = vec4(uv, float(gl_PrimitiveID), float(r0));
#elif defined(D_TRI)
    vec3 w = gl_TessCoord;
    p = cp[0] * w.x + cp[1] * w.y + cp[2] * w.z;
    c = vec4(w, float(gl_PrimitiveID));
#else
    vec2 uv = gl_TessCoord.xy;
    p = mix(cp[0], cp[1], uv.x) + vec4(0.0, uv.y * 0.01, 0.0, 0.0);
    c = vec4(uv, float(gl_PrimitiveID), float(r0));
#endif
#ifdef PATCHVAR
    c += pv;
#endif
#ifdef EXTRA
    col2 = cp2[0] + cp2[1];
#endif
#ifdef RES
    Q q = Q(t[2]);
    c += textureLod(sampler2D(tx, sm), p.zw, 0.0) + textureLod(sampler2D(ht[nonuniformEXT(r0)], hs[nonuniformEXT(r1)]), p.zw, 0.0) + q.v[gl_PrimitiveID];
#endif
#ifdef JUNK   // pb52: code only, same interface
    c = c * 1.0009765625 + vec4(0.0009765625);
#endif
#ifdef ZW     // pb52: reads the control points' z and w, which the evaluation stage did not read
    c += vec4(p.z, p.w, 0.0, 0.0);
#endif
#ifdef STG
    W w = W(t[3]);
    w.v[gl_PrimitiveID] = c;
#endif
#ifdef SST
    imageStore(sti, ivec2(gl_PrimitiveID, 0), uvec4(r6));
#endif
#ifdef SLD
    c += vec4(imageLoad(sti, ivec2(gl_PrimitiveID, 0)).x);
#endif
    col = c;
    gl_Position = vec4(p.xy, 0.0, 1.0);
#ifdef POINT_SIZE
    gl_PointSize = 1.0;
#endif
}
