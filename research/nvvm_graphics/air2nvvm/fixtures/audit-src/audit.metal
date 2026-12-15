// SPDX-License-Identifier: Apache-2.0
// Reference audit (docs/AUDITORIA-REFERENCIA.md S1-S9, S11): one function per AIR feature, compiled on the Mac by
// build_audit.sh (xcrun metal, macOS 15 SDK) to audit.air / audit.ll, the AIR air2nvvm is taught from.
#include <metal_stdlib>
using namespace metal;

struct vo { float4 p [[position]]; float2 uv; float4 c; };

// S1: calculate_clamped_lod / calculate_unclamped_lod
fragment float4 a_lod(vo in [[stage_in]], texture2d<float> t [[texture(0)]], sampler s [[sampler(0)]]) {
    float a = t.calculate_clamped_lod(s, in.uv), b = t.calculate_unclamped_lod(s, in.uv);
    return float4(a, b, 0, 1);
}

// S2: interpolant<T> (center, centroid, sample, offset)
struct vi { float4 p [[position]]; interpolant<float4, interpolation::perspective> c; interpolant<float2, interpolation::no_perspective> uv; };
fragment float4 a_interp(vi in [[stage_in]], uint sid [[sample_id]]) {
    return in.c.interpolate_at_center() + in.c.interpolate_at_centroid() + in.c.interpolate_at_sample(sid) +
           in.c.interpolate_at_offset(float2(0.25, 0.75)) + float4(in.uv.interpolate_at_center(), 0, 0);
}

// S3: stencil export
struct so { float4 c [[color(0)]]; uint s [[stencil]]; };
fragment so a_stencil(vo in [[stage_in]]) { so o; o.c = in.c; o.s = uint(in.uv.x * 255.0); return o; }

// S4: simdgroup_matrix 8x8 (load, multiply_accumulate, store), float and half
kernel void a_simdmat(device const float *A [[buffer(0)]], device const float *B [[buffer(1)]], device float *C [[buffer(2)]],
                      device const half *Ah [[buffer(3)]], device half *Ch [[buffer(4)]]) {
    simdgroup_float8x8 a, b, c = make_filled_simdgroup_matrix<float, 8, 8>(0.0f);
    simdgroup_load(a, A, 8); simdgroup_load(b, B, 8);
    simdgroup_multiply_accumulate(c, a, b, c);
    simdgroup_store(c, C, 8);
    simdgroup_half8x8 ha, hc;
    simdgroup_load(ha, Ah, 8); simdgroup_multiply(hc, ha, ha); simdgroup_store(hc, Ch, 8);
}

// S5: texture atomics and texture fence
kernel void a_texatomic(texture2d<uint, access::read_write> t [[texture(0)]], texture2d<int, access::read_write> ti [[texture(1)]],
                        texture2d<float, access::read_write> tf [[texture(2)]], device uint *o [[buffer(0)]], uint2 g [[thread_position_in_grid]]) {
    uint4 a = t.atomic_fetch_add(g, 1u);
    uint4 b = t.atomic_fetch_max(g, 7u);
    int4 c = ti.atomic_fetch_min(g, -3);
    uint4 x = t.atomic_exchange(g, 5u);
    uint4 e = 9u; bool ok = t.atomic_compare_exchange_weak(g, &e, 11u);
    t.atomic_store(g, 3u);
    uint4 l = t.atomic_load(g);
    tf.write(float4(1), g); tf.fence(); float4 r = tf.read(g);
    o[g.x] = a.x + b.x + uint(c.x) + x.x + (ok ? 1 : 0) + l.x + uint(r.x);
}

// S6: raster order groups
fragment void a_rog(vo in [[stage_in]], texture2d<float, access::read_write> t [[texture(0), raster_order_group(0)]]) {
    uint2 p = uint2(in.p.xy); t.write(t.read(p) + in.c, p);
}

// S7: barycentric coordinates
fragment float4 a_bary(vo in [[stage_in]], float3 b [[barycentric_coord]]) { return float4(b, 1); }

// S8: sample positions
fragment float4 a_samplepos(vo in [[stage_in]], uint sid [[sample_id]]) { return float4(get_sample_position(sid), 0, 1); }

// S9: threadgroup float and 64-bit atomics, device float add, 64-bit max
kernel void a_atomics(device atomic_float *f [[buffer(0)]], device atomic_ulong *u64 [[buffer(1)]], device uint *o [[buffer(2)]],
                      uint i [[thread_index_in_threadgroup]]) {
    threadgroup atomic_float tf; threadgroup atomic_uint tu;
    if (i == 0) { atomic_store_explicit(&tf, 0.0f, memory_order_relaxed); atomic_store_explicit(&tu, 0u, memory_order_relaxed); }
    threadgroup_barrier(mem_flags::mem_threadgroup);
    atomic_fetch_add_explicit(&tf, 1.5f, memory_order_relaxed);
    atomic_fetch_add_explicit(&tu, 1u, memory_order_relaxed);
    atomic_fetch_add_explicit(f, 0.5f, memory_order_relaxed);
    atomic_max_explicit(u64, (ulong)i << 33, memory_order_relaxed);
    threadgroup_barrier(mem_flags::mem_threadgroup);
    if (i == 0) o[0] = uint(atomic_load_explicit(&tf, memory_order_relaxed)) + atomic_load_explicit(&tu, memory_order_relaxed);
}

// S11: imageblocks (tile functions): a kernel tile function over an explicit imageblock
struct ib { float4 c [[color(0)]]; };
kernel void a_tile(imageblock<ib, imageblock_layout_implicit> b, ushort2 lid [[thread_position_in_threadgroup]]) {
    ib v = b.read(lid); v.c *= 0.5; b.write(v, lid);
}
