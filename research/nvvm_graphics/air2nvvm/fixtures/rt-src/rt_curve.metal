// curve_data corpus for air2nvvm (M36 curves): the AIR of Apple's compiler, not run
#include <metal_stdlib>
#include <metal_raytracing>
using namespace metal;
using namespace metal::raytracing;

kernel void curveHit(primitive_acceleration_structure accel [[buffer(0)]], device float4 *out [[buffer(1)]], uint i [[thread_position_in_grid]])
{
    ray r(float3(0.0f, 0.0f, 1.0f), float3(0.0f, 0.0f, -1.0f), 0.001f, 10.0f);
    intersector<triangle_data, curve_data> isect;
    isect.assume_geometry_type(geometry_type::curve | geometry_type::triangle);
    intersection_result<triangle_data, curve_data> res = isect.intersect(r, accel);
    out[i] = float4(float(res.type), res.distance, res.curve_parameter, float(res.primitive_id));
}
kernel void curveInst(instance_acceleration_structure accel [[buffer(0)]], device float4 *out [[buffer(1)]], uint i [[thread_position_in_grid]])
{
    ray r(float3(0.0f, 0.0f, 1.0f), float3(0.0f, 0.0f, -1.0f), 0.001f, 10.0f);
    intersector<curve_data, instancing> isect;
    isect.assume_geometry_type(geometry_type::curve);
    intersection_result<curve_data, instancing> res = isect.intersect(r, accel);
    out[i] = float4(float(res.type), res.distance, res.curve_parameter, float(res.instance_id));
}
kernel void curveQuery(primitive_acceleration_structure accel [[buffer(0)]], device float4 *out [[buffer(1)]], uint i [[thread_position_in_grid]])
{
    ray r(float3(0.0f, 0.0f, 1.0f), float3(0.0f, 0.0f, -1.0f), 0.001f, 10.0f);
    intersection_query<curve_data> q(r, accel);
    while (q.next()) { }
    out[i] = float4(float(q.get_committed_intersection_type()), q.get_committed_distance(), q.get_committed_curve_parameter(), 0.0f);
}
