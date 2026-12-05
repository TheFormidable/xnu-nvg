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
