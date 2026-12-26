// SPDX-License-Identifier: GPL-3.0-only
// Corpus for intersection functions and intersection function tables (M36): the AIR of the functions, of the table argument
// and of air.intersect with a non-null table. Compile with Apple's compiler on the Mac (build_rt_corpus.sh).
#include <metal_stdlib>
#include <metal_raytracing>
using namespace metal;
using namespace metal::raytracing;

struct Payload { uint hits; float t; };

// a triangle function: rejects the left half of the triangle (barycentric x above 0.5)
[[intersection(triangle, triangle_data)]]
bool triReject(float2 bary [[barycentric_coord]], uint prim [[primitive_id]], ray_data Payload &p [[payload]])
{
    p.hits += 1;
    return bary.x < 0.5f;
}

// a box function: a sphere of radius r[primitive] at the origin
struct BoxHit { bool accept [[accept_intersection]]; float distance [[distance]]; };
[[intersection(bounding_box)]]
BoxHit sphereHit(float3 o [[origin]], float3 d [[direction]], float tmin [[min_distance]], float tmax [[max_distance]],
                 uint prim [[primitive_id]], uint geom [[geometry_id]], const device float *radius [[buffer(0)]])
{
    float r = radius[prim];
    float b = dot(o, d), c = dot(o, o) - r * r, disc = b * b - c;
    if (disc < 0.0f) return { false, 0.0f };
    float t = -b - sqrt(disc);
    return { t >= tmin && t <= tmax, t };
}

kernel void rayTable(primitive_acceleration_structure accel [[buffer(0)]], device uint *out [[buffer(1)]],
                     intersection_function_table<triangle_data> table [[buffer(2)]], uint i [[thread_position_in_grid]])
{
    ray r;
    r.origin = float3((i & 1u) ? 3.0f : 0.0f, 0.0f, 1.0f);
    r.direction = float3(0.0f, 0.0f, -1.0f);
    r.min_distance = 0.001f;
    r.max_distance = 10.0f;
    Payload p = { 0, 0.0f };
    intersector<triangle_data> isect;
    intersection_result<triangle_data> res = isect.intersect(r, accel, table, p);
    out[i] = res.type == intersection_type::triangle ? p.hits : 0u;
}
