; ModuleID = 'rt_curve.air'
source_filename = "rt_curve.metal"
target datalayout = "e-p:64:64:64-i1:8:8-i8:8:8-i16:16:16-i32:32:32-i64:64:64-f32:32:32-f64:64:64-v16:16:16-v24:32:32-v32:32:32-v48:64:64-v64:64:64-v96:128:128-v128:128:128-v192:256:256-v256:256:256-v512:512:512-v1024:1024:1024-n8:16:32"
target triple = "air64_v27-apple-macosx15.0.0"

; Function Attrs: mustprogress nounwind willreturn
define void @curveHit(ptr addrspace(1) %0, ptr addrspace(1) nocapture noundef writeonly "air-buffer-no-alias" %1, i32 noundef %2) local_unnamed_addr #0 {
  %4 = tail call ptr addrspace(1) @air.get_null_intersection_function_table() #6
  %5 = tail call { i32, float, i32, i32, ptr addrspace(1), <2 x float>, i1, float } @air.intersect.triangle_data.curve_data(<3 x float> <float 0.000000e+00, float 0.000000e+00, float 1.000000e+00>, <3 x float> <float 0.000000e+00, float 0.000000e+00, float -1.000000e+00>, float 0x3F50624DE0000000, float 1.000000e+01, ptr addrspace(1) readonly %0, ptr addrspace(1) readonly %4, ptr null, i64 0, i32 0, i32 0, i32 0, i32 0, i32 0, i32 5, i32 -1, i32 -1, i32 0, i1 false) #7
  %6 = extractvalue { i32, float, i32, i32, ptr addrspace(1), <2 x float>, i1, float } %5, 0
  %7 = extractvalue { i32, float, i32, i32, ptr addrspace(1), <2 x float>, i1, float } %5, 1
  %8 = extractvalue { i32, float, i32, i32, ptr addrspace(1), <2 x float>, i1, float } %5, 2
  %9 = extractvalue { i32, float, i32, i32, ptr addrspace(1), <2 x float>, i1, float } %5, 7
  %10 = tail call fast float @air.convert.f.f32.u.i32(i32 %6) #8
  %11 = insertelement <4 x float> undef, float %10, i64 0
  %12 = insertelement <4 x float> %11, float %7, i64 1
  %13 = insertelement <4 x float> %12, float %9, i64 2
  %14 = tail call fast float @air.convert.f.f32.u.i32(i32 %8) #8
  %15 = insertelement <4 x float> %13, float %14, i64 3
  %16 = zext i32 %2 to i64
  %17 = getelementptr inbounds <4 x float>, ptr addrspace(1) %1, i64 %16
  store <4 x float> %15, ptr addrspace(1) %17, align 16, !tbaa !26, !alias.scope !29, !noalias !32
  ret void
}

; Function Attrs: mustprogress nofree nosync nounwind willreturn memory(none)
declare float @air.convert.f.f32.u.i32(i32) local_unnamed_addr #1

; Function Attrs: mustprogress nounwind willreturn
define void @curveInst(ptr addrspace(1) %0, ptr addrspace(1) nocapture noundef writeonly "air-buffer-no-alias" %1, i32 noundef %2) local_unnamed_addr #0 {
  %4 = tail call ptr addrspace(1) @air.get_null_intersection_function_table() #6
  %5 = tail call { i32, float, i32, i32, ptr addrspace(1), i32, i32, float } @air.intersect.instancing.curve_data(<3 x float> <float 0.000000e+00, float 0.000000e+00, float 1.000000e+00>, <3 x float> <float 0.000000e+00, float 0.000000e+00, float -1.000000e+00>, float 0x3F50624DE0000000, float 1.000000e+01, ptr addrspace(1) readonly %0, i32 -1, ptr addrspace(1) readonly %4, ptr null, i64 0, i32 0, i32 0, i32 0, i32 0, i32 0, i32 4, i32 -1, i32 -1, i32 0, i1 false, i1 false) #7
  %6 = extractvalue { i32, float, i32, i32, ptr addrspace(1), i32, i32, float } %5, 0
  %7 = extractvalue { i32, float, i32, i32, ptr addrspace(1), i32, i32, float } %5, 1
  %8 = extractvalue { i32, float, i32, i32, ptr addrspace(1), i32, i32, float } %5, 5
  %9 = extractvalue { i32, float, i32, i32, ptr addrspace(1), i32, i32, float } %5, 7
  %10 = tail call fast float @air.convert.f.f32.u.i32(i32 %6) #8
  %11 = insertelement <4 x float> undef, float %10, i64 0
  %12 = insertelement <4 x float> %11, float %7, i64 1
  %13 = insertelement <4 x float> %12, float %9, i64 2
  %14 = tail call fast float @air.convert.f.f32.u.i32(i32 %8) #8
  %15 = insertelement <4 x float> %13, float %14, i64 3
  %16 = zext i32 %2 to i64
  %17 = getelementptr inbounds <4 x float>, ptr addrspace(1) %1, i64 %16
  store <4 x float> %15, ptr addrspace(1) %17, align 16, !tbaa !26, !alias.scope !34, !noalias !37
  ret void
}

; Function Attrs: nounwind
define void @curveQuery(ptr addrspace(1) %0, ptr addrspace(1) nocapture noundef writeonly "air-buffer-no-alias" %1, i32 noundef %2) local_unnamed_addr #2 {
  %4 = tail call ptr @air.allocate_intersection_query.curve_data() #7
  tail call void @air.reset_intersection_query.curve_data(ptr %4, <3 x float> <float 0.000000e+00, float 0.000000e+00, float 1.000000e+00>, <3 x float> <float 0.000000e+00, float 0.000000e+00, float -1.000000e+00>, float 0x3F50624DE0000000, float 1.000000e+01, ptr addrspace(1) readonly %0, i32 0, i32 0, i32 0, i32 0, i32 0, i32 3, i32 -1, i32 -1, i32 0, i1 false) #7
  br label %5

5:                                                ; preds = %5, %3
  %6 = tail call i1 @air.next_intersection_query.curve_data(ptr %4) #7
  br i1 %6, label %5, label %7, !llvm.loop !39

7:                                                ; preds = %5
  %8 = tail call i32 @air.get_committed_intersection_type_intersection_query.curve_data(ptr nocapture readonly %4) #9
  %9 = tail call fast float @air.convert.f.f32.u.i32(i32 %8) #8
  %10 = tail call fast float @air.get_committed_distance_intersection_query.curve_data(ptr nocapture readonly %4) #9
  %11 = tail call fast float @air.get_committed_curve_parameter_intersection_query.curve_data(ptr nocapture readonly %4) #9
  %12 = insertelement <4 x float> <float poison, float poison, float poison, float 0.000000e+00>, float %9, i64 0
  %13 = insertelement <4 x float> %12, float %10, i64 1
  %14 = insertelement <4 x float> %13, float %11, i64 2
  %15 = zext i32 %2 to i64
  %16 = getelementptr inbounds <4 x float>, ptr addrspace(1) %1, i64 %15
  store <4 x float> %14, ptr addrspace(1) %16, align 16, !tbaa !26, !alias.scope !41, !noalias !44
  tail call void @air.deallocate_intersection_query.curve_data(ptr %4) #7
  ret void
}

; Function Attrs: mustprogress nounwind willreturn
declare ptr @air.allocate_intersection_query.curve_data() local_unnamed_addr #3

; Function Attrs: mustprogress nounwind willreturn
declare void @air.deallocate_intersection_query.curve_data(ptr) local_unnamed_addr #3

; Function Attrs: mustprogress nounwind willreturn
declare void @air.reset_intersection_query.curve_data(ptr, <3 x float>, <3 x float>, float, float, ptr addrspace(1) readonly, i32, i32, i32, i32, i32, i32, i32, i32, i32, i1) local_unnamed_addr #3

; Function Attrs: mustprogress nofree nounwind willreturn memory(inaccessiblemem: read)
declare ptr addrspace(1) @air.get_null_intersection_function_table() local_unnamed_addr #4

; Function Attrs: mustprogress nounwind willreturn
declare { i32, float, i32, i32, ptr addrspace(1), <2 x float>, i1, float } @air.intersect.triangle_data.curve_data(<3 x float>, <3 x float>, float, float, ptr addrspace(1) readonly, ptr addrspace(1) readonly, ptr, i64, i32, i32, i32, i32, i32, i32, i32, i32, i32, i1) local_unnamed_addr #3

; Function Attrs: mustprogress nounwind willreturn
declare { i32, float, i32, i32, ptr addrspace(1), i32, i32, float } @air.intersect.instancing.curve_data(<3 x float>, <3 x float>, float, float, ptr addrspace(1) readonly, i32, ptr addrspace(1) readonly, ptr, i64, i32, i32, i32, i32, i32, i32, i32, i32, i32, i1, i1) local_unnamed_addr #3

; Function Attrs: mustprogress nounwind willreturn
declare i1 @air.next_intersection_query.curve_data(ptr) local_unnamed_addr #3

; Function Attrs: mustprogress nofree nounwind willreturn memory(argmem: read)
declare i32 @air.get_committed_intersection_type_intersection_query.curve_data(ptr nocapture readonly) local_unnamed_addr #5

; Function Attrs: mustprogress nofree nounwind willreturn memory(argmem: read)
declare float @air.get_committed_distance_intersection_query.curve_data(ptr nocapture readonly) local_unnamed_addr #5

; Function Attrs: mustprogress nofree nounwind willreturn memory(argmem: read)
declare float @air.get_committed_curve_parameter_intersection_query.curve_data(ptr nocapture readonly) local_unnamed_addr #5

attributes #0 = { mustprogress nounwind willreturn "approx-func-fp-math"="true" "frame-pointer"="all" "min-legal-vector-width"="96" "no-builtins" "no-infs-fp-math"="true" "no-nans-fp-math"="true" "no-signed-zeros-fp-math"="true" "no-trapping-math"="true" "stack-protector-buffer-size"="8" "unsafe-fp-math"="true" }
attributes #1 = { mustprogress nofree nosync nounwind willreturn memory(none) }
attributes #2 = { nounwind "approx-func-fp-math"="true" "frame-pointer"="all" "min-legal-vector-width"="96" "no-builtins" "no-infs-fp-math"="true" "no-nans-fp-math"="true" "no-signed-zeros-fp-math"="true" "no-trapping-math"="true" "stack-protector-buffer-size"="8" "unsafe-fp-math"="true" }
attributes #3 = { mustprogress nounwind willreturn }
attributes #4 = { mustprogress nofree nounwind willreturn memory(inaccessiblemem: read) }
attributes #5 = { mustprogress nofree nounwind willreturn memory(argmem: read) }
attributes #6 = { nounwind willreturn memory(inaccessiblemem: read) }
attributes #7 = { nounwind willreturn }
attributes #8 = { nounwind willreturn memory(none) }
attributes #9 = { nounwind willreturn memory(argmem: read) }

!llvm.module.flags = !{!0, !1, !2, !3, !4, !5, !6, !7, !8}
!air.kernel = !{!9, !15, !18}
!air.compile_options = !{!19, !20, !21}
!llvm.ident = !{!22}
!air.version = !{!23}
!air.language_version = !{!24}
!air.source_file_name = !{!25}

!0 = !{i32 2, !"SDK Version", [2 x i32] [i32 26, i32 2]}
!1 = !{i32 1, !"wchar_size", i32 4}
!2 = !{i32 7, !"frame-pointer", i32 2}
!3 = !{i32 7, !"air.max_device_buffers", i32 31}
!4 = !{i32 7, !"air.max_constant_buffers", i32 31}
!5 = !{i32 7, !"air.max_threadgroup_buffers", i32 31}
!6 = !{i32 7, !"air.max_textures", i32 128}
!7 = !{i32 7, !"air.max_read_write_textures", i32 8}
!8 = !{i32 7, !"air.max_samplers", i32 16}
!9 = !{ptr @curveHit, !10, !11}
!10 = !{}
!11 = !{!12, !13, !14}
!12 = !{i32 0, !"air.primitive_acceleration_structure", !"air.location_index", i32 0, i32 1, !"air.read", !"air.arg_type_name", !"acceleration_structure<>", !"air.arg_name", !"accel"}
!13 = !{i32 1, !"air.buffer", !"air.location_index", i32 1, i32 1, !"air.read_write", !"air.address_space", i32 1, !"air.arg_type_size", i32 16, !"air.arg_type_align_size", i32 16, !"air.arg_type_name", !"float4", !"air.arg_name", !"out"}
!14 = !{i32 2, !"air.thread_position_in_grid", !"air.arg_type_name", !"uint", !"air.arg_name", !"i"}
!15 = !{ptr @curveInst, !10, !16}
!16 = !{!17, !13, !14}
!17 = !{i32 0, !"air.instance_acceleration_structure", !"air.location_index", i32 0, i32 1, !"air.read", !"air.arg_type_name", !"acceleration_structure<instancing>", !"air.arg_name", !"accel"}
!18 = !{ptr @curveQuery, !10, !11}
!19 = !{!"air.compile.denorms_disable"}
!20 = !{!"air.compile.fast_math_enable"}
!21 = !{!"air.compile.framebuffer_fetch_enable"}
!22 = !{!"Apple metal version 32023.864 (metalfe-32023.864)"}
!23 = !{i32 2, i32 7, i32 0}
!24 = !{!"Metal", i32 3, i32 1, i32 0}
!25 = !{!"/Users/ike/xnu-nvg-work/wt-metal13/research/nvvm_graphics/air2nvvm/fixtures/rt-src/rt_curve.metal"}
!26 = !{!27, !27, i64 0}
!27 = !{!"omnipotent char", !28, i64 0}
!28 = !{!"Simple C++ TBAA"}
!29 = !{!30}
!30 = distinct !{!30, !31, !"air-alias-scope-arg(1)"}
!31 = distinct !{!31, !"air-alias-scopes(curveHit)"}
!32 = !{!33}
!33 = distinct !{!33, !31, !"air-alias-scope-arg(0)"}
!34 = !{!35}
!35 = distinct !{!35, !36, !"air-alias-scope-arg(1)"}
!36 = distinct !{!36, !"air-alias-scopes(curveInst)"}
!37 = !{!38}
!38 = distinct !{!38, !36, !"air-alias-scope-arg(0)"}
!39 = distinct !{!39, !40}
!40 = !{!"llvm.loop.mustprogress"}
!41 = !{!42}
!42 = distinct !{!42, !43, !"air-alias-scope-arg(1)"}
!43 = distinct !{!43, !"air-alias-scopes(curveQuery)"}
!44 = !{!45}
!45 = distinct !{!45, !43, !"air-alias-scope-arg(0)"}
