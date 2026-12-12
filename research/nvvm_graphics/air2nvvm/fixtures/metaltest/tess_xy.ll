; ModuleID = 'src/metaltest/tess.metal'
source_filename = "src/metaltest/tess.metal"
target datalayout = "e-p:64:64:64-i1:8:8-i8:8:8-i16:16:16-i32:32:32-i64:64:64-f32:32:32-f64:64:64-v16:16:16-v24:32:32-v32:32:32-v48:64:64-v64:64:64-v96:128:128-v128:128:128-v192:256:256-v256:256:256-v512:512:512-v1024:1024:1024-n8:16:32"
target triple = "air64_v28-apple-macosx26.0.0"

%struct.QuadFactors = type { [4 x half], [2 x half] }
%struct._patch_control_point_t = type opaque

; Function Attrs: argmemonly mustprogress nofree norecurse nosync nounwind writeonly
define void @tessFactors(%struct.QuadFactors addrspace(1)* nocapture noundef writeonly "air-buffer-no-alias" %0, i32 noundef %1) local_unnamed_addr #0 {
  %3 = zext i32 %1 to i64
  br label %7

4:                                                ; preds = %7
  %5 = getelementptr inbounds %struct.QuadFactors, %struct.QuadFactors addrspace(1)* %0, i64 %3, i32 1, i64 0
  store half 0xH4400, half addrspace(1)* %5, align 2, !tbaa !38, !alias.scope !42
  %6 = getelementptr inbounds %struct.QuadFactors, %struct.QuadFactors addrspace(1)* %0, i64 %3, i32 1, i64 1
  store half 0xH4400, half addrspace(1)* %6, align 2, !tbaa !38, !alias.scope !42
  ret void

7:                                                ; preds = %2, %7
  %8 = phi i32 [ 0, %2 ], [ %11, %7 ]
  %9 = zext i32 %8 to i64
  %10 = getelementptr inbounds %struct.QuadFactors, %struct.QuadFactors addrspace(1)* %0, i64 %3, i32 0, i64 %9
  store half 0xH4400, half addrspace(1)* %10, align 2, !tbaa !38, !alias.scope !42
  %11 = add nuw nsw i32 %8, 1
  %12 = icmp eq i32 %11, 4
  br i1 %12, label %4, label %7, !llvm.loop !45
}

; Function Attrs: convergent mustprogress nofree nounwind readonly willreturn
define <{ <4 x float>, <4 x float> }> @tessVert(%struct._patch_control_point_t* %0, <2 x float> noundef %1) local_unnamed_addr #1 {
  %3 = shufflevector <2 x float> %1, <2 x float> poison, <4 x i32> <i32 0, i32 1, i32 undef, i32 undef>
  %4 = tail call { <4 x float> } @_Z12ControlPoint.MTL_CONTROL_POINT_FN(i32 0, %struct._patch_control_point_t* %0) #5
  %5 = extractvalue { <4 x float> } %4, 0
  %6 = tail call { <4 x float> } @_Z12ControlPoint.MTL_CONTROL_POINT_FN(i32 1, %struct._patch_control_point_t* %0) #5
  %7 = extractvalue { <4 x float> } %6, 0
  %8 = shufflevector <2 x float> %1, <2 x float> undef, <4 x i32> zeroinitializer
  %9 = tail call <4 x float> @air.mix.v4f32(<4 x float> %5, <4 x float> %7, <4 x float> %8) #6
  %10 = tail call { <4 x float> } @_Z12ControlPoint.MTL_CONTROL_POINT_FN(i32 3, %struct._patch_control_point_t* %0) #5
  %11 = extractvalue { <4 x float> } %10, 0
  %12 = tail call { <4 x float> } @_Z12ControlPoint.MTL_CONTROL_POINT_FN(i32 2, %struct._patch_control_point_t* %0) #5
  %13 = extractvalue { <4 x float> } %12, 0
  %14 = tail call <4 x float> @air.mix.v4f32(<4 x float> %11, <4 x float> %13, <4 x float> %8) #6
  %15 = shufflevector <2 x float> %1, <2 x float> undef, <4 x i32> <i32 1, i32 1, i32 1, i32 1>
  %16 = tail call <4 x float> @air.mix.v4f32(<4 x float> %9, <4 x float> %14, <4 x float> %15) #6
  %17 = shufflevector <4 x float> %3, <4 x float> <float poison, float poison, float 0.000000e+00, float 1.000000e+00>, <4 x i32> <i32 0, i32 1, i32 6, i32 7>
  %xy16 = shufflevector <4 x float> %16, <4 x float> <float 0.0, float 0.0, float 0.0, float 1.0>, <4 x i32> <i32 0, i32 1, i32 6, i32 7>
  %18 = insertvalue <{ <4 x float>, <4 x float> }> undef, <4 x float> %xy16, 0
  %19 = insertvalue <{ <4 x float>, <4 x float> }> %18, <4 x float> %17, 1
  ret <{ <4 x float>, <4 x float> }> %19
}

; Function Attrs: convergent mustprogress nofree nounwind readonly willreturn
declare { <4 x float> } @_Z12ControlPoint.MTL_CONTROL_POINT_FN(i32, %struct._patch_control_point_t*) local_unnamed_addr #2 section "air.externally_defined"

; Function Attrs: mustprogress nofree norecurse nosync nounwind readnone willreturn
define <4 x float> @tessFrag(<4 x float> %0, <4 x float> returned %1) local_unnamed_addr #3 {
  ret <4 x float> %1
}

; Function Attrs: mustprogress nofree nosync nounwind readnone willreturn
declare <4 x float> @air.mix.v4f32(<4 x float>, <4 x float>, <4 x float>) local_unnamed_addr #4

attributes #0 = { argmemonly mustprogress nofree norecurse nosync nounwind writeonly "frame-pointer"="all" "min-legal-vector-width"="0" "no-builtins" "no-trapping-math"="true" "stack-protector-buffer-size"="8" }
attributes #1 = { convergent mustprogress nofree nounwind readonly willreturn "frame-pointer"="all" "min-legal-vector-width"="128" "no-builtins" "no-trapping-math"="true" "stack-protector-buffer-size"="8" }
attributes #2 = { convergent mustprogress nofree nounwind readonly willreturn }
attributes #3 = { mustprogress nofree norecurse nosync nounwind readnone willreturn "frame-pointer"="all" "min-legal-vector-width"="128" "no-builtins" "no-trapping-math"="true" "stack-protector-buffer-size"="8" }
attributes #4 = { mustprogress nofree nosync nounwind readnone willreturn }
attributes #5 = { convergent nounwind readonly willreturn }
attributes #6 = { nounwind readnone willreturn }

!llvm.module.flags = !{!0, !1, !2, !3, !4, !5, !6, !7, !8}
!air.kernel = !{!9}
!air.vertex = !{!15}
!air.fragment = !{!25}
!air.compile_options = !{!31, !32, !33}
!llvm.ident = !{!34}
!air.version = !{!35}
!air.language_version = !{!36}
!air.source_file_name = !{!37}

!0 = !{i32 2, !"SDK Version", [2 x i32] [i32 26, i32 5]}
!1 = !{i32 1, !"wchar_size", i32 4}
!2 = !{i32 7, !"frame-pointer", i32 2}
!3 = !{i32 7, !"air.max_device_buffers", i32 31}
!4 = !{i32 7, !"air.max_constant_buffers", i32 31}
!5 = !{i32 7, !"air.max_threadgroup_buffers", i32 31}
!6 = !{i32 7, !"air.max_textures", i32 128}
!7 = !{i32 7, !"air.max_read_write_textures", i32 8}
!8 = !{i32 7, !"air.max_samplers", i32 16}
!9 = !{void (%struct.QuadFactors addrspace(1)*, i32)* @tessFactors, !10, !11}
!10 = !{}
!11 = !{!12, !14}
!12 = !{i32 0, !"air.buffer", !"air.location_index", i32 0, i32 1, !"air.read_write", !"air.address_space", i32 1, !"air.struct_type_info", !13, !"air.arg_type_size", i32 12, !"air.arg_type_align_size", i32 2, !"air.arg_type_name", !"QuadFactors", !"air.arg_name", !"f"}
!13 = !{i32 0, i32 2, i32 4, !"half", !"edge", i32 8, i32 2, i32 2, !"half", !"inside"}
!14 = !{i32 1, !"air.thread_position_in_grid", !"air.arg_type_name", !"uint", !"air.arg_name", !"i"}
!15 = !{<{ <4 x float>, <4 x float> }> (%struct._patch_control_point_t*, <2 x float>)* @tessVert, !16, !19, !24}
!16 = !{!17, !18}
!17 = !{!"air.position", !"air.arg_type_name", !"float4", !"air.arg_name", !"position"}
!18 = !{!"air.vertex_output", !"generated(5colorDv4_f)", !"air.arg_type_name", !"float4", !"air.arg_name", !"color"}
!19 = !{!20, !23}
!20 = !{i32 0, !"air.patch_control_point_input", !21, !22}
!21 = !{!"air.patch_control_point_function", { <4 x float> } (i32, %struct._patch_control_point_t*)* @_Z12ControlPoint.MTL_CONTROL_POINT_FN}
!22 = !{!"air.location_index", i32 0, i32 1, !"air.arg_type_name", !"float4", !"air.arg_name", !"position"}
!23 = !{i32 1, !"air.position_in_patch", !"air.arg_type_name", !"float2", !"air.arg_name", !"uv"}
!24 = !{!"air.patch", !"quad", !"air.patch_control_point", i32 4}
!25 = !{<4 x float> (<4 x float>, <4 x float>)* @tessFrag, !26, !28}
!26 = !{!27}
!27 = !{!"air.render_target", i32 0, i32 0, !"air.arg_type_name", !"float4"}
!28 = !{!29, !30}
!29 = !{i32 0, !"air.position", !"air.center", !"air.no_perspective", !"air.arg_type_name", !"float4", !"air.arg_name", !"position", !"air.arg_unused"}
!30 = !{i32 1, !"air.fragment_input", !"generated(5colorDv4_f)", !"air.center", !"air.perspective", !"air.arg_type_name", !"float4", !"air.arg_name", !"color"}
!31 = !{!"air.compile.denorms_disable"}
!32 = !{!"air.compile.fast_math_disable"}
!33 = !{!"air.compile.framebuffer_fetch_enable"}
!34 = !{!"Apple metal version 32023.883 (metalfe-32023.883)"}
!35 = !{i32 2, i32 8, i32 0}
!36 = !{!"Metal", i32 3, i32 2, i32 0}
!37 = !{!"/Users/ike/Downloads/air-corpus-r3/src/metaltest/tess.metal"}
!38 = !{!39, !39, i64 0}
!39 = !{!"half", !40, i64 0}
!40 = !{!"omnipotent char", !41, i64 0}
!41 = !{!"Simple C++ TBAA"}
!42 = !{!43}
!43 = distinct !{!43, !44, !"air-alias-scope-arg(0)"}
!44 = distinct !{!44, !"air-alias-scopes(tessFactors)"}
!45 = distinct !{!45, !46}
!46 = !{!"llvm.loop.mustprogress"}
