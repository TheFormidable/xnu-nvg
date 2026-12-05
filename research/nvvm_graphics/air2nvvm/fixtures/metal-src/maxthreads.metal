// A kernel with [[max_total_threads_per_threadgroup]], a static threadgroup array, a [[threadgroup(0)]] argument
// and function constants (by index and by name): to check how AIR carries each one.
#include <metal_stdlib>
using namespace metal;

constant uint multiplier [[function_constant(0)]];
constant bool use_offset [[function_constant(1)]];

[[max_total_threads_per_threadgroup(64)]]
kernel void maxthreads(device uint *out [[buffer(0)]],
                       threadgroup uint *dyn [[threadgroup(0)]],
                       uint tid [[thread_position_in_threadgroup]],
                       uint gid [[thread_position_in_grid]])
{
    threadgroup uint own[64];
    own[tid] = gid * multiplier;
    dyn[tid] = use_offset ? 1u : 0u;
    threadgroup_barrier(mem_flags::mem_threadgroup);
    out[gid] = own[63 - tid] + dyn[tid];
}
