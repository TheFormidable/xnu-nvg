; ModuleID = 'src/metaltest/mesh.metal'
source_filename = "src/metaltest/mesh.metal"
target datalayout = "e-p:64:64:64-i1:8:8-i8:8:8-i16:16:16-i32:32:32-i64:64:64-f32:32:32-f64:64:64-v16:16:16-v24:32:32-v32:32:32-v48:64:64-v64:64:64-v96:128:128-v128:128:128-v192:256:256-v256:256:256-v512:512:512-v1024:1024:1024-n8:16:32"
target triple = "air64_v28-apple-macosx26.0.0"

%struct._mesh_t = type opaque

; Function Attrs: mustprogress nounwind willreturn
define void @meshTriangle(%struct._mesh_t addrspace(7)* %0, i32 noundef %1) local_unnamed_addr #0 {
  %3 = icmp eq i32 %1, 0
  br i1 %3, label %4, label %5

4:                                                ; preds = %2
  tail call void @air.set_position_mesh(%struct._mesh_t addrspace(7)* nocapture %0, i32 0, <4 x float> <float -1.000000e+00, float -1.000000e+00, float 0.000000e+00, float 1.000000e+00>) #3
  tail call void @air.set_vertex_data_mesh.v4f32(%struct._mesh_t addrspace(7)* nocapture %0, i32 0, i32 0, <4 x float> <float 0.000000e+00, float 1.000000e+00, float 0.000000e+00, float 1.000000e+00>) #3
  tail call void @air.set_position_mesh(%struct._mesh_t addrspace(7)* nocapture %0, i32 1, <4 x float> <float 3.000000e+00, float -1.000000e+00, float 0.000000e+00, float 1.000000e+00>) #3
  tail call void @air.set_vertex_data_mesh.v4f32(%struct._mesh_t addrspace(7)* nocapture %0, i32 0, i32 1, <4 x float> <float 0.000000e+00, float 1.000000e+00, float 0.000000e+00, float 1.000000e+00>) #3
  tail call void @air.set_position_mesh(%struct._mesh_t addrspace(7)* nocapture %0, i32 2, <4 x float> <float -1.000000e+00, float 3.000000e+00, float 0.000000e+00, float 1.000000e+00>) #3
  tail call void @air.set_vertex_data_mesh.v4f32(%struct._mesh_t addrspace(7)* nocapture %0, i32 0, i32 2, <4 x float> <float 0.000000e+00, float 1.000000e+00, float 0.000000e+00, float 1.000000e+00>) #3
  tail call void @air.set_index_mesh(%struct._mesh_t addrspace(7)* nocapture %0, i32 0, i8 0) #3
  tail call void @air.set_index_mesh(%struct._mesh_t addrspace(7)* nocapture %0, i32 1, i8 1) #3
  tail call void @air.set_index_mesh(%struct._mesh_t addrspace(7)* nocapture %0, i32 2, i8 2) #3
  tail call void @air.set_primitive_count_mesh(%struct._mesh_t addrspace(7)* nocapture %0, i32 1) #3
  br label %5

5:                                                ; preds = %4, %2
  ret void
}

; Function Attrs: mustprogress nofree norecurse nosync nounwind readnone willreturn
define <4 x float> @meshFrag(<4 x float> %0, <4 x float> returned %1) local_unnamed_addr #1 {
  ret <4 x float> %1
}

; Function Attrs: argmemonly mustprogress nounwind willreturn
declare void @air.set_position_mesh(%struct._mesh_t addrspace(7)* nocapture, i32, <4 x float>) local_unnamed_addr #2

; Function Attrs: argmemonly mustprogress nounwind willreturn
declare void @air.set_vertex_data_mesh.v4f32(%struct._mesh_t addrspace(7)* nocapture, i32, i32, <4 x float>) local_unnamed_addr #2

; Function Attrs: argmemonly mustprogress nounwind willreturn
declare void @air.set_index_mesh(%struct._mesh_t addrspace(7)* nocapture, i32, i8) local_unnamed_addr #2

; Function Attrs: argmemonly mustprogress nounwind willreturn
declare void @air.set_primitive_count_mesh(%struct._mesh_t addrspace(7)* nocapture, i32) local_unnamed_addr #2

attributes #0 = { mustprogress nounwind willreturn "frame-pointer"="all" "min-legal-vector-width"="128" "no-builtins" "no-trapping-math"="true" "stack-protector-buffer-size"="8" }
attributes #1 = { mustprogress nofree norecurse nosync nounwind readnone willreturn "frame-pointer"="all" "min-legal-vector-width"="128" "no-builtins" "no-trapping-math"="true" "stack-protector-buffer-size"="8" }
attributes #2 = { argmemonly mustprogress nounwind willreturn }
attributes #3 = { argmemonly nounwind willreturn }

!llvm.module.flags = !{!0, !1, !2, !3, !4, !5, !6, !7, !8}
!air.mesh = !{!9}
!air.fragment = !{!18}
!air.compile_options = !{!24, !25, !26}
!llvm.ident = !{!27}
!air.version = !{!28}
!air.language_version = !{!29}
!air.source_file_name = !{!30}

!0 = !{i32 2, !"SDK Version", [2 x i32] [i32 26, i32 5]}
!1 = !{i32 1, !"wchar_size", i32 4}
!2 = !{i32 7, !"frame-pointer", i32 2}
!3 = !{i32 7, !"air.max_device_buffers", i32 31}
!4 = !{i32 7, !"air.max_constant_buffers", i32 31}
!5 = !{i32 7, !"air.max_threadgroup_buffers", i32 31}
!6 = !{i32 7, !"air.max_textures", i32 128}
!7 = !{i32 7, !"air.max_read_write_textures", i32 8}
!8 = !{i32 7, !"air.max_samplers", i32 16}
!9 = !{void (%struct._mesh_t addrspace(7)*, i32)* @meshTriangle, !10, !11}
!10 = !{}
!11 = !{!12, !17}
!12 = !{i32 0, !"air.mesh", !13, !"air.arg_type_name", !"mesh<MV, void, 3, 1, triangle>", !"air.arg_name", !"m"}
!13 = !{!"air.mesh_type_info", !14, !10, i32 3, i32 1, !"air.triangle"}
!14 = !{!15, !16}
!15 = !{!"air.position", !"air.arg_type_name", !"float4", !"air.arg_name", !"position"}
!16 = !{!"air.mesh_vertex_data", i32 0, !"generated(5colorDv4_f)", !"air.arg_type_name", !"float4", !"air.arg_name", !"color"}
!17 = !{i32 1, !"air.thread_index_in_threadgroup", !"air.arg_type_name", !"uint", !"air.arg_name", !"tid"}
!18 = !{<4 x float> (<4 x float>, <4 x float>)* @meshFrag, !19, !21}
!19 = !{!20}
!20 = !{!"air.render_target", i32 0, i32 0, !"air.arg_type_name", !"float4"}
!21 = !{!22, !23}
!22 = !{i32 0, !"air.position", !"air.center", !"air.no_perspective", !"air.arg_type_name", !"float4", !"air.arg_name", !"position", !"air.arg_unused"}
!23 = !{i32 1, !"air.fragment_input", !"generated(5colorDv4_f)", !"air.center", !"air.perspective", !"air.arg_type_name", !"float4", !"air.arg_name", !"color"}
!24 = !{!"air.compile.denorms_disable"}
!25 = !{!"air.compile.fast_math_disable"}
!26 = !{!"air.compile.framebuffer_fetch_enable"}
!27 = !{!"Apple metal version 32023.883 (metalfe-32023.883)"}
!28 = !{i32 2, i32 8, i32 0}
!29 = !{!"Metal", i32 3, i32 2, i32 0}
!30 = !{!"/Users/ike/Downloads/air-corpus-r3/src/metaltest/mesh.metal"}
