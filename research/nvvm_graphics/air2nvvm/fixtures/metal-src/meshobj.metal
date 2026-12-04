// pb35's Metal twin: what air2nvvm still lacks for mesh pipelines, as Apple's compiler writes it in AIR.
//   objectMain   an object function writing a payload and the mesh grid (object_data, mesh_grid_properties)
//   meshPayload  a mesh function reading that payload (g.task + gmt.mesh in pb35)
//   meshClip     clip distances in the mesh's vertex data (gmc.mesh)
//   meshPrim     primitive_id and a per-primitive word read by fragPrim (gmp.mesh + gp.frag)
// All draw pb30's fullscreen triangle; fragPrim writes (x + 64*y)*3 + 1 plus the two zero words.
// Build (on the Mac, Xcode's toolchain): xcrun -sdk macosx metal -std=metal3.1 -c meshobj.metal -o meshobj.air
//   then xcrun -sdk macosx metal-objdump --disassemble meshobj.air > meshobj.dis (built 2026-12-04, metal 32023.883;
//   air2nvvm reads meshobj.air)
#include <metal_stdlib>
using namespace metal;

struct Payload { uint base; uint other; };

[[object]] void objectMain(object_data Payload &pl [[payload]],
                           mesh_grid_properties mgp,
                           uint3 tg [[threadgroup_position_in_grid]],
                           uint ti [[thread_index_in_threadgroup]]) {
    if (ti == 0) { pl.base = tg.x; pl.other = 7; mgp.set_threadgroups_per_grid(uint3(1, 1, 1)); }
}

struct V { float4 pos [[position]]; };
struct VC { float4 pos [[position]]; float clip [[clip_distance]] [2]; };
struct P { uint pk [[user(pk)]]; uint pid [[primitive_id]]; };

using MeshT = metal::mesh<V, void, 3, 1, topology::triangle>;
using MeshC = metal::mesh<VC, void, 3, 1, topology::triangle>;
using MeshP = metal::mesh<V, P, 3, 1, topology::triangle>;

static float4 corner(uint t, float d) { return float4((t == 1 ? 3.0 : -1.0) + d, t == 2 ? 3.0 : -1.0, 0.0, 1.0); }

[[mesh]] void meshPayload(MeshT m, const object_data Payload &pl [[payload]], uint t [[thread_index_in_threadgroup]]) {
    if (t == 0) m.set_primitive_count(1);
    if (t < 3) { V v; v.pos = corner(t, float(pl.base)); m.set_vertex(t, v); m.set_index(t, t); }
}

[[mesh]] void meshClip(MeshC m, uint t [[thread_index_in_threadgroup]]) {
    if (t == 0) m.set_primitive_count(1);
    if (t < 3) { VC v; v.pos = corner(t, 0.0); v.clip[0] = 1.0; v.clip[1] = 2.0 + float(t); m.set_vertex(t, v); m.set_index(t, t); }
}

[[mesh]] void meshPrim(MeshP m, uint t [[thread_index_in_threadgroup]]) {
    if (t == 0) { m.set_primitive_count(1); P p; p.pk = 0; p.pid = 0; m.set_primitive(0, p); }
    if (t < 3) { V v; v.pos = corner(t, 0.0); m.set_vertex(t, v); m.set_index(t, t); }
}

struct FIn { float4 pos [[position]]; uint pk [[user(pk)]]; uint pid [[primitive_id]]; };
fragment uint fragPrim(FIn in [[stage_in]]) {
    uint2 p = uint2(in.pos.xy);
    return (p.x + 64 * p.y) * 3 + 1 + in.pid + in.pk;
}
