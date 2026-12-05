// NVGMetal package "argumentos" probe kernels (nvgmetal_args.m): argument buffers encoded with MTLArgumentEncoder
// (pointer + constant, then texture + sampler), a tier-2 struct written by the CPU (gpuAddress and gpuResourceID),
// an indirect dispatch whose grid the shader reads back, and a fill into a no-copy buffer.
#include <metal_stdlib>
using namespace metal;

struct ArgsData {
    device uint *out [[id(0)]];
    uint4 k [[id(1)]];
};
kernel void probe_argbuf_data(constant ArgsData &a [[buffer(0)]], uint gid [[thread_position_in_grid]])
{
    a.out[gid] = gid * a.k.x + a.k.w;
}

struct ArgsTex {
    texture2d<float> tex [[id(0)]];
    sampler smp [[id(1)]];
    device uint *out [[id(2)]];
};
kernel void probe_argbuf_tex(constant ArgsTex &a [[buffer(0)]], uint gid [[thread_position_in_grid]])
{
    a.out[gid] = pack_float_to_unorm4x8(a.tex.sample(a.smp, float2(0.5f, 0.5f)));
}

// Metal 3 bindless: the CPU writes the handles itself (texture.gpuResourceID, buffer.gpuAddress)
struct Bindless {
    texture2d<float> tex;
    device uint *out;
    uint mul;
};
kernel void probe_bindless(device const Bindless *b [[buffer(0)]], uint gid [[thread_position_in_grid]])
{
    b->out[gid] = pack_float_to_unorm4x8(b->tex.read(uint2(0, 0))) + gid * b->mul;
}

kernel void probe_indirect(device uint *out [[buffer(0)]], uint2 pos [[thread_position_in_grid]],
                           uint2 tpg [[threads_per_grid]], uint2 tgpg [[threadgroups_per_grid]])
{
    uint i = pos.y * tpg.x + pos.x;
    out[2 * i] = tpg.x | tpg.y << 16;
    out[2 * i + 1] = tgpg.x | tgpg.y << 16;
}

kernel void probe_nocopy(device uint *out [[buffer(0)]], uint gid [[thread_position_in_grid]])
{
    out[gid] = gid * 3u + 7u;
}
