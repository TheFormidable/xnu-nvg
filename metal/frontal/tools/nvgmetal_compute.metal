// NVGMetal F1 probe kernels (nvgmetal_compute.m): buffers through the table, the grid edge, threadgroup memory
// (the kernel's own and a [[threadgroup(0)]] argument), and function constants by index and by name.
#include <metal_stdlib>
using namespace metal;

constant uint fc_mul [[function_constant(0)]];
constant uint fc_add [[function_constant(1)]];

kernel void probe_fill(device uint *out [[buffer(0)]], constant uint &n [[buffer(1)]], uint gid [[thread_position_in_grid]])
{
    if (gid < n) out[gid] = gid * 3u + 7u;
}

kernel void probe_copy(device const uint *in [[buffer(0)]], device uint *out [[buffer(1)]], uint gid [[thread_position_in_grid]])
{
    out[gid] = in[gid] ^ 0x5a5a5a5au;
}

[[max_total_threads_per_threadgroup(64)]]
kernel void probe_shared(device const uint *in [[buffer(0)]], device uint *out [[buffer(1)]],
                         threadgroup uint *dyn [[threadgroup(0)]],
                         uint tid [[thread_position_in_threadgroup]], uint gid [[thread_position_in_grid]])
{
    threadgroup uint own[64];
    own[tid] = in[gid];
    dyn[tid] = gid;
    threadgroup_barrier(mem_flags::mem_threadgroup);
    out[gid] = own[63u - tid] + dyn[63u - tid];
}

kernel void probe_fc(device uint *out [[buffer(0)]], uint gid [[thread_position_in_grid]])
{
    out[gid] = gid * fc_mul + fc_add;
}

// a write / read_write texture at the level the shader chooses (nvgmetal_compute.m "levels"): each level gets
// (level << 16 | y << 8 | x) written at the level lod[0] + k picks, then read back at the same level into out
kernel void probe_levels(texture2d<uint, access::read_write> t [[texture(0)]], device const uint *lod [[buffer(0)]],
                         device uint *out [[buffer(1)]], uint2 g [[thread_position_in_grid]])
{
    for (uint k = 0; k < 4; k++) {
        uint l = lod[0] + k, w = 16u >> l;
        if (g.x < w && g.y < w) t.write(uint4(l << 16 | g.y << 8 | g.x, 0, 0, 0), g, l);
    }
    for (uint k = 0; k < 4; k++) {
        uint l = lod[0] + k, w = 16u >> l;
        if (g.x < w && g.y < w) out[k * 256 + g.y * 16 + g.x] = t.read(g, l).x + 1u;
    }
}

// the same through an argument buffer (Tier 2: the texture's gpuResourceID in a device buffer, useResource)
struct LevelsArgs { texture2d<uint, access::read_write> t; };
kernel void probe_levels_ab(device const LevelsArgs &a [[buffer(2)]], device const uint *lod [[buffer(0)]],
                            device uint *out [[buffer(1)]], uint2 g [[thread_position_in_grid]])
{
    for (uint k = 0; k < 4; k++) {
        uint l = lod[0] + k, w = 16u >> l;
        if (g.x < w && g.y < w) a.t.write(uint4(l << 16 | g.y << 8 | g.x, 0, 0, 0), g, l);
    }
    for (uint k = 0; k < 4; k++) {
        uint l = lod[0] + k, w = 16u >> l;
        if (g.x < w && g.y < w) out[k * 256 + g.y * 16 + g.x] = a.t.read(g, l).x + 1u;
    }
}

// simdmat (nvgmetal_compute.m): simdgroup_float8x8 load, multiply_accumulate and store, and a transposed load, by one
// simdgroup: C = A * B + diag(1), D = transpose(A) * B (A at origin (0, 0) of a 16-wide matrix)
kernel void probe_simdmat(device const float *A [[buffer(0)]], device const float *B [[buffer(1)]], device float *C [[buffer(2)]],
                          device float *D [[buffer(3)]])
{
    simdgroup_float8x8 a, b, c = simdgroup_float8x8(1.0f), d;
    simdgroup_load(a, A, 16); simdgroup_load(b, B, 8);
    simdgroup_multiply_accumulate(c, a, b, c);
    simdgroup_store(c, C, 8);
    simdgroup_load(a, A, 16, ulong2(0, 0), true);
    simdgroup_multiply(d, a, b);
    simdgroup_store(d, D, 8);
}

// stagein (nvgmetal_compute.m): a kernel's [[stage_in]] from a stageInputDescriptor (float4 + uint2 interleaved in
// buffer 0, stride 32; half2 in buffer 1, stride 4)
struct probe_si { float4 a [[attribute(0)]]; uint2 b [[attribute(1)]]; half2 c [[attribute(2)]]; };
kernel void probe_stagein(probe_si in [[stage_in]], device float4 *o [[buffer(3)]], uint i [[thread_position_in_grid]])
{
    o[i] = in.a + float4(float(in.b.x), float(in.b.y), float(in.c.x), float(in.c.y));
}

// vft (nvgmetal_compute.m, M5): a kernel calls one of two visible functions through a visible function table, the
// entry chosen per thread (i % 3: entry 2 is left empty)
[[visible]] float probe_vis_twice(float x) { return 2.0f * x; }
[[visible]] float probe_vis_plus(float x) { return x + 100.0f; }
kernel void probe_vft(visible_function_table<float(float)> t [[buffer(0)]], device float *o [[buffer(1)]],
                      uint i [[thread_position_in_grid]])
{
    o[i] = (i % 3) == 2 ? -1.0f : t[i % 3](float(i));
}
// cube-write (ronda 57: Brave's ANGLE generateCubeMipmaps tripped air2nvvm): a storage cube written face by face,
// (uint2 coord, uint face) as Metal's texturecube::write takes them; each texel = its x, y and face
kernel void probe_cube_write(texturecube<float, access::write> t [[texture(0)]], uint3 g [[thread_position_in_grid]])
{
    t.write(float4(float(g.x) / 255.0, float(g.y) / 255.0, float(g.z) / 255.0, 1.0), g.xy, g.z);
}
