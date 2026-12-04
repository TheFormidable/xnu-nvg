; ModuleID = 'meshobj.air'
source_filename = "meshobj.metal"
target datalayout = "e-p:64:64:64-i1:8:8-i8:8:8-i16:16:16-i32:32:32-i64:64:64-f32:32:32-f64:64:64-v16:16:16-v24:32:32-v32:32:32-v48:64:64-v64:64:64-v96:128:128-v128:128:128-v192:256:256-v256:256:256-v512:512:512-v1024:1024:1024-n8:16:32"
target triple = "air64_v28-apple-macosx26.0.0"

%struct.Payload = type { i32, i32 }

; Function Attrs: mustprogress nounwind willreturn
define void @objectChk(ptr addrspace(6) nocapture noundef writeonly align 4 dereferenceable(8) %0, ptr addrspace(3) %1, <3 x i32> noundef %2, i32 noundef %3) local_unnamed_addr #0 {
  %5 = icmp eq i32 %3, 1
  br i1 %5, label %6, label %10

6:                                                ; preds = %4
  %7 = getelementptr inbounds %struct.Payload, ptr addrspace(6) %0, i64 0, i32 1
  %8 = getelementptr inbounds %struct.Payload, ptr addrspace(6) %0, i64 0, i32 0
  %9 = extractelement <3 x i32> %2, i64 0
  store i32 %9, ptr addrspace(6) %8, align 4, !tbaa !53
  store i32 7, ptr addrspace(6) %7, align 4, !tbaa !58
  tail call void @air.set_threadgroups_per_grid_mesh_properties(ptr addrspace(3) nocapture %1, <3 x i32> splat (i32 1)) #5
  br label %10

10:                                               ; preds = %6, %4
  ret void
}

; Function Attrs: mustprogress nounwind willreturn
define void @meshPayloadChk(ptr addrspace(7) %0, ptr addrspace(6) nocapture noundef readonly align 4 dereferenceable(8) %1, i32 noundef %2) local_unnamed_addr #1 {
  %4 = icmp eq i32 %2, 0
  br i1 %4, label %5, label %6

5:                                                ; preds = %3
  tail call void @air.set_primitive_count_mesh(ptr addrspace(7) nocapture %0, i32 1) #5
  br label %6

6:                                                ; preds = %5, %3
  %7 = icmp ult i32 %2, 3
  br i1 %7, label %8, label %20

8:                                                ; preds = %6
  %9 = getelementptr inbounds %struct.Payload, ptr addrspace(6) %1, i64 0, i32 0
  %base = load i32, ptr addrspace(6) %9, align 4, !tbaa !53
  %po = getelementptr inbounds %struct.Payload, ptr addrspace(6) %1, i64 0, i32 1
  %other = load i32, ptr addrspace(6) %po, align 4, !tbaa !58
  %sum = add i32 %base, %other
  %10 = sub i32 %sum, 7
  %11 = tail call fast float @air.convert.f.f32.u.i32(i32 %10) #6
  %12 = icmp eq i32 %2, 1
  %13 = select fast i1 %12, float 3.000000e+00, float -1.000000e+00
  %14 = fadd fast float %11, %13
  %15 = icmp eq i32 %2, 2
  %16 = select fast i1 %15, float 3.000000e+00, float -1.000000e+00
  %17 = insertelement <4 x float> <float poison, float poison, float 0.000000e+00, float 1.000000e+00>, float %14, i64 0
  %18 = insertelement <4 x float> %17, float %16, i64 1
  tail call void @air.set_position_mesh(ptr addrspace(7) nocapture %0, i32 %2, <4 x float> %18) #5
  %19 = trunc i32 %2 to i8
  tail call void @air.set_index_mesh(ptr addrspace(7) nocapture %0, i32 %2, i8 %19) #5
  br label %20

20:                                               ; preds = %8, %6
  ret void
}

; Function Attrs: mustprogress nofree nosync nounwind willreturn memory(none)
declare float @air.convert.f.f32.u.i32(i32) local_unnamed_addr #2

; Function Attrs: mustprogress nounwind willreturn
define void @meshClip(ptr addrspace(7) %0, i32 noundef %1) local_unnamed_addr #1 {
  %3 = icmp eq i32 %1, 0
  br i1 %3, label %4, label %5

4:                                                ; preds = %2
  tail call void @air.set_primitive_count_mesh(ptr addrspace(7) nocapture %0, i32 1) #5
  br label %5

5:                                                ; preds = %4, %2
  %6 = icmp ult i32 %1, 3
  br i1 %6, label %7, label %17

7:                                                ; preds = %5
  %8 = icmp eq i32 %1, 1
  %9 = select fast i1 %8, float 3.000000e+00, float -1.000000e+00
  %10 = icmp eq i32 %1, 2
  %11 = select fast i1 %10, float 3.000000e+00, float -1.000000e+00
  %12 = insertelement <4 x float> <float poison, float poison, float 0.000000e+00, float 1.000000e+00>, float %9, i64 0
  %13 = insertelement <4 x float> %12, float %11, i64 1
  %14 = tail call fast float @air.convert.f.f32.u.i32(i32 %1) #6
  %15 = fadd fast float %14, 2.000000e+00
  tail call void @air.set_position_mesh(ptr addrspace(7) nocapture %0, i32 %1, <4 x float> %13) #5
  tail call void @air.set_clip_distance_mesh(ptr addrspace(7) nocapture %0, i32 0, i32 %1, float 1.000000e+00) #5
  tail call void @air.set_clip_distance_mesh(ptr addrspace(7) nocapture %0, i32 1, i32 %1, float %15) #5
  %16 = trunc i32 %1 to i8
  tail call void @air.set_index_mesh(ptr addrspace(7) nocapture %0, i32 %1, i8 %16) #5
  br label %17

17:                                               ; preds = %7, %5
  ret void
}

; Function Attrs: mustprogress nounwind willreturn
define void @meshPrim(ptr addrspace(7) %0, i32 noundef %1) local_unnamed_addr #1 {
  %3 = icmp eq i32 %1, 0
  br i1 %3, label %4, label %5

4:                                                ; preds = %2
  tail call void @air.set_primitive_count_mesh(ptr addrspace(7) nocapture %0, i32 1) #5
  tail call void @air.set_primitive_data_mesh.i32(ptr addrspace(7) nocapture %0, i32 0, i32 0, i32 0) #5
  tail call void @air.set_primitive_id_mesh(ptr addrspace(7) nocapture %0, i32 0, i32 0) #5
  br label %5

5:                                                ; preds = %4, %2
  %6 = icmp ult i32 %1, 3
  br i1 %6, label %7, label %15

7:                                                ; preds = %5
  %8 = trunc i32 %1 to i8
  %9 = icmp eq i32 %1, 1
  %10 = select fast i1 %9, float 3.000000e+00, float -1.000000e+00
  %11 = insertelement <4 x float> <float poison, float poison, float 0.000000e+00, float 1.000000e+00>, float %10, i64 0
  %12 = icmp eq i32 %1, 2
  %13 = select fast i1 %12, float 3.000000e+00, float -1.000000e+00
  %14 = insertelement <4 x float> %11, float %13, i64 1
  tail call void @air.set_position_mesh(ptr addrspace(7) nocapture %0, i32 %1, <4 x float> %14) #5
  tail call void @air.set_index_mesh(ptr addrspace(7) nocapture %0, i32 %1, i8 %8) #5
  br label %15

15:                                               ; preds = %7, %5
  ret void
}

; Function Attrs: mustprogress nofree nosync nounwind willreturn memory(none)
define i32 @fragPrim(<4 x float> %0, i32 %1, i32 %2) local_unnamed_addr #3 {
  %4 = shufflevector <4 x float> %0, <4 x float> poison, <2 x i32> <i32 0, i32 1>
  %5 = tail call <2 x i32> @air.convert.u.v2i32.f.v2f32(<2 x float> %4) #6
  %6 = extractelement <2 x i32> %5, i64 0
  %7 = extractelement <2 x i32> %5, i64 1
  %8 = shl i32 %7, 6
  %9 = add i32 %8, %6
  %10 = mul i32 %9, 3
  %11 = add i32 %1, 1
  %12 = add i32 %11, %2
  %13 = add i32 %12, %10
  ret i32 %13
}

; Function Attrs: mustprogress nofree nosync nounwind willreturn memory(none)
declare <2 x i32> @air.convert.u.v2i32.f.v2f32(<2 x float>) local_unnamed_addr #2

; Function Attrs: mustprogress nounwind willreturn memory(argmem: readwrite)
declare void @air.set_threadgroups_per_grid_mesh_properties(ptr addrspace(3) nocapture, <3 x i32>) local_unnamed_addr #4

; Function Attrs: mustprogress nounwind willreturn memory(argmem: readwrite)
declare void @air.set_primitive_count_mesh(ptr addrspace(7) nocapture, i32) local_unnamed_addr #4

; Function Attrs: mustprogress nounwind willreturn memory(argmem: readwrite)
declare void @air.set_position_mesh(ptr addrspace(7) nocapture, i32, <4 x float>) local_unnamed_addr #4

; Function Attrs: mustprogress nounwind willreturn memory(argmem: readwrite)
declare void @air.set_index_mesh(ptr addrspace(7) nocapture, i32, i8) local_unnamed_addr #4

; Function Attrs: mustprogress nounwind willreturn memory(argmem: readwrite)
declare void @air.set_clip_distance_mesh(ptr addrspace(7) nocapture, i32, i32, float) local_unnamed_addr #4

; Function Attrs: mustprogress nounwind willreturn memory(argmem: readwrite)
declare void @air.set_primitive_data_mesh.i32(ptr addrspace(7) nocapture, i32, i32, i32) local_unnamed_addr #4

; Function Attrs: mustprogress nounwind willreturn memory(argmem: readwrite)
declare void @air.set_primitive_id_mesh(ptr addrspace(7) nocapture, i32, i32) local_unnamed_addr #4

attributes #0 = { mustprogress nounwind willreturn "approx-func-fp-math"="true" "frame-pointer"="all" "min-legal-vector-width"="96" "no-builtins" "no-infs-fp-math"="true" "no-nans-fp-math"="true" "no-signed-zeros-fp-math"="true" "no-trapping-math"="true" "stack-protector-buffer-size"="8" "unsafe-fp-math"="true" }
attributes #1 = { mustprogress nounwind willreturn "approx-func-fp-math"="true" "frame-pointer"="all" "min-legal-vector-width"="128" "no-builtins" "no-infs-fp-math"="true" "no-nans-fp-math"="true" "no-signed-zeros-fp-math"="true" "no-trapping-math"="true" "stack-protector-buffer-size"="8" "unsafe-fp-math"="true" }
attributes #2 = { mustprogress nofree nosync nounwind willreturn memory(none) }
attributes #3 = { mustprogress nofree nosync nounwind willreturn memory(none) "approx-func-fp-math"="true" "frame-pointer"="all" "min-legal-vector-width"="128" "no-builtins" "no-infs-fp-math"="true" "no-nans-fp-math"="true" "no-signed-zeros-fp-math"="true" "no-trapping-math"="true" "stack-protector-buffer-size"="8" "unsafe-fp-math"="true" }
attributes #4 = { mustprogress nounwind willreturn memory(argmem: readwrite) }
attributes #5 = { nounwind willreturn memory(argmem: readwrite) }
attributes #6 = { nounwind willreturn memory(none) }

!llvm.module.flags = !{!0, !1, !2, !3, !4, !5, !6, !7, !8}
!air.object = !{!9}
!air.mesh = !{!17, !25, !32}
!air.fragment = !{!39, !900}
!air.compile_options = !{!46, !47, !48}
!llvm.ident = !{!49}
!air.version = !{!50}
!air.language_version = !{!51}
!air.source_file_name = !{!52}

!0 = !{i32 2, !"SDK Version", [2 x i32] [i32 26, i32 5]}
!1 = !{i32 1, !"wchar_size", i32 4}
!2 = !{i32 7, !"frame-pointer", i32 2}
!3 = !{i32 7, !"air.max_device_buffers", i32 31}
!4 = !{i32 7, !"air.max_constant_buffers", i32 31}
!5 = !{i32 7, !"air.max_threadgroup_buffers", i32 31}
!6 = !{i32 7, !"air.max_textures", i32 128}
!7 = !{i32 7, !"air.max_read_write_textures", i32 8}
!8 = !{i32 7, !"air.max_samplers", i32 16}
!9 = !{ptr @objectChk, !10, !11}
!10 = !{}
!11 = !{!12, !14, !15, !16}
!12 = !{i32 0, !"air.payload", !"air.struct_type_info", !13, !"air.arg_type_size", i32 8, !"air.arg_type_align_size", i32 4, !"air.arg_type_name", !"Payload", !"air.arg_name", !"pl"}
!13 = !{i32 0, i32 4, i32 0, !"uint", !"base", i32 4, i32 4, i32 0, !"uint", !"other"}
!14 = !{i32 1, !"air.mesh_grid_properties", !"air.arg_type_name", !"mesh_grid_properties", !"air.arg_name", !"mgp"}
!15 = !{i32 2, !"air.threadgroup_position_in_grid", !"air.arg_type_name", !"uint3", !"air.arg_name", !"tg"}
!16 = !{i32 3, !"air.thread_index_in_threadgroup", !"air.arg_type_name", !"uint", !"air.arg_name", !"ti"}
!17 = !{ptr @meshPayloadChk, !10, !18}
!18 = !{!19, !23, !24}
!19 = !{i32 0, !"air.mesh", !20, !"air.arg_type_name", !"mesh<V, void, 3, 1, triangle>", !"air.arg_name", !"m"}
!20 = !{!"air.mesh_type_info", !21, !10, i32 3, i32 1, !"air.triangle"}
!21 = !{!22}
!22 = !{!"air.position", !"air.arg_type_name", !"float4", !"air.arg_name", !"pos"}
!23 = !{i32 1, !"air.payload", !"air.struct_type_info", !13, !"air.arg_type_size", i32 8, !"air.arg_type_align_size", i32 4, !"air.arg_type_name", !"Payload", !"air.arg_name", !"pl"}
!24 = !{i32 2, !"air.thread_index_in_threadgroup", !"air.arg_type_name", !"uint", !"air.arg_name", !"t"}
!25 = !{ptr @meshClip, !10, !26}
!26 = !{!27, !31}
!27 = !{i32 0, !"air.mesh", !28, !"air.arg_type_name", !"mesh<VC, void, 3, 1, triangle>", !"air.arg_name", !"m"}
!28 = !{!"air.mesh_type_info", !29, !10, i32 3, i32 1, !"air.triangle"}
!29 = !{!22, !30}
!30 = !{!"air.clip_distance", !"air.clip_distance_array_size", i32 2, !"air.arg_type_name", !"float", !"air.arg_name", !"clip"}
!31 = !{i32 1, !"air.thread_index_in_threadgroup", !"air.arg_type_name", !"uint", !"air.arg_name", !"t"}
!32 = !{ptr @meshPrim, !10, !33}
!33 = !{!34, !31}
!34 = !{i32 0, !"air.mesh", !35, !"air.arg_type_name", !"mesh<V, P, 3, 1, triangle>", !"air.arg_name", !"m"}
!35 = !{!"air.mesh_type_info", !21, !36, i32 3, i32 1, !"air.triangle"}
!36 = !{!37, !38}
!37 = !{!"air.mesh_primitive_data", i32 0, !"user(pk)", !"air.arg_type_name", !"uint", !"air.arg_name", !"pk"}
!38 = !{!"air.primitive_id", !"air.arg_type_name", !"uint", !"air.arg_name", !"pid"}
!39 = !{ptr @fragPrim, !40, !42}
!40 = !{!41}
!41 = !{!"air.render_target", i32 0, i32 0, !"air.arg_type_name", !"uint"}
!42 = !{!43, !44, !45}
!43 = !{i32 0, !"air.position", !"air.center", !"air.no_perspective", !"air.arg_type_name", !"float4", !"air.arg_name", !"pos"}
!44 = !{i32 1, !"air.fragment_input", !"user(pk)", !"air.flat", !"air.arg_type_name", !"uint", !"air.arg_name", !"pk"}
!45 = !{i32 2, !"air.primitive_id", !"air.arg_type_name", !"uint", !"air.arg_name", !"pid"}
!46 = !{!"air.compile.denorms_disable"}
!47 = !{!"air.compile.fast_math_enable"}
!48 = !{!"air.compile.framebuffer_fetch_enable"}
!49 = !{!"Apple metal version 32023.883 (metalfe-32023.883)"}
!50 = !{i32 2, i32 8, i32 0}
!51 = !{!"Metal", i32 3, i32 1, i32 0}
!52 = !{!"/Users/ike/nvg-metal/xnu-nvg-air2nvvm/research/nvvm_graphics/air2nvvm/fixtures/metal-src/meshobj.metal"}
!53 = !{!54, !55, i64 0}
!54 = !{!"_ZTS7Payload", !55, i64 0, !55, i64 4}
!55 = !{!"int", !56, i64 0}
!56 = !{!"omnipotent char", !57, i64 0}
!57 = !{!"Simple C++ TBAA"}
!58 = !{!54, !55, i64 4}
!900 = !{ptr @fragPos, !40, !901}
!901 = !{!43}

define i32 @fragPos(<4 x float> %0) local_unnamed_addr #3 {
  %2 = shufflevector <4 x float> %0, <4 x float> poison, <2 x i32> <i32 0, i32 1>
  %3 = tail call <2 x i32> @air.convert.u.v2i32.f.v2f32(<2 x float> %2) #6
  %4 = extractelement <2 x i32> %3, i64 0
  %5 = extractelement <2 x i32> %3, i64 1
  %6 = shl i32 %5, 6
  %7 = add i32 %6, %4
  %8 = mul i32 %7, 3
  %9 = add i32 %8, 1
  ret i32 %9
}
