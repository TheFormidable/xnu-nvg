// pb40 (P19 mode 2): NVGMetal's table layout through nvg_shader_compute_pipeline. nvgl.ll is these two kernels written
// as AIR by hand in the form Apple's compiler gives compute2.metal's (no Metal compiler in the cloud); the .air of this
// file from Apple's compiler can replace it unchanged.
#include <metal_stdlib>
using namespace metal;
kernel void nvglTable(device const uint *i [[buffer(0)]], device uint *o [[buffer(1)]], constant uint2 &p [[buffer(2)]],
                      uint g [[thread_position_in_grid]]) {
    o[g] = i[g] * p.x + p.y;
}
kernel void nvglTableShared(device const uint *i [[buffer(0)]], device uint *o [[buffer(1)]], constant uint2 &p [[buffer(2)]],
                            uint g [[thread_position_in_grid]], uint l [[thread_position_in_threadgroup]]) {
    threadgroup uint s[64];
    s[l] = i[g];
    threadgroup_barrier(mem_flags::mem_threadgroup);
    o[g] = s[63 - l] * p.x + p.y;
}
