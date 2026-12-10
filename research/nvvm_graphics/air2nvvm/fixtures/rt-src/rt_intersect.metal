// SPDX-License-Identifier: Apache-2.0
// Corpus for the lowering of air.intersect.* / air.intersection_query.* (NVGMetal ray tracing): every kernel changes ONE thing
// relative to isect_default, so the diff of the AIR shows which operand of the call carries it. Compile with Apple's
// compiler on the Mac (build_rt_corpus.sh). The reference semantics are in metal/core/README-rt.md.
#include <metal_stdlib>
#include <metal_raytracing>
using namespace metal;
using namespace metal::raytracing;

struct R { float3 o; float tmin; float3 d; float tmax; };

static ray mk(device const R *r, uint i) { ray x; x.origin = r[i].o; x.direction = r[i].d; x.min_distance = r[i].tmin; x.max_distance = r[i].tmax; return x; }

// ---- the call itself, one result field at a time
kernel void isect_default(primitive_acceleration_structure as [[buffer(0)]], device const R *rays [[buffer(1)]], device uint4 *out [[buffer(2)]], uint i [[thread_position_in_grid]])
{ intersector<triangle_data> s; auto r = s.intersect(mk(rays, i), as); out[i] = uint4((uint)r.type, as_type<uint>(r.distance), r.primitive_id, 0); }
kernel void isect_bary(primitive_acceleration_structure as [[buffer(0)]], device const R *rays [[buffer(1)]], device float4 *out [[buffer(2)]], uint i [[thread_position_in_grid]])
{ intersector<triangle_data> s; auto r = s.intersect(mk(rays, i), as); out[i] = float4(r.triangle_barycentric_coord, 0, 0); }
kernel void isect_geomid(primitive_acceleration_structure as [[buffer(0)]], device const R *rays [[buffer(1)]], device uint4 *out [[buffer(2)]], uint i [[thread_position_in_grid]])
{ intersector<triangle_data> s; auto r = s.intersect(mk(rays, i), as); out[i] = uint4(r.geometry_id, r.primitive_id, 0, 0); }
kernel void isect_frontface(primitive_acceleration_structure as [[buffer(0)]], device const R *rays [[buffer(1)]], device uint *out [[buffer(2)]], uint i [[thread_position_in_grid]])
{ intersector<triangle_data> s; auto r = s.intersect(mk(rays, i), as); out[i] = r.triangle_front_facing ? 1u : 0u; }
kernel void isect_mask(primitive_acceleration_structure as [[buffer(0)]], device const R *rays [[buffer(1)]], device uint *out [[buffer(2)]], uint i [[thread_position_in_grid]])
{ intersector<triangle_data> s; auto r = s.intersect(mk(rays, i), as, i & 0xffu); out[i] = (uint)r.type; }
kernel void isect_instancing(instance_acceleration_structure as [[buffer(0)]], device const R *rays [[buffer(1)]], device uint4 *out [[buffer(2)]], uint i [[thread_position_in_grid]])
{ intersector<triangle_data, instancing> s; auto r = s.intersect(mk(rays, i), as); out[i] = uint4(r.instance_id, r.user_instance_id, r.primitive_id, r.geometry_id); }
kernel void isect_instancing_mask(instance_acceleration_structure as [[buffer(0)]], device const R *rays [[buffer(1)]], device uint *out [[buffer(2)]], uint i [[thread_position_in_grid]])
{ intersector<triangle_data, instancing> s; auto r = s.intersect(mk(rays, i), as, i & 0xffu); out[i] = (uint)r.type; }
kernel void isect_instancing_xform(instance_acceleration_structure as [[buffer(0)]], device const R *rays [[buffer(1)]], device float4 *out [[buffer(2)]], uint i [[thread_position_in_grid]])
{ intersector<triangle_data, instancing> s; auto r = s.intersect(mk(rays, i), as); out[i] = float4(r.world_to_object_transform[3], 0); }
// ---- intersector options, each alone
kernel void isect_any(primitive_acceleration_structure as [[buffer(0)]], device const R *rays [[buffer(1)]], device uint *out [[buffer(2)]], uint i [[thread_position_in_grid]])
{ intersector<triangle_data> s; s.accept_any_intersection(true); out[i] = (uint)s.intersect(mk(rays, i), as).type; }
kernel void isect_cull_back(primitive_acceleration_structure as [[buffer(0)]], device const R *rays [[buffer(1)]], device uint *out [[buffer(2)]], uint i [[thread_position_in_grid]])
{ intersector<triangle_data> s; s.set_triangle_cull_mode(triangle_cull_mode::back); out[i] = (uint)s.intersect(mk(rays, i), as).type; }
kernel void isect_cull_front(primitive_acceleration_structure as [[buffer(0)]], device const R *rays [[buffer(1)]], device uint *out [[buffer(2)]], uint i [[thread_position_in_grid]])
{ intersector<triangle_data> s; s.set_triangle_cull_mode(triangle_cull_mode::front); out[i] = (uint)s.intersect(mk(rays, i), as).type; }
kernel void isect_ccw(primitive_acceleration_structure as [[buffer(0)]], device const R *rays [[buffer(1)]], device uint *out [[buffer(2)]], uint i [[thread_position_in_grid]])
{ intersector<triangle_data> s; s.set_triangle_front_facing_winding(winding::counterclockwise); out[i] = (uint)s.intersect(mk(rays, i), as).type; }
kernel void isect_opaque(primitive_acceleration_structure as [[buffer(0)]], device const R *rays [[buffer(1)]], device uint *out [[buffer(2)]], uint i [[thread_position_in_grid]])
{ intersector<triangle_data> s; s.force_opacity(forced_opacity::opaque); out[i] = (uint)s.intersect(mk(rays, i), as).type; }
kernel void isect_nonopaque(primitive_acceleration_structure as [[buffer(0)]], device const R *rays [[buffer(1)]], device uint *out [[buffer(2)]], uint i [[thread_position_in_grid]])
{ intersector<triangle_data> s; s.force_opacity(forced_opacity::non_opaque); out[i] = (uint)s.intersect(mk(rays, i), as).type; }
kernel void isect_geom_tri(primitive_acceleration_structure as [[buffer(0)]], device const R *rays [[buffer(1)]], device uint *out [[buffer(2)]], uint i [[thread_position_in_grid]])
{ intersector<triangle_data> s; s.assume_geometry_type(geometry_type::triangle); out[i] = (uint)s.intersect(mk(rays, i), as).type; }
kernel void isect_geom_bbox(primitive_acceleration_structure as [[buffer(0)]], device const R *rays [[buffer(1)]], device uint *out [[buffer(2)]], uint i [[thread_position_in_grid]])
{ intersector<> s; s.assume_geometry_type(geometry_type::bounding_box); out[i] = (uint)s.intersect(mk(rays, i), as).type; }
kernel void isect_cullgeom_tri(primitive_acceleration_structure as [[buffer(0)]], device const R *rays [[buffer(1)]], device uint *out [[buffer(2)]], uint i [[thread_position_in_grid]])
{ intersector<triangle_data> s; s.set_geometry_cull_mode(geometry_cull_mode::triangle); out[i] = (uint)s.intersect(mk(rays, i), as).type; }
kernel void isect_cullgeom_bbox(primitive_acceleration_structure as [[buffer(0)]], device const R *rays [[buffer(1)]], device uint *out [[buffer(2)]], uint i [[thread_position_in_grid]])
{ intersector<triangle_data> s; s.set_geometry_cull_mode(geometry_cull_mode::bounding_box); out[i] = (uint)s.intersect(mk(rays, i), as).type; }
kernel void isect_bbox_default(primitive_acceleration_structure as [[buffer(0)]], device const R *rays [[buffer(1)]], device uint2 *out [[buffer(2)]], uint i [[thread_position_in_grid]])
{ intersector<> s; auto r = s.intersect(mk(rays, i), as); out[i] = uint2((uint)r.type, as_type<uint>(r.distance)); }
// ---- the query API (while (q.next()) with candidates)
kernel void query_committed(primitive_acceleration_structure as [[buffer(0)]], device const R *rays [[buffer(1)]], device uint4 *out [[buffer(2)]], uint i [[thread_position_in_grid]])
{
    intersection_query<triangle_data> q;
    q.reset(mk(rays, i), as);
    while (q.next()) {}
    out[i] = uint4((uint)q.get_committed_intersection_type(), as_type<uint>(q.get_committed_distance()), q.get_committed_primitive_id(), q.is_committed_triangle_front_facing() ? 1u : 0u);
}
kernel void query_candidate(primitive_acceleration_structure as [[buffer(0)]], device const R *rays [[buffer(1)]], device uint4 *out [[buffer(2)]], uint i [[thread_position_in_grid]])
{
    intersection_query<triangle_data> q;
    q.reset(mk(rays, i), as);
    uint n = 0, tri = 0, box = 0;
    while (q.next()) {
        n++;
        if (q.get_candidate_intersection_type() == intersection_type::triangle) { tri++; q.commit_triangle_intersection(); }
        else { box++; q.commit_bounding_box_intersection(q.get_candidate_distance() + 0.5f); }
        if (n > 8) q.abort();
    }
    out[i] = uint4(n, tri, box, 0);
}
kernel void query_flags(primitive_acceleration_structure as [[buffer(0)]], device const R *rays [[buffer(1)]], device uint *out [[buffer(2)]], uint i [[thread_position_in_grid]])
{
    intersection_query<triangle_data> q;
    q.reset(mk(rays, i), as, intersection_params().accept_any_intersection(true).set_triangle_cull_mode(triangle_cull_mode::back));
    while (q.next()) {}
    out[i] = (uint)q.get_committed_intersection_type();
}
kernel void query_instancing(instance_acceleration_structure as [[buffer(0)]], device const R *rays [[buffer(1)]], device uint4 *out [[buffer(2)]], uint i [[thread_position_in_grid]])
{
    intersection_query<triangle_data, instancing> q;
    q.reset(mk(rays, i), as, i & 0xffu);
    while (q.next()) {}
    out[i] = uint4(q.get_committed_instance_id(), q.get_committed_user_instance_id(), q.get_committed_geometry_id(), q.get_committed_primitive_id());
}
