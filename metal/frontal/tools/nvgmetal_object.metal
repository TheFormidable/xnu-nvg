// nvgmetal_object (M11 bisection, K1 15-dic ronda 32-34: an object function that reads its [[buffer(0)]] hangs the GPU,
// Xid 109; one without resources draws right). One variant per process (nvgmetal_object.m): same mesh and fragment.
#include <metal_stdlib>
using namespace metal;
struct ob_v { float4 position [[position]]; float4 color; };
struct ob_pl { float4 color; float x0; };
using ob_quad = metal::mesh<ob_v, void, 4, 2, metal::topology::triangle>;
[[mesh]] void ob_mesh(ob_quad m, const object_data ob_pl &pl [[payload]], uint tid [[thread_index_in_threadgroup]])
{
    if (tid < 4) {
        ob_v v;
        v.position = float4(pl.x0 + float(tid & 1), float(tid >> 1) * 2.0 - 1.0, 0.5, 1.0);
        v.color = pl.color;
        m.set_vertex(tid, v);
    }
    if (tid < 6) m.set_index(tid, (tid < 3) ? tid : (tid - 2));
    if (tid == 0) m.set_primitive_count(2);
}
fragment float4 ob_fragment(ob_v in [[stage_in]]) { return in.color; }
// const: no resource (the control)
[[object]] void ob_const(object_data ob_pl &pl [[payload]], mesh_grid_properties mgp, uint tg [[threadgroup_position_in_grid]],
                         uint tid [[thread_index_in_threadgroup]])
{
    if (tid == 0) { pl.color = tg ? float4(0.8, 0.6, 0.0, 1.0) : float4(0.2, 0.4, 0.6, 1.0); pl.x0 = tg ? 0.0 : -1.0; mgp.set_threadgroups_per_grid(uint3(1, 1, 1)); }
}
// buf: col[tg] (shared, private or setObjectBytes, by the host)
[[object]] void ob_buf(object_data ob_pl &pl [[payload]], mesh_grid_properties mgp, uint tg [[threadgroup_position_in_grid]],
                       uint tid [[thread_index_in_threadgroup]], const device float4 *col [[buffer(0)]])
{
    if (tid == 0) { pl.color = col[tg]; pl.x0 = tg ? 0.0 : -1.0; mgp.set_threadgroups_per_grid(uint3(1, 1, 1)); }
}
// idx0: col[0] in both threadgroups (an address that does not depend on the threadgroup)
[[object]] void ob_idx0(object_data ob_pl &pl [[payload]], mesh_grid_properties mgp, uint tg [[threadgroup_position_in_grid]],
                        uint tid [[thread_index_in_threadgroup]], const device float4 *col [[buffer(0)]])
{
    if (tid == 0) { pl.color = col[0]; pl.x0 = tg ? 0.0 : -1.0; mgp.set_threadgroups_per_grid(uint3(1, 1, 1)); }
}
// nogrid: reads col[tg] and launches no mesh threadgroup when its alpha is 1 (the load alone, without a launch): black
[[object]] void ob_nogrid(object_data ob_pl &pl [[payload]], mesh_grid_properties mgp, uint tg [[threadgroup_position_in_grid]],
                          uint tid [[thread_index_in_threadgroup]], const device float4 *col [[buffer(0)]])
{
    if (tid == 0) { float4 c = col[tg]; pl.color = c; pl.x0 = tg ? 0.0 : -1.0; uint n = c.w > 0.5 ? 0u : 1u; mgp.set_threadgroups_per_grid(uint3(n, 1, 1)); }
}
// cbuf: the colour from a constant-address-space buffer
[[object]] void ob_cbuf(object_data ob_pl &pl [[payload]], mesh_grid_properties mgp, uint tg [[threadgroup_position_in_grid]],
                        uint tid [[thread_index_in_threadgroup]], constant float4 *col [[buffer(0)]])
{
    if (tid == 0) { pl.color = col[tg]; pl.x0 = tg ? 0.0 : -1.0; mgp.set_threadgroups_per_grid(uint3(1, 1, 1)); }
}
