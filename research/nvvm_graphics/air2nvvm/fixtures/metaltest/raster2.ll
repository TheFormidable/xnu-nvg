; ModuleID = 'src/metaltest/raster2.metal'
source_filename = "src/metaltest/raster2.metal"
target datalayout = "e-p:64:64:64-i1:8:8-i8:8:8-i16:16:16-i32:32:32-i64:64:64-f32:32:32-f64:64:64-v16:16:16-v24:32:32-v32:32:32-v48:64:64-v64:64:64-v96:128:128-v128:128:128-v192:256:256-v256:256:256-v512:512:512-v1024:1024:1024-n8:16:32"
target triple = "air64_v28-apple-macosx26.0.0"

; Function Attrs: mustprogress nofree norecurse nosync nounwind readnone willreturn
define <{ <4 x float>, <4 x float> }> @stageInVert(<2 x float> %0, <4 x float> %1, <2 x half> %2, float %3, <4 x float> %4) local_unnamed_addr #0 {
  %6 = shufflevector <2 x float> %0, <2 x float> poison, <4 x i32> <i32 undef, i32 1, i32 undef, i32 undef>
  %7 = extractelement <2 x float> %0, i64 0
  %8 = fadd float %7, %3
  %9 = insertelement <4 x float> <float poison, float poison, float 5.000000e-01, float 1.000000e+00>, float %8, i64 0
  %10 = shufflevector <4 x float> %9, <4 x float> %6, <4 x i32> <i32 0, i32 5, i32 2, i32 3>
  %11 = fmul <4 x float> %1, %4
  %12 = shufflevector <4 x float> %11, <4 x float> poison, <3 x i32> <i32 0, i32 1, i32 2>
  %13 = extractelement <2 x half> %2, i64 0
  %14 = fpext half %13 to float
  %15 = insertelement <3 x float> poison, float %14, i64 0
  %16 = shufflevector <3 x float> %15, <3 x float> poison, <3 x i32> zeroinitializer
  %17 = fmul <3 x float> %12, %16
  %18 = shufflevector <3 x float> %17, <3 x float> poison, <4 x i32> <i32 0, i32 1, i32 2, i32 undef>
  %19 = extractelement <2 x half> %2, i64 1
  %20 = fpext half %19 to float
  %21 = insertelement <4 x float> %18, float %20, i64 3
  %22 = insertvalue <{ <4 x float>, <4 x float> }> undef, <4 x float> %10, 0
  %23 = insertvalue <{ <4 x float>, <4 x float> }> %22, <4 x float> %21, 1
  ret <{ <4 x float>, <4 x float> }> %23
}

; Function Attrs: mustprogress nofree norecurse nosync nounwind readnone willreturn
define <4 x float> @stageInFrag(<4 x float> %0, <4 x float> returned %1) local_unnamed_addr #0 {
  ret <4 x float> %1
}

; Function Attrs: mustprogress nofree norecurse nosync nounwind readnone willreturn
define <{ <4 x float>, float }> @primVert(i32 noundef %0, <4 x float> addrspace(2)* nocapture noundef readonly "air-buffer-no-alias" %1) local_unnamed_addr #1 {
  %3 = zext i32 %0 to i64
  %4 = getelementptr inbounds <4 x float>, <4 x float> addrspace(2)* %1, i64 %3
  %5 = load <4 x float>, <4 x float> addrspace(2)* %4, align 16, !tbaa !77, !alias.scope !80
  %6 = insertvalue <{ <4 x float>, float }> undef, <4 x float> %5, 0
  %7 = insertvalue <{ <4 x float>, float }> %6, float 8.000000e+00, 1
  ret <{ <4 x float>, float }> %7
}

; Function Attrs: mustprogress nofree norecurse nosync nounwind readnone willreturn
define <4 x float> @primFrag(<4 x float> addrspace(2)* nocapture noundef readonly align 16 dereferenceable(16) "air-buffer-no-alias" %0) local_unnamed_addr #0 {
  %2 = load <4 x float>, <4 x float> addrspace(2)* %0, align 16, !tbaa !77, !alias.scope !83
  ret <4 x float> %2
}

; Function Attrs: mustprogress nofree nosync nounwind readnone willreturn
define <{ <4 x float> }> @fullTri(i32 noundef %0, float addrspace(2)* nocapture noundef readonly align 4 dereferenceable(4) "air-buffer-no-alias" %1) local_unnamed_addr #2 {
  %3 = shl i32 %0, 1
  %4 = and i32 %3, 2
  %5 = tail call float @air.convert.f.f32.u.i32(i32 %4) #7
  %6 = insertelement <2 x float> undef, float %5, i64 0
  %7 = and i32 %0, 2
  %8 = tail call float @air.convert.f.f32.u.i32(i32 %7) #7
  %9 = insertelement <2 x float> %6, float %8, i64 1
  %10 = tail call <2 x float> @llvm.fmuladd.v2f32(<2 x float> %9, <2 x float> <float 2.000000e+00, float 2.000000e+00>, <2 x float> <float -1.000000e+00, float -1.000000e+00>)
  %11 = shufflevector <2 x float> %10, <2 x float> poison, <4 x i32> <i32 0, i32 1, i32 undef, i32 undef>
  %12 = load float, float addrspace(2)* %1, align 4, !tbaa !86, !alias.scope !88
  %13 = insertelement <4 x float> %11, float 1.000000e+00, i64 3
  %14 = insertelement <4 x float> %13, float %12, i64 2
  %15 = insertvalue <{ <4 x float> }> undef, <4 x float> %14, 0
  ret <{ <4 x float> }> %15
}

; Function Attrs: mustprogress nofree nosync nounwind readnone willreturn
declare float @air.convert.f.f32.u.i32(i32) local_unnamed_addr #3

; Function Attrs: mustprogress nocallback nofree nosync nounwind readnone speculatable willreturn
declare <2 x float> @llvm.fmuladd.v2f32(<2 x float>, <2 x float>, <2 x float>) #4

; Function Attrs: mustprogress nofree norecurse nosync nounwind readnone willreturn
define <{ <4 x float> }> @posVert(i32 noundef %0, <4 x float> addrspace(2)* nocapture noundef readonly "air-buffer-no-alias" %1) local_unnamed_addr #1 {
  %3 = zext i32 %0 to i64
  %4 = getelementptr inbounds <4 x float>, <4 x float> addrspace(2)* %1, i64 %3
  %5 = load <4 x float>, <4 x float> addrspace(2)* %4, align 16, !tbaa !77, !alias.scope !91
  %6 = insertvalue <{ <4 x float> }> undef, <4 x float> %5, 0
  ret <{ <4 x float> }> %6
}

; Function Attrs: mustprogress nofree norecurse nosync nounwind readnone willreturn
define <4 x float> @solidFrag(<4 x float> addrspace(2)* nocapture noundef readonly align 16 dereferenceable(16) "air-buffer-no-alias" %0) local_unnamed_addr #0 {
  %2 = load <4 x float>, <4 x float> addrspace(2)* %0, align 16, !tbaa !77, !alias.scope !94
  ret <4 x float> %2
}

; Function Attrs: mustprogress nounwind willreturn
define <{ <4 x float>, float }> @discardDepthFrag(<4 x float> %0) local_unnamed_addr #5 {
  %2 = extractelement <4 x float> %0, i64 0
  %3 = fcmp olt float %2, 1.600000e+01
  br i1 %3, label %4, label %5

4:                                                ; preds = %1
  tail call void @air.discard_fragment() #8
  br label %5

5:                                                ; preds = %4, %1
  ret <{ <4 x float>, float }> <{ <4 x float> <float 1.000000e+00, float 0.000000e+00, float 0.000000e+00, float 1.000000e+00>, float 2.500000e-01 }>
}

; Function Attrs: mustprogress nofree norecurse nosync nounwind readnone willreturn
define <{ <4 x float>, <4 x float>, float, <4 x float>, i32, <4 x i32>, <4 x float>, <2 x float> }> @mrt8Frag(<4 x float> %0) local_unnamed_addr #0 {
  ret <{ <4 x float>, <4 x float>, float, <4 x float>, i32, <4 x i32>, <4 x float>, <2 x float> }> <{ <4 x float> <float 0x3FC99999A0000000, float 0x3FD99999A0000000, float 0x3FE3333340000000, float 0x3FE99999A0000000>, <4 x float> <float 1.500000e+00, float -2.250000e+00, float 1.250000e-01, float 6.550400e+04>, float 0x400921FB60000000, <4 x float> <float 0x3FD3333340000000, float 0x3FE3333340000000, float 0x3FECCCCCC0000000, float 1.000000e+00>, i32 200, <4 x i32> <i32 1, i32 -1, i32 123456789, i32 42>, <4 x float> <float 2.500000e+00, float 6.250000e-02, float 1.000000e+02, float 1.000000e+00>, <2 x float> <float 0xBFD3333340000000, float 0x3FE6666660000000> }>
}

; Function Attrs: mustprogress nofree norecurse nosync nounwind readnone willreturn
define <{ <4 x float>, <4 x float> }> @dualFrag(<4 x float> %0) local_unnamed_addr #0 {
  ret <{ <4 x float>, <4 x float> }> <{ <4 x float> <float 0x3FE99999A0000000, float 0x3FE3333340000000, float 0x3FD99999A0000000, float 1.000000e+00>, <4 x float> <float 5.000000e-01, float 2.500000e-01, float 1.000000e+00, float 7.500000e-01> }>
}

; Function Attrs: mustprogress nofree nosync nounwind readnone willreturn
define <{ <4 x float>, i32, <4 x float> }> @ampVert(i32 noundef %0, i16 noundef %1) local_unnamed_addr #2 {
  %3 = shl i32 %0, 1
  %4 = and i32 %3, 2
  %5 = tail call float @air.convert.f.f32.u.i32(i32 %4) #7
  %6 = insertelement <2 x float> undef, float %5, i64 0
  %7 = and i32 %0, 2
  %8 = tail call float @air.convert.f.f32.u.i32(i32 %7) #7
  %9 = insertelement <2 x float> %6, float %8, i64 1
  %10 = tail call <2 x float> @llvm.fmuladd.v2f32(<2 x float> %9, <2 x float> <float 2.000000e+00, float 2.000000e+00>, <2 x float> <float -1.000000e+00, float -1.000000e+00>)
  %11 = shufflevector <2 x float> %10, <2 x float> poison, <4 x i32> <i32 0, i32 1, i32 undef, i32 undef>
  %12 = shufflevector <4 x float> %11, <4 x float> <float poison, float poison, float 5.000000e-01, float 1.000000e+00>, <4 x i32> <i32 0, i32 1, i32 6, i32 7>
  %13 = icmp eq i16 %1, 0
  %14 = select i1 %13, <4 x float> <float 0.000000e+00, float 1.000000e+00, float 0.000000e+00, float 1.000000e+00>, <4 x float> <float 0.000000e+00, float 0.000000e+00, float 1.000000e+00, float 1.000000e+00>
  %15 = insertvalue <{ <4 x float>, i32, <4 x float> }> undef, <4 x float> %12, 0
  %16 = insertvalue <{ <4 x float>, i32, <4 x float> }> %15, i32 0, 1
  %17 = insertvalue <{ <4 x float>, i32, <4 x float> }> %16, <4 x float> %14, 2
  ret <{ <4 x float>, i32, <4 x float> }> %17
}

; Function Attrs: mustprogress nofree norecurse nosync nounwind readnone willreturn
define <4 x float> @ampFrag(<4 x float> %0, i32 %1, <4 x float> returned %2) local_unnamed_addr #0 {
  ret <4 x float> %2
}

; Function Attrs: mustprogress nounwind willreturn
declare void @air.discard_fragment() local_unnamed_addr #6

attributes #0 = { mustprogress nofree norecurse nosync nounwind readnone willreturn "frame-pointer"="all" "min-legal-vector-width"="128" "no-builtins" "no-trapping-math"="true" "stack-protector-buffer-size"="8" }
attributes #1 = { mustprogress nofree norecurse nosync nounwind readnone willreturn "frame-pointer"="all" "min-legal-vector-width"="0" "no-builtins" "no-trapping-math"="true" "stack-protector-buffer-size"="8" }
attributes #2 = { mustprogress nofree nosync nounwind readnone willreturn "frame-pointer"="all" "min-legal-vector-width"="0" "no-builtins" "no-trapping-math"="true" "stack-protector-buffer-size"="8" }
attributes #3 = { mustprogress nofree nosync nounwind readnone willreturn }
attributes #4 = { mustprogress nocallback nofree nosync nounwind readnone speculatable willreturn }
attributes #5 = { mustprogress nounwind willreturn "frame-pointer"="all" "min-legal-vector-width"="128" "no-builtins" "no-trapping-math"="true" "stack-protector-buffer-size"="8" }
attributes #6 = { mustprogress nounwind willreturn }
attributes #7 = { nounwind readnone willreturn }
attributes #8 = { nounwind willreturn }

!llvm.module.flags = !{!0, !1, !2, !3, !4, !5, !6, !7, !8}
!air.vertex = !{!9, !19, !25, !29, !30}
!air.fragment = !{!36, !42, !45, !46, !52, !63, !66}
!air.compile_options = !{!70, !71, !72}
!llvm.ident = !{!73}
!air.version = !{!74}
!air.language_version = !{!75}
!air.source_file_name = !{!76}

!0 = !{i32 2, !"SDK Version", [2 x i32] [i32 26, i32 5]}
!1 = !{i32 1, !"wchar_size", i32 4}
!2 = !{i32 7, !"frame-pointer", i32 2}
!3 = !{i32 7, !"air.max_device_buffers", i32 31}
!4 = !{i32 7, !"air.max_constant_buffers", i32 31}
!5 = !{i32 7, !"air.max_threadgroup_buffers", i32 31}
!6 = !{i32 7, !"air.max_textures", i32 128}
!7 = !{i32 7, !"air.max_read_write_textures", i32 8}
!8 = !{i32 7, !"air.max_samplers", i32 16}
!9 = !{<{ <4 x float>, <4 x float> }> (<2 x float>, <4 x float>, <2 x half>, float, <4 x float>)* @stageInVert, !10, !13}
!10 = !{!11, !12}
!11 = !{!"air.position", !"air.arg_type_name", !"float4", !"air.arg_name", !"position"}
!12 = !{!"air.vertex_output", !"generated(5colorDv4_f)", !"air.arg_type_name", !"float4", !"air.arg_name", !"color"}
!13 = !{!14, !15, !16, !17, !18}
!14 = !{i32 0, !"air.vertex_input", !"air.location_index", i32 0, i32 1, !"air.arg_type_name", !"float2", !"air.arg_name", !"pos"}
!15 = !{i32 1, !"air.vertex_input", !"air.location_index", i32 1, i32 1, !"air.arg_type_name", !"float4", !"air.arg_name", !"color"}
!16 = !{i32 2, !"air.vertex_input", !"air.location_index", i32 2, i32 1, !"air.arg_type_name", !"half2", !"air.arg_name", !"k"}
!17 = !{i32 3, !"air.vertex_input", !"air.location_index", i32 3, i32 1, !"air.arg_type_name", !"float", !"air.arg_name", !"offset"}
!18 = !{i32 4, !"air.vertex_input", !"air.location_index", i32 4, i32 1, !"air.arg_type_name", !"float4", !"air.arg_name", !"icolor"}
!19 = !{<{ <4 x float>, float }> (i32, <4 x float> addrspace(2)*)* @primVert, !20, !22}
!20 = !{!11, !21}
!21 = !{!"air.point_size", !"air.arg_type_name", !"float", !"air.arg_name", !"size"}
!22 = !{!23, !24}
!23 = !{i32 0, !"air.vertex_id", !"air.arg_type_name", !"uint", !"air.arg_name", !"vid"}
!24 = !{i32 1, !"air.buffer", !"air.location_index", i32 0, i32 1, !"air.read", !"air.address_space", i32 2, !"air.arg_type_size", i32 16, !"air.arg_type_align_size", i32 16, !"air.arg_type_name", !"float4", !"air.arg_name", !"p"}
!25 = !{<{ <4 x float> }> (i32, float addrspace(2)*)* @fullTri, !26, !27}
!26 = !{!11}
!27 = !{!23, !28}
!28 = !{i32 1, !"air.buffer", !"air.buffer_size", i32 4, !"air.location_index", i32 0, i32 1, !"air.read", !"air.address_space", i32 2, !"air.arg_type_size", i32 4, !"air.arg_type_align_size", i32 4, !"air.arg_type_name", !"float", !"air.arg_name", !"z"}
!29 = !{<{ <4 x float> }> (i32, <4 x float> addrspace(2)*)* @posVert, !26, !22}
!30 = !{<{ <4 x float>, i32, <4 x float> }> (i32, i16)* @ampVert, !31, !34}
!31 = !{!32, !33, !12}
!32 = !{!"air.position", !"air.shared", !"air.arg_type_name", !"float4", !"air.arg_name", !"position"}
!33 = !{!"air.render_target_array_index", !"air.shared", !"air.arg_type_name", !"uint", !"air.arg_name", !"layer"}
!34 = !{!23, !35}
!35 = !{i32 1, !"air.amplification_id", !"air.arg_type_name", !"ushort", !"air.arg_name", !"amp"}
!36 = !{<4 x float> (<4 x float>, <4 x float>)* @stageInFrag, !37, !39}
!37 = !{!38}
!38 = !{!"air.render_target", i32 0, i32 0, !"air.arg_type_name", !"float4"}
!39 = !{!40, !41}
!40 = !{i32 0, !"air.position", !"air.center", !"air.no_perspective", !"air.arg_type_name", !"float4", !"air.arg_name", !"position", !"air.arg_unused"}
!41 = !{i32 1, !"air.fragment_input", !"generated(5colorDv4_f)", !"air.center", !"air.perspective", !"air.arg_type_name", !"float4", !"air.arg_name", !"color"}
!42 = !{<4 x float> (<4 x float> addrspace(2)*)* @primFrag, !37, !43}
!43 = !{!44}
!44 = !{i32 0, !"air.buffer", !"air.buffer_size", i32 16, !"air.location_index", i32 0, i32 1, !"air.read", !"air.address_space", i32 2, !"air.arg_type_size", i32 16, !"air.arg_type_align_size", i32 16, !"air.arg_type_name", !"float4", !"air.arg_name", !"c"}
!45 = !{<4 x float> (<4 x float> addrspace(2)*)* @solidFrag, !37, !43}
!46 = !{<{ <4 x float>, float }> (<4 x float>)* @discardDepthFrag, !47, !50}
!47 = !{!48, !49}
!48 = !{!"air.render_target", i32 0, i32 0, !"air.arg_type_name", !"float4", !"air.arg_name", !"color"}
!49 = !{!"air.depth", !"air.depth_qualifier", !"air.any", !"air.arg_type_name", !"float", !"air.arg_name", !"depth"}
!50 = !{!51}
!51 = !{i32 0, !"air.position", !"air.center", !"air.no_perspective", !"air.arg_type_name", !"float4", !"air.arg_name", !"position"}
!52 = !{<{ <4 x float>, <4 x float>, float, <4 x float>, i32, <4 x i32>, <4 x float>, <2 x float> }> (<4 x float>)* @mrt8Frag, !53, !62}
!53 = !{!54, !55, !56, !57, !58, !59, !60, !61}
!54 = !{!"air.render_target", i32 0, i32 0, !"air.arg_type_name", !"float4", !"air.arg_name", !"c0"}
!55 = !{!"air.render_target", i32 1, i32 0, !"air.arg_type_name", !"float4", !"air.arg_name", !"c1"}
!56 = !{!"air.render_target", i32 2, i32 0, !"air.arg_type_name", !"float", !"air.arg_name", !"c2"}
!57 = !{!"air.render_target", i32 3, i32 0, !"air.arg_type_name", !"float4", !"air.arg_name", !"c3"}
!58 = !{!"air.render_target", i32 4, i32 0, !"air.arg_type_name", !"uint", !"air.arg_name", !"c4"}
!59 = !{!"air.render_target", i32 5, i32 0, !"air.arg_type_name", !"uint4", !"air.arg_name", !"c5"}
!60 = !{!"air.render_target", i32 6, i32 0, !"air.arg_type_name", !"float4", !"air.arg_name", !"c6"}
!61 = !{!"air.render_target", i32 7, i32 0, !"air.arg_type_name", !"float2", !"air.arg_name", !"c7"}
!62 = !{!40}
!63 = !{<{ <4 x float>, <4 x float> }> (<4 x float>)* @dualFrag, !64, !62}
!64 = !{!54, !65}
!65 = !{!"air.render_target", i32 0, i32 1, !"air.arg_type_name", !"float4", !"air.arg_name", !"c1"}
!66 = !{<4 x float> (<4 x float>, i32, <4 x float>)* @ampFrag, !37, !67}
!67 = !{!40, !68, !69}
!68 = !{i32 1, !"air.render_target_array_index", !"air.arg_type_name", !"uint", !"air.arg_name", !"layer", !"air.arg_unused"}
!69 = !{i32 2, !"air.fragment_input", !"generated(5colorDv4_f)", !"air.center", !"air.perspective", !"air.arg_type_name", !"float4", !"air.arg_name", !"color"}
!70 = !{!"air.compile.denorms_disable"}
!71 = !{!"air.compile.fast_math_disable"}
!72 = !{!"air.compile.framebuffer_fetch_enable"}
!73 = !{!"Apple metal version 32023.883 (metalfe-32023.883)"}
!74 = !{i32 2, i32 8, i32 0}
!75 = !{!"Metal", i32 3, i32 2, i32 0}
!76 = !{!"/Users/ike/Downloads/air-corpus-r3/src/metaltest/raster2.metal"}
!77 = !{!78, !78, i64 0}
!78 = !{!"omnipotent char", !79, i64 0}
!79 = !{!"Simple C++ TBAA"}
!80 = !{!81}
!81 = distinct !{!81, !82, !"air-alias-scope-arg(1)"}
!82 = distinct !{!82, !"air-alias-scopes(primVert)"}
!83 = !{!84}
!84 = distinct !{!84, !85, !"air-alias-scope-arg(0)"}
!85 = distinct !{!85, !"air-alias-scopes(primFrag)"}
!86 = !{!87, !87, i64 0}
!87 = !{!"float", !78, i64 0}
!88 = !{!89}
!89 = distinct !{!89, !90, !"air-alias-scope-arg(1)"}
!90 = distinct !{!90, !"air-alias-scopes(fullTri)"}
!91 = !{!92}
!92 = distinct !{!92, !93, !"air-alias-scope-arg(1)"}
!93 = distinct !{!93, !"air-alias-scopes(posVert)"}
!94 = !{!95}
!95 = distinct !{!95, !96, !"air-alias-scope-arg(0)"}
!96 = distinct !{!96, !"air-alias-scopes(solidFrag)"}
