// SPDX-License-Identifier: GPL-3.0-only
#version 450
#extension GL_EXT_buffer_reference : require
#extension GL_EXT_shader_explicit_arithmetic_types_int64 : require
#extension GL_EXT_scalar_block_layout : require
// pb48 variants (gen_tess_spv.sh -D...): the control stage of the domain D_QUAD (4 control points in, factors 4 outer + 2
// inner), D_TRI (3, 3 + 1) or D_ISO (2, 2 outer); the factors come from the buffer at address-table entry 1 as in tq.tesc.
// NOUT: control points out (default: as in); PATCHVAR: a per-patch vec4 (location 4); EXTRA: a second per-control-point vec4.
#if defined(D_QUAD)
#  define NIN 4
#  define NF 6u
#elif defined(D_TRI)
#  define NIN 3
#  define NF 4u
#else
#  define NIN 2
#  define NF 2u
#endif
#ifndef NOUT
#  define NOUT NIN
#endif
layout(vertices = NOUT) out;
layout(push_constant) uniform R { uint r0, r1, r2, r3, r4, r5, r6, r7, r8, r9, r10, r11; };
layout(set = 0, binding = 640, scalar) uniform T { uint64_t t[31]; };
layout(buffer_reference, scalar) buffer F { float v[]; };
// FPUSH (pb50): the factor buffer's address in push words r10/r11 instead of address-table entry 1 (NVGMetal's table has no free slot)
layout(location = 0) in vec4 cpin[];
layout(location = 0) out vec4 cpout[];
#ifdef EXTRA
layout(location = 1) in vec4 cp2in[];
layout(location = 1) out vec4 cp2out[];
#endif
#ifdef PATCHVAR
layout(location = 4) patch out vec4 pv;
#endif
void main() {
    uint i = gl_InvocationID;
    uint j = i < uint(NIN) ? i : uint(NIN) - 1u;
#ifdef JUNK   // pb52: code only, same interface
    cpout[gl_InvocationID] = cpin[j] * 1.0009765625 + vec4(0.0009765625);
#else
    cpout[gl_InvocationID] = cpin[j];
#endif
    gl_out[gl_InvocationID].gl_Position = gl_in[j].gl_Position;
#ifdef EXTRA
    cp2out[gl_InvocationID] = cp2in[j] * 2.0;
#endif
    if (i == 0u) {
#ifdef FPUSH
        F f = F(uint64_t(r10) | (uint64_t(r11) << 32));
#else
        F f = F(t[1]);
#endif
        uint b = gl_PrimitiveID * NF;
        gl_TessLevelOuter[0] = f.v[b]; gl_TessLevelOuter[1] = f.v[b + 1u];
#if defined(D_QUAD)
        gl_TessLevelOuter[2] = f.v[b + 2u]; gl_TessLevelOuter[3] = f.v[b + 3u];
        gl_TessLevelInner[0] = f.v[b + 4u]; gl_TessLevelInner[1] = f.v[b + 5u];
#elif defined(D_TRI)
        gl_TessLevelOuter[2] = f.v[b + 2u];
        gl_TessLevelInner[0] = f.v[b + 3u];
#endif
#ifdef PATCHVAR
        pv = vec4(float(gl_PrimitiveID), f.v[b], 1.0, 0.0);
#endif
    }
}
