// SPDX-License-Identifier: GPL-3.0-only
// S10 (docs/AUDITORIA-REFERENCIA.md): the patterns the reference's translator was fixed for (2.9-3.2), one kernel each,
// so the cloud translates Apple's AIR of each (build_audit.sh, Mac) and compiles it with NVIDIA's compiler
#include <metal_stdlib>
using namespace metal;

// s10_struct: a value stored in a local struct and read in a helper that is not inlined
struct S10Local { float a; uint b; float4 c; };
__attribute__((noinline)) float s10_read(thread const S10Local &l, uint k) { return l.a + float(l.b) + l.c[k & 3]; }
kernel void s10_struct(device float *o [[buffer(0)]], uint i [[thread_position_in_grid]]) {
    S10Local l; l.a = float(i); l.b = i * 3; l.c = float4(1, 2, 3, 4) * float(i);
    o[i] = s10_read(l, i);
}

// s10_unaligned: wide reads at offsets that are not a multiple of their size (packed vectors, a float4 out of a byte buffer
// at 4-byte but not 16-byte alignment). An offset that is not a multiple of 4 is not valid Metal: Apple's compiler marks
// the float loads align 4 (19-dic, k1-results/s10val-20261219-1730: +1 gave 64 of 64 wrong on NVIDIA, as the IR allows)
kernel void s10_unaligned(device const uchar *b [[buffer(0)]], device const packed_float3 *p [[buffer(1)]],
                          device float *o [[buffer(2)]], uint i [[thread_position_in_grid]]) {
    packed_float4 v = *(device const packed_float4 *)(b + 4 * i + 4);
    float3 q = float3(p[i]);
    o[i] = v.x + v.y + v.z + v.w + q.x + q.y + q.z;
}

// s10_atomics: atomics of Metal 3.1/3.2 (fetch_min/max, compare-exchange, explicit order)
kernel void s10_atomics(device atomic_uint *a [[buffer(0)]], device atomic_int *s [[buffer(1)]], uint i [[thread_position_in_grid]]) {
    atomic_fetch_max_explicit(a, i, memory_order_relaxed);
    atomic_fetch_min_explicit(s, -int(i), memory_order_relaxed);
    uint e = 0;
    atomic_compare_exchange_weak_explicit(a + 1, &e, i, memory_order_relaxed, memory_order_relaxed);
}

// s10_samplers: a program-scope table of samplers, one picked by a condition and one by an index, and an array argument
constant sampler s10_table[2] = { sampler(filter::nearest, address::clamp_to_edge), sampler(filter::linear, address::repeat) };
kernel void s10_samplers(texture2d<float> t [[texture(0)]], array<sampler, 2> sa [[sampler(0)]], device float4 *o [[buffer(0)]],
                         constant uint &k [[buffer(1)]], uint i [[thread_position_in_grid]]) {
    float2 uv = float2(float(i) / 64.0, 0.5);
    sampler pick = (k & 1) ? s10_table[1] : s10_table[0];
    o[i] = t.sample(pick, uv, level(0)) + t.sample(s10_table[k & 1], uv, level(0)) + t.sample(sa[k & 1], uv, level(0));
}

// s10_texfield: a texture kept in a field of a local object and read through it
struct S10Tex { texture2d<float> t; float scale; };
float4 s10_fetch(thread const S10Tex &x, uint2 p) { return x.t.read(p) * x.scale; }
kernel void s10_texfield(texture2d<float> t [[texture(0)]], device float4 *o [[buffer(0)]], uint i [[thread_position_in_grid]]) {
    S10Tex x; x.t = t; x.scale = 2.0;
    o[i] = s10_fetch(x, uint2(i, 0));
}

// s10_texid: a texture reached through its 64-bit resource ID written by the host into an argument buffer (WebGPU's
// bindless path: the field is the texture's gpuResourceID, not an encoder's binding)
struct S10Arg { texture2d<float> t; };
kernel void s10_texid(constant S10Arg &a [[buffer(0)]], device float4 *o [[buffer(1)]], uint i [[thread_position_in_grid]]) {
    o[i] = a.t.read(uint2(i, 0));
}
