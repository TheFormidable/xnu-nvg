// M12 phase 2: indirect command buffers encoded by a kernel (Apple's AIR of the encode intrinsics)
#include <metal_stdlib>
using namespace metal;

struct IcbArgs {
    command_buffer cmd [[id(0)]];
    render_pipeline_state pso [[id(1)]];
    device float4 *verts [[id(2)]];
    constant float4 *frag [[id(3)]];
    device const ushort *idx [[id(4)]];
};
kernel void m12_encode_draw(device IcbArgs &a [[buffer(0)]], constant uint &n [[buffer(1)]], uint i [[thread_position_in_grid]])
{
    render_command c(a.cmd, i);
    if (i >= n) { c.reset(); return; }
    c.set_render_pipeline_state(a.pso);
    c.set_vertex_buffer(a.verts + 3 * i, 0);
    c.set_fragment_buffer(a.frag, 1);
    if (i & 1) c.draw_indexed_primitives(primitive_type::triangle, 3, a.idx, 2, 0, 0);
    else c.draw_primitives(primitive_type::triangle, 3 * i, 3, 1, i);
}

struct IcbComputeArgs {
    command_buffer cmd [[id(0)]];
    compute_pipeline_state pso [[id(1)]];
    device uint *out [[id(2)]];
};
kernel void m12_encode_dispatch(device IcbComputeArgs &a [[buffer(0)]], uint i [[thread_position_in_grid]])
{
    compute_command c(a.cmd, i);
    c.set_compute_pipeline_state(a.pso);
    c.set_kernel_buffer(a.out + 64 * i, 0);
    c.set_threadgroup_memory_length(256, 0);
    if (i & 1) c.concurrent_dispatch_threads(uint3(64, 1, 1), uint3(32, 1, 1));
    else c.concurrent_dispatch_threadgroups(uint3(2, 1, 1), uint3(32, 1, 1));
    c.set_barrier();
}

// a copy of one command into another, and the size the encoder sees
kernel void m12_copy(device IcbArgs &a [[buffer(0)]], device uint *sz [[buffer(1)]], uint i [[thread_position_in_grid]])
{
    if (i == 0) sz[0] = a.cmd.size();
    render_command src(a.cmd, 0), dst(a.cmd, i + 1);
    dst.copy_command(src);
}
