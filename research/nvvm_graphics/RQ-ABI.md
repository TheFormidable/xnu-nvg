# nv_rq_*: NVIDIA's NVVM ABI for ray queries (620.70.06, sm_120)

Measured on Linux x86-64 with the unmodified glvkspirv/gpucomp of NVIDIA-Linux-x86_64-620.70.06.run (SHA-256 as in
README.md), CPU only: `shaders/rq_*.comp` through `harness/run_corpus.py`; NVVM in `results/620.70.06-sm120/ir/rq_*.comp.ll`.
Every call takes `ptr q` (the `%struct.RTCRayQuery` global/alloca in addrspace 5) and `i16 0` (the query's slot; 0 for the
first query of the function). The only other i16 constant seen is the `2` of trace/proceed.

| GLSL / SPIR-V | NVVM |
|---|---|
| rayQueryInitializeEXT(q, as, flags, mask, org, tmin, dir, tmax) | `void nv_rq_trace(ptr q, i16 0, i16 2, i64 as, i16 flags, i8 mask, f org.x, org.y, org.z, tmin, dir.x, dir.y, dir.z, tmax)`; flags = trunc of the SPIR-V flags (same bits), mask = trunc to i8; `as` = `nv.glv.load_i64_p4_i` of the AS handle (its GPU address) |
| rayQueryProceedEXT | `i1 nv_rq_proceed(ptr q, i16 0, i16 2)` |
| rayQueryTerminateEXT | `void nv_rq_abort(ptr q, i16 0)` |
| rayQueryGetIntersectionTypeEXT(q, true) | `i8 nv_rq_read_committed_status` (0 none, 1 triangle, 2 AABB: used as is) |
| rayQueryGetIntersectionTypeEXT(q, false) | `i8 nv_rq_read_candidate_type` (0 = triangle, else AABB; compared with 0) |
| rayQueryGetIntersectionTEXT(q, true) | `float nv_rq_read_committed_ray_tmax` |
| rayQueryGetIntersectionTEXT(q, false) | `float nv_rq_read_candidate_ray_tmax` |
| ...InstanceIdEXT (the instance's index) | `i32 nv_rq_read_committed_instance_idx` |
| ...InstanceCustomIndexEXT (user id) | `i32 nv_rq_read_committed_instance_id` |
| ...GeometryIndexEXT / PrimitiveIndexEXT | `nv_rq_read_committed_geometry_idx` / `nv_rq_read_committed_primitive_idx` |
| ...BarycentricsEXT (committed) | `float nv_rq_read_committed_triangle_u` and `_v` |
| ...FrontFaceEXT (committed) | `i1 nv_rq_read_committed_triangle_face` |
| ...ObjectRayOriginEXT / DirectionEXT | `float nv_rq_read_committed_object_ray_origin_{x,y,z}` / `object_ray_direction_{x,y,z}` |
| ...ObjectToWorldEXT / WorldToObjectEXT | `<4 x float> nv_rq_load_committed_{object_to_world,world_to_object}_row_{0,1,2}` (one row each, 3 rows: the 4x3 matrix transposed) |
| rayQueryConfirmIntersectionEXT | `void nv_rq_commit_nonopaque_triangle_hit(ptr q, i16 0)` |
| rayQueryGenerateIntersectionEXT(q, t) | `void nv_rq_commit_procedural_primitive_hit(ptr q, i16 0, float t)` |
| rayQueryGetIntersectionCandidateAABBOpaqueEXT | `i1 nv_rq_read_candidate_nonopaque` (the SPIR-V result is its negation; confirm in rq_candidate.comp.ll) |

The shaders read only committed values except where noted; candidate reads of ids/barycentrics/object ray are not in the
corpus yet (add `rq_candidate_ids.comp` when the lowering needs them). Rules: no GPU, no SPIR-V in production; this is the
oracle for the `air.intersect.*` lowering in air2nvvm.
