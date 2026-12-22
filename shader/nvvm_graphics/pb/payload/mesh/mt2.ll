; pb31: a hand-written Metal mesh function (AIR as metal 32023 writes mesh.metal's meshTriangle) where each thread does its own
; part, so the translated thread ids, the per-thread writes and Metal's any-thread primitive count are what draws:
;   threads 0..2 (thread_index_in_threadgroup) each write their own vertex: g.mesh's fullscreen triangle (-1,-1) (3,-1) (-1,3)
;   thread 1 writes the three indices (Metal's flat index 0..2 = NVIDIA's 4 + i)
;   thread 2 sets the primitive count, threadgroup_position_in_grid.x + 1 (1 for a 1x1x1 draw): not thread 0, which is
;   the one thread NVIDIA's SetMeshOutputsEXT writes from
; source of the same shape:
;   [[mesh]] void meshThreads(mesh<MV, void, 3, 1, topology::triangle> m, uint tid [[thread_index_in_threadgroup]],
;                             uint3 tg [[threadgroup_position_in_grid]])
target datalayout = "e-p:64:64:64-i1:8:8-i8:8:8-i16:16:16-i32:32:32-i64:64:64-f32:32:32-f64:64:64-v16:16:16-v24:32:32-v32:32:32-v48:64:64-v64:64:64-v96:128:128-v128:128:128-v192:256:256-v256:256:256-v512:512:512-v1024:1024:1024-n8:16:32"
target triple = "air64_v28-apple-macosx26.0.0"

%struct._mesh_t = type opaque

define void @meshThreads(%struct._mesh_t addrspace(7)* %m, i32 %tid, <3 x i32> %tg) {
  %isv = icmp ult i32 %tid, 3
  br i1 %isv, label %vtx, label %idx
vtx:
  %one = icmp eq i32 %tid, 1
  %two = icmp eq i32 %tid, 2
  %x = select i1 %one, float 3.0, float -1.0
  %y = select i1 %two, float 3.0, float -1.0
  %p0 = insertelement <4 x float> <float undef, float undef, float 0.0, float 1.0>, float %x, i32 0
  %p = insertelement <4 x float> %p0, float %y, i32 1
  tail call void @air.set_position_mesh(%struct._mesh_t addrspace(7)* %m, i32 %tid, <4 x float> %p)
  %tf = uitofp i32 %tid to float
  %c = insertelement <4 x float> <float undef, float 1.0, float 0.0, float 1.0>, float %tf, i32 0
  tail call void @air.set_vertex_data_mesh.v4f32(%struct._mesh_t addrspace(7)* %m, i32 0, i32 %tid, <4 x float> %c)
  br label %idx
idx:
  %t1 = icmp eq i32 %tid, 1
  br i1 %t1, label %wi, label %cnt
wi:
  tail call void @air.set_index_mesh(%struct._mesh_t addrspace(7)* %m, i32 0, i8 0)
  tail call void @air.set_index_mesh(%struct._mesh_t addrspace(7)* %m, i32 1, i8 1)
  tail call void @air.set_index_mesh(%struct._mesh_t addrspace(7)* %m, i32 2, i8 2)
  br label %cnt
cnt:
  %t2 = icmp eq i32 %tid, 2
  br i1 %t2, label %wc, label %done
wc:
  %gx = extractelement <3 x i32> %tg, i32 0
  %n = add i32 %gx, 1
  tail call void @air.set_primitive_count_mesh(%struct._mesh_t addrspace(7)* %m, i32 %n)
  br label %done
done:
  ret void
}

declare void @air.set_position_mesh(%struct._mesh_t addrspace(7)* nocapture, i32, <4 x float>)
declare void @air.set_vertex_data_mesh.v4f32(%struct._mesh_t addrspace(7)* nocapture, i32, i32, <4 x float>)
declare void @air.set_index_mesh(%struct._mesh_t addrspace(7)* nocapture, i32, i8)
declare void @air.set_primitive_count_mesh(%struct._mesh_t addrspace(7)* nocapture, i32)

!air.mesh = !{!0}
!air.version = !{!9}
!0 = !{void (%struct._mesh_t addrspace(7)*, i32, <3 x i32>)* @meshThreads, !1, !2}
!1 = !{}
!2 = !{!3, !7, !8}
!3 = !{i32 0, !"air.mesh", !4, !"air.arg_type_name", !"mesh<MV, void, 3, 1, triangle>", !"air.arg_name", !"m"}
!4 = !{!"air.mesh_type_info", !5, !1, i32 3, i32 1, !"air.triangle"}
!5 = !{!6, !10}
!6 = !{!"air.position", !"air.arg_type_name", !"float4", !"air.arg_name", !"position"}
!10 = !{!"air.mesh_vertex_data", i32 0, !"generated(5colorDv4_f)", !"air.arg_type_name", !"float4", !"air.arg_name", !"color"}
!7 = !{i32 1, !"air.thread_index_in_threadgroup", !"air.arg_type_name", !"uint", !"air.arg_name", !"tid"}
!8 = !{i32 2, !"air.threadgroup_position_in_grid", !"air.arg_type_name", !"uint3", !"air.arg_name", !"tg"}
!9 = !{i32 2, i32 8, i32 0}
