// SPDX-License-Identifier: GPL-3.0-only
// nvgmetal_rt's shader (phase 2: it needs the AIR -> NVVM translation of air.intersect.*): one ray per thread against a
// triangle at z = 0 that covers (0, 0) and not (3, 0); thread i casts from x = 3 when odd, else x = 0, straight down.
#include <metal_stdlib>
#include <metal_raytracing>
using namespace metal;
using namespace metal::raytracing;

kernel void rayOracle(primitive_acceleration_structure accel [[buffer(0)]], device uint *out [[buffer(1)]], uint i [[thread_position_in_grid]])
{
    ray r;
    r.origin = float3((i & 1u) ? 3.0f : 0.0f, 0.0f, 1.0f);
    r.direction = float3(0.0f, 0.0f, -1.0f);
    r.min_distance = 0.001f;
    r.max_distance = 10.0f;
    intersector<triangle_data> isect;
    intersection_result<triangle_data> res = isect.intersect(r, accel);
    uint ok = 0;
    if (res.type == intersection_type::triangle) ok = fabs(res.distance - 1.0f) < 0.001f ? 1u : 0u;
    out[i] = ok;
}

// the same rays against an explicit instance structure (no query wrapper): tells the wrapper from the structure's build
kernel void rayInst(instance_acceleration_structure accel [[buffer(0)]], device uint *out [[buffer(1)]], uint i [[thread_position_in_grid]])
{
    ray r;
    r.origin = float3((i & 1u) ? 3.0f : 0.0f, 0.0f, 1.0f);
    r.direction = float3(0.0f, 0.0f, -1.0f);
    r.min_distance = 0.001f;
    r.max_distance = 10.0f;
    intersector<triangle_data, instancing> isect;
    intersection_result<triangle_data, instancing> res = isect.intersect(r, accel);
    uint ok = 0;
    if (res.type == intersection_type::triangle) ok = fabs(res.distance - 1.0f) < 0.001f ? 1u : 0u;
    out[i] = ok;
}

// the structure inside an argument buffer (its member is the structure's address)
struct RtArgs { primitive_acceleration_structure accel [[id(0)]]; };
kernel void rayArg(constant RtArgs &a [[buffer(0)]], device uint *out [[buffer(1)]], uint i [[thread_position_in_grid]])
{
    ray r;
    r.origin = float3((i & 1u) ? 3.0f : 0.0f, 0.0f, 1.0f);
    r.direction = float3(0.0f, 0.0f, -1.0f);
    r.min_distance = 0.001f;
    r.max_distance = 10.0f;
    intersector<triangle_data> isect;
    intersection_result<triangle_data> res = isect.intersect(r, a.accel);
    uint ok = 0;
    if (res.type == intersection_type::triangle) ok = fabs(res.distance - 1.0f) < 0.001f ? 1u : 0u;
    out[i] = ok;
}

// intersection function table: a triangle function that rejects barycentric x >= 0.5 of the second ray's kind
struct RtPayload { uint calls; };
[[intersection(triangle, triangle_data)]]
bool rtReject(uint prim [[primitive_id]], ray_data RtPayload &p [[payload]], const device uint *accept [[buffer(0)]])
{
    p.calls += 1;
    return accept[0] != 0;
}
kernel void rayTable(primitive_acceleration_structure accel [[buffer(0)]], device uint *out [[buffer(1)]],
                     intersection_function_table<triangle_data> table [[buffer(2)]], uint i [[thread_position_in_grid]])
{
    ray r;
    r.origin = float3((i & 1u) ? 3.0f : 0.0f, 0.0f, 1.0f);
    r.direction = float3(0.0f, 0.0f, -1.0f);
    r.min_distance = 0.001f;
    r.max_distance = 10.0f;
    RtPayload p = { 0 };
    intersector<triangle_data> isect;
    intersection_result<triangle_data> res = isect.intersect(r, accel, table, p);
    out[i] = (res.type == intersection_type::triangle ? 1u : 0u) | (p.calls ? 2u : 0u);
}

// a bounding box function: accepts at distance 1 when its buffer says so
struct RtBoxHit { bool accept [[accept_intersection]]; float distance [[distance]]; };
[[intersection(bounding_box)]]
RtBoxHit rtBox(const device uint *accept [[buffer(0)]])
{
    return { accept[0] != 0, 1.0f };
}
kernel void rayBox(primitive_acceleration_structure accel [[buffer(0)]], device uint *out [[buffer(1)]],
                   intersection_function_table<> table [[buffer(2)]], uint i [[thread_position_in_grid]])
{
    ray r;
    r.origin = float3((i & 1u) ? 3.0f : 0.0f, 0.0f, 1.0f);
    r.direction = float3(0.0f, 0.0f, -1.0f);
    r.min_distance = 0.001f;
    r.max_distance = 10.0f;
    intersector<> isect;
    intersection_result<> res = isect.intersect(r, accel, table);
    out[i] = res.type == intersection_type::bounding_box && fabs(res.distance - 1.0f) < 0.001f ? 1u : 0u;
}

// intersection_query: the candidate triangle of a non-opaque geometry is committed by the shader
kernel void rayQuery(primitive_acceleration_structure accel [[buffer(0)]], device uint *out [[buffer(1)]], uint i [[thread_position_in_grid]])
{
    ray r;
    r.origin = float3((i & 1u) ? 3.0f : 0.0f, 0.0f, 1.0f);
    r.direction = float3(0.0f, 0.0f, -1.0f);
    r.min_distance = 0.001f;
    r.max_distance = 10.0f;
    intersection_params params;
    params.force_opacity(forced_opacity::non_opaque);
    intersection_query<triangle_data> q(r, accel, params);
    uint candidates = 0;
    while (q.next()) {
        candidates++;
        q.commit_triangle_intersection();
    }
    bool hit = q.get_committed_intersection_type() == intersection_type::triangle
        && fabs(q.get_committed_distance() - 1.0f) < 0.001f;
    out[i] = hit && candidates == 1 ? 1u : 0u;
}

// ray tracing from the render stages: pixel x is the ray of thread x
struct RtVary { float4 position [[position]]; float hit; };
static inline float rt_one(primitive_acceleration_structure accel, uint i)
{
    ray r;
    r.origin = float3((i & 1u) ? 3.0f : 0.0f, 0.0f, 1.0f);
    r.direction = float3(0.0f, 0.0f, -1.0f);
    r.min_distance = 0.001f;
    r.max_distance = 10.0f;
    intersector<triangle_data> isect;
    intersection_result<triangle_data> res = isect.intersect(r, accel);
    return res.type == intersection_type::triangle && fabs(res.distance - 1.0f) < 0.001f ? 1.0f : 0.0f;
}
vertex RtVary rtVertex(uint v [[vertex_id]])
{
    RtVary o;
    o.position = float4(v == 1 ? 3.0f : -1.0f, v == 2 ? 3.0f : -1.0f, 0.0f, 1.0f);
    o.hit = 0.0f;
    return o;
}
// the vertex stage traces the hit ray once: every vertex carries 1
vertex RtVary rtVertexTrace(uint v [[vertex_id]], primitive_acceleration_structure accel [[buffer(0)]])
{
    RtVary o;
    o.position = float4(v == 1 ? 3.0f : -1.0f, v == 2 ? 3.0f : -1.0f, 0.0f, 1.0f);
    o.hit = rt_one(accel, 0);
    return o;
}
fragment float4 rtFragment(RtVary in [[stage_in]], primitive_acceleration_structure accel [[buffer(0)]])
{
    return float4(rt_one(accel, uint(in.position.x)), 0.0f, 0.0f, 1.0f);
}
fragment float4 rtPass(RtVary in [[stage_in]])
{
    return float4(in.hit, 0.0f, 0.0f, 1.0f);
}

// curves: a straight segment along x at z = 0, radius 0.1; thread x = 0 hits it at distance 0.9, x = 3 misses
kernel void rayCurve(primitive_acceleration_structure accel [[buffer(0)]], device uint *out [[buffer(1)]], uint i [[thread_position_in_grid]])
{
    ray r(float3((i & 1u) ? 3.0f : 0.0f, 0.0f, 1.0f), float3(0.0f, 0.0f, -1.0f), 0.001f, 10.0f);
    intersector<curve_data> isect;
    isect.assume_geometry_type(geometry_type::curve);
    intersection_result<curve_data> res = isect.intersect(r, accel);
    out[i] = res.type == intersection_type::curve && fabs(res.distance - 0.9f) < 0.01f && fabs(res.curve_parameter - 0.5f) < 0.07f ? 1u : 0u;
}
kernel void queryCurve(primitive_acceleration_structure accel [[buffer(0)]], device uint *out [[buffer(1)]], uint i [[thread_position_in_grid]])
{
    ray r(float3((i & 1u) ? 3.0f : 0.0f, 0.0f, 1.0f), float3(0.0f, 0.0f, -1.0f), 0.001f, 10.0f);
    intersection_query<curve_data> q(r, accel);
    while (q.next()) { }
    out[i] = q.get_committed_intersection_type() == intersection_type::curve && fabs(q.get_committed_distance() - 0.9f) < 0.01f
             && fabs(q.get_committed_curve_parameter() - 0.5f) < 0.07f ? 1u : 0u;
}
