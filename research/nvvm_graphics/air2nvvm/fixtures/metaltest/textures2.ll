; ModuleID = 'src/metaltest/textures2.metal'
source_filename = "src/metaltest/textures2.metal"
target datalayout = "e-p:64:64:64-i1:8:8-i8:8:8-i16:16:16-i32:32:32-i64:64:64-f32:32:32-f64:64:64-v16:16:16-v24:32:32-v32:32:32-v48:64:64-v64:64:64-v96:128:128-v128:128:128-v192:256:256-v256:256:256-v512:512:512-v1024:1024:1024-n8:16:32"
target triple = "air64_v28-apple-macosx26.0.0"

%struct._texture_2d_t = type opaque
%struct._sampler_t = type opaque
%struct._depth_2d_t = type opaque
%struct._texture_cube_t = type opaque
%struct._texture_3d_t = type opaque

; Function Attrs: argmemonly convergent mustprogress nofree nounwind willreturn
define void @sampleTexel(%struct._texture_2d_t addrspace(1)* nocapture readonly %0, %struct._sampler_t addrspace(2)* nocapture readonly %1, <4 x float> addrspace(1)* nocapture noundef writeonly "air-buffer-no-alias" %2, <2 x float> addrspace(2)* nocapture noundef readonly align 8 dereferenceable(8) "air-buffer-no-alias" %3) local_unnamed_addr #0 {
  %5 = load <2 x float>, <2 x float> addrspace(2)* %3, align 8, !tbaa !50, !alias.scope !53, !noalias !56
  %6 = tail call { <4 x float>, i8 } @air.sample_texture_2d.v4f32(%struct._texture_2d_t addrspace(1)* nocapture readonly %0, %struct._sampler_t addrspace(2)* nocapture readonly %1, <2 x float> %5, i1 true, <2 x i32> zeroinitializer, i1 false, float 0.000000e+00, float 0.000000e+00, i32 0) #8, !alias.scope !60, !noalias !61
  %7 = extractvalue { <4 x float>, i8 } %6, 0
  store <4 x float> %7, <4 x float> addrspace(1)* %2, align 16, !tbaa !50, !alias.scope !62, !noalias !63
  ret void
}

; Function Attrs: mustprogress nofree nounwind willreturn
define void @readTexelInt(%struct._texture_2d_t addrspace(1)* nocapture readonly %0, <4 x i32> addrspace(1)* nocapture noundef writeonly "air-buffer-no-alias" %1) local_unnamed_addr #1 {
  %3 = tail call %struct._sampler_t addrspace(2)* @air.get_read_sampler() #9
  %4 = tail call { <4 x i32>, i8 } @air.read_texture_2d.s.v4i32(%struct._texture_2d_t addrspace(1)* nocapture readonly %0, %struct._sampler_t addrspace(2)* %3, <2 x i32> <i32 1, i32 2>, <2 x i32> zeroinitializer, i32 0, i32 1) #10
  %5 = extractvalue { <4 x i32>, i8 } %4, 0
  store <4 x i32> %5, <4 x i32> addrspace(1)* %1, align 16, !tbaa !50, !alias.scope !64, !noalias !67
  ret void
}

; Function Attrs: mustprogress nofree nounwind willreturn
define void @readTexelUint(%struct._texture_2d_t addrspace(1)* nocapture readonly %0, <4 x i32> addrspace(1)* nocapture noundef writeonly "air-buffer-no-alias" %1) local_unnamed_addr #1 {
  %3 = tail call %struct._sampler_t addrspace(2)* @air.get_read_sampler() #9
  %4 = tail call { <4 x i32>, i8 } @air.read_texture_2d.u.v4i32(%struct._texture_2d_t addrspace(1)* nocapture readonly %0, %struct._sampler_t addrspace(2)* %3, <2 x i32> <i32 1, i32 2>, <2 x i32> zeroinitializer, i32 0, i32 1) #10
  %5 = extractvalue { <4 x i32>, i8 } %4, 0
  store <4 x i32> %5, <4 x i32> addrspace(1)* %1, align 16, !tbaa !50, !alias.scope !69, !noalias !72
  ret void
}

; Function Attrs: argmemonly convergent mustprogress nofree nounwind willreturn
define void @samplerModes(%struct._texture_2d_t addrspace(1)* nocapture readonly %0, %struct._sampler_t addrspace(2)* nocapture readonly %1, <4 x float> addrspace(1)* nocapture noundef writeonly "air-buffer-no-alias" %2, <2 x float> addrspace(2)* nocapture noundef readonly "air-buffer-no-alias" %3, i32 noundef %4) local_unnamed_addr #0 {
  %6 = zext i32 %4 to i64
  %7 = getelementptr inbounds <2 x float>, <2 x float> addrspace(2)* %3, i64 %6
  %8 = load <2 x float>, <2 x float> addrspace(2)* %7, align 8, !tbaa !50, !alias.scope !74, !noalias !77
  %9 = tail call { <4 x float>, i8 } @air.sample_texture_2d.v4f32(%struct._texture_2d_t addrspace(1)* nocapture readonly %0, %struct._sampler_t addrspace(2)* nocapture readonly %1, <2 x float> %8, i1 true, <2 x i32> zeroinitializer, i1 false, float 0.000000e+00, float 0.000000e+00, i32 0) #8, !alias.scope !81, !noalias !82
  %10 = extractvalue { <4 x float>, i8 } %9, 0
  %11 = getelementptr inbounds <4 x float>, <4 x float> addrspace(1)* %2, i64 %6
  store <4 x float> %10, <4 x float> addrspace(1)* %11, align 16, !tbaa !50, !alias.scope !83, !noalias !84
  ret void
}

; Function Attrs: argmemonly convergent mustprogress nofree nounwind willreturn
define void @sampleLevel(%struct._texture_2d_t addrspace(1)* nocapture readonly %0, %struct._sampler_t addrspace(2)* nocapture readonly %1, <4 x float> addrspace(1)* nocapture noundef writeonly "air-buffer-no-alias" %2, float addrspace(2)* nocapture noundef readonly align 4 dereferenceable(4) "air-buffer-no-alias" %3) local_unnamed_addr #0 {
  %5 = load float, float addrspace(2)* %3, align 4, !tbaa !85, !alias.scope !87, !noalias !90
  %6 = tail call { <4 x float>, i8 } @air.sample_texture_2d.v4f32(%struct._texture_2d_t addrspace(1)* nocapture readonly %0, %struct._sampler_t addrspace(2)* nocapture readonly %1, <2 x float> <float 5.000000e-01, float 5.000000e-01>, i1 true, <2 x i32> zeroinitializer, i1 true, float %5, float 0.000000e+00, i32 0) #8, !alias.scope !94, !noalias !95
  %7 = extractvalue { <4 x float>, i8 } %6, 0
  store <4 x float> %7, <4 x float> addrspace(1)* %2, align 16, !tbaa !50, !alias.scope !96, !noalias !97
  ret void
}

; Function Attrs: argmemonly convergent mustprogress nofree nounwind willreturn
define void @sampleCompare(%struct._depth_2d_t addrspace(1)* nocapture readonly %0, %struct._sampler_t addrspace(2)* nocapture readonly %1, float addrspace(1)* nocapture noundef writeonly "air-buffer-no-alias" %2, float addrspace(2)* nocapture noundef readonly "air-buffer-no-alias" %3, i32 noundef %4) local_unnamed_addr #2 {
  %6 = zext i32 %4 to i64
  %7 = getelementptr inbounds float, float addrspace(2)* %3, i64 %6
  %8 = load float, float addrspace(2)* %7, align 4, !tbaa !85, !alias.scope !98, !noalias !101
  %9 = tail call { float, i8 } @air.sample_compare_depth_2d.f32(%struct._depth_2d_t addrspace(1)* nocapture readonly %0, %struct._sampler_t addrspace(2)* nocapture readonly %1, i32 1, <2 x float> <float 5.000000e-01, float 5.000000e-01>, float %8, i1 true, <2 x i32> zeroinitializer, i1 false, float 0.000000e+00, float 0.000000e+00, i32 0) #8, !alias.scope !105, !noalias !106
  %10 = extractvalue { float, i8 } %9, 0
  %11 = getelementptr inbounds float, float addrspace(1)* %2, i64 %6
  store float %10, float addrspace(1)* %11, align 4, !tbaa !85, !alias.scope !107, !noalias !108
  ret void
}

; Function Attrs: convergent mustprogress nofree nounwind willreturn
define void @cubeSample(%struct._texture_cube_t addrspace(1)* %0, %struct._sampler_t addrspace(2)* nocapture readonly %1, <4 x float> addrspace(1)* nocapture noundef writeonly "air-buffer-no-alias" %2, i32 noundef %3) local_unnamed_addr #3 {
  switch i32 %3, label %9 [
    i32 0, label %10
    i32 1, label %5
    i32 2, label %6
    i32 3, label %7
    i32 4, label %8
  ]

5:                                                ; preds = %4
  br label %10

6:                                                ; preds = %4
  br label %10

7:                                                ; preds = %4
  br label %10

8:                                                ; preds = %4
  br label %10

9:                                                ; preds = %4
  br label %10

10:                                               ; preds = %4, %5, %7, %9, %8, %6
  %11 = phi <3 x float> [ <float -1.000000e+00, float 0.000000e+00, float 0.000000e+00>, %5 ], [ <float 0.000000e+00, float 1.000000e+00, float 0.000000e+00>, %6 ], [ <float 0.000000e+00, float -1.000000e+00, float 0.000000e+00>, %7 ], [ <float 0.000000e+00, float 0.000000e+00, float 1.000000e+00>, %8 ], [ <float 0.000000e+00, float 0.000000e+00, float -1.000000e+00>, %9 ], [ <float 1.000000e+00, float 0.000000e+00, float 0.000000e+00>, %4 ]
  %12 = tail call { <4 x float>, i8 } @air.sample_texture_cube.v4f32(%struct._texture_cube_t addrspace(1)* nocapture readonly %0, %struct._sampler_t addrspace(2)* nocapture readonly %1, <3 x float> %11, i1 false, float 0.000000e+00, float 0.000000e+00, i32 0) #8, !alias.scope !109, !noalias !113
  %13 = extractvalue { <4 x float>, i8 } %12, 0
  %14 = zext i32 %3 to i64
  %15 = getelementptr inbounds <4 x float>, <4 x float> addrspace(1)* %2, i64 %14
  store <4 x float> %13, <4 x float> addrspace(1)* %15, align 16, !tbaa !50, !alias.scope !113, !noalias !109
  ret void
}

; Function Attrs: convergent mustprogress nofree nounwind willreturn
define void @volumeRead(%struct._texture_3d_t addrspace(1)* %0, %struct._sampler_t addrspace(2)* nocapture readonly %1, <4 x float> addrspace(1)* nocapture noundef writeonly "air-buffer-no-alias" %2, i32 noundef %3) local_unnamed_addr #3 {
  %5 = and i32 %3, 3
  %6 = insertelement <3 x i32> undef, i32 %5, i64 0
  %7 = lshr i32 %3, 2
  %8 = and i32 %7, 3
  %9 = insertelement <3 x i32> %6, i32 %8, i64 1
  %10 = lshr i32 %3, 4
  %11 = insertelement <3 x i32> %9, i32 %10, i64 2
  %12 = tail call %struct._sampler_t addrspace(2)* @air.get_read_sampler() #9
  %13 = tail call { <4 x float>, i8 } @air.read_texture_3d.v4f32(%struct._texture_3d_t addrspace(1)* nocapture readonly %0, %struct._sampler_t addrspace(2)* %12, <3 x i32> %11, <3 x i32> zeroinitializer, i32 0, i32 0) #10
  %14 = extractvalue { <4 x float>, i8 } %13, 0
  %15 = shl i32 %3, 1
  %16 = zext i32 %15 to i64
  %17 = getelementptr inbounds <4 x float>, <4 x float> addrspace(1)* %2, i64 %16
  store <4 x float> %14, <4 x float> addrspace(1)* %17, align 16, !tbaa !50, !alias.scope !115, !noalias !118
  %18 = tail call <3 x float> @air.convert.f.v3f32.u.v3i32(<3 x i32> %11) #11
  %19 = fadd <3 x float> %18, <float 5.000000e-01, float 5.000000e-01, float 5.000000e-01>
  %20 = fmul <3 x float> %19, <float 2.500000e-01, float 2.500000e-01, float 2.500000e-01>
  %21 = tail call { <4 x float>, i8 } @air.sample_texture_3d.v4f32(%struct._texture_3d_t addrspace(1)* nocapture readonly %0, %struct._sampler_t addrspace(2)* nocapture readonly %1, <3 x float> %20, i1 true, <3 x i32> zeroinitializer, i1 false, float 0.000000e+00, float 0.000000e+00, i32 0) #8, !alias.scope !118, !noalias !115
  %22 = extractvalue { <4 x float>, i8 } %21, 0
  %23 = or i32 %15, 1
  %24 = zext i32 %23 to i64
  %25 = getelementptr inbounds <4 x float>, <4 x float> addrspace(1)* %2, i64 %24
  store <4 x float> %22, <4 x float> addrspace(1)* %25, align 16, !tbaa !50, !alias.scope !115, !noalias !118
  ret void
}

; Function Attrs: mustprogress nofree nosync nounwind readnone willreturn
declare <3 x float> @air.convert.f.v3f32.u.v3i32(<3 x i32>) local_unnamed_addr #4

; Function Attrs: argmemonly convergent mustprogress nofree nounwind readonly willreturn
declare { <4 x float>, i8 } @air.sample_texture_2d.v4f32(%struct._texture_2d_t addrspace(1)* nocapture readonly, %struct._sampler_t addrspace(2)* nocapture readonly, <2 x float>, i1, <2 x i32>, i1, float, float, i32) local_unnamed_addr #5

; Function Attrs: inaccessiblememonly mustprogress nofree nounwind readonly willreturn
declare %struct._sampler_t addrspace(2)* @air.get_read_sampler() local_unnamed_addr #6

; Function Attrs: argmemonly mustprogress nofree nounwind readonly willreturn
declare { <4 x i32>, i8 } @air.read_texture_2d.s.v4i32(%struct._texture_2d_t addrspace(1)* nocapture readonly, %struct._sampler_t addrspace(2)*, <2 x i32>, <2 x i32>, i32, i32) local_unnamed_addr #7

; Function Attrs: argmemonly mustprogress nofree nounwind readonly willreturn
declare { <4 x i32>, i8 } @air.read_texture_2d.u.v4i32(%struct._texture_2d_t addrspace(1)* nocapture readonly, %struct._sampler_t addrspace(2)*, <2 x i32>, <2 x i32>, i32, i32) local_unnamed_addr #7

; Function Attrs: argmemonly convergent mustprogress nofree nounwind readonly willreturn
declare { float, i8 } @air.sample_compare_depth_2d.f32(%struct._depth_2d_t addrspace(1)* nocapture readonly, %struct._sampler_t addrspace(2)* nocapture readonly, i32, <2 x float>, float, i1, <2 x i32>, i1, float, float, i32) local_unnamed_addr #5

; Function Attrs: argmemonly convergent mustprogress nofree nounwind readonly willreturn
declare { <4 x float>, i8 } @air.sample_texture_cube.v4f32(%struct._texture_cube_t addrspace(1)* nocapture readonly, %struct._sampler_t addrspace(2)* nocapture readonly, <3 x float>, i1, float, float, i32) local_unnamed_addr #5

; Function Attrs: argmemonly mustprogress nofree nounwind readonly willreturn
declare { <4 x float>, i8 } @air.read_texture_3d.v4f32(%struct._texture_3d_t addrspace(1)* nocapture readonly, %struct._sampler_t addrspace(2)*, <3 x i32>, <3 x i32>, i32, i32) local_unnamed_addr #7

; Function Attrs: argmemonly convergent mustprogress nofree nounwind readonly willreturn
declare { <4 x float>, i8 } @air.sample_texture_3d.v4f32(%struct._texture_3d_t addrspace(1)* nocapture readonly, %struct._sampler_t addrspace(2)* nocapture readonly, <3 x float>, i1, <3 x i32>, i1, float, float, i32) local_unnamed_addr #5

attributes #0 = { argmemonly convergent mustprogress nofree nounwind willreturn "frame-pointer"="all" "min-legal-vector-width"="128" "no-builtins" "no-trapping-math"="true" "stack-protector-buffer-size"="8" }
attributes #1 = { mustprogress nofree nounwind willreturn "frame-pointer"="all" "min-legal-vector-width"="128" "no-builtins" "no-trapping-math"="true" "stack-protector-buffer-size"="8" }
attributes #2 = { argmemonly convergent mustprogress nofree nounwind willreturn "frame-pointer"="all" "min-legal-vector-width"="64" "no-builtins" "no-trapping-math"="true" "stack-protector-buffer-size"="8" }
attributes #3 = { convergent mustprogress nofree nounwind willreturn "frame-pointer"="all" "min-legal-vector-width"="128" "no-builtins" "no-trapping-math"="true" "stack-protector-buffer-size"="8" }
attributes #4 = { mustprogress nofree nosync nounwind readnone willreturn }
attributes #5 = { argmemonly convergent mustprogress nofree nounwind readonly willreturn }
attributes #6 = { inaccessiblememonly mustprogress nofree nounwind readonly willreturn }
attributes #7 = { argmemonly mustprogress nofree nounwind readonly willreturn }
attributes #8 = { argmemonly convergent nounwind readonly willreturn }
attributes #9 = { inaccessiblememonly nounwind readonly willreturn }
attributes #10 = { argmemonly nounwind readonly willreturn }
attributes #11 = { nounwind readnone willreturn }

!llvm.module.flags = !{!0, !1, !2, !3, !4, !5, !6, !7, !8}
!air.kernel = !{!9, !16, !20, !24, !28, !31, !36, !40}
!air.compile_options = !{!43, !44, !45}
!llvm.ident = !{!46}
!air.version = !{!47}
!air.language_version = !{!48}
!air.source_file_name = !{!49}

!0 = !{i32 2, !"SDK Version", [2 x i32] [i32 26, i32 5]}
!1 = !{i32 1, !"wchar_size", i32 4}
!2 = !{i32 7, !"frame-pointer", i32 2}
!3 = !{i32 7, !"air.max_device_buffers", i32 31}
!4 = !{i32 7, !"air.max_constant_buffers", i32 31}
!5 = !{i32 7, !"air.max_threadgroup_buffers", i32 31}
!6 = !{i32 7, !"air.max_textures", i32 128}
!7 = !{i32 7, !"air.max_read_write_textures", i32 8}
!8 = !{i32 7, !"air.max_samplers", i32 16}
!9 = !{void (%struct._texture_2d_t addrspace(1)*, %struct._sampler_t addrspace(2)*, <4 x float> addrspace(1)*, <2 x float> addrspace(2)*)* @sampleTexel, !10, !11}
!10 = !{}
!11 = !{!12, !13, !14, !15}
!12 = !{i32 0, !"air.texture", !"air.location_index", i32 0, i32 1, !"air.sample", !"air.arg_type_name", !"texture2d<float, sample>", !"air.arg_name", !"t"}
!13 = !{i32 1, !"air.sampler", !"air.location_index", i32 0, i32 1, !"air.arg_type_name", !"sampler", !"air.arg_name", !"s"}
!14 = !{i32 2, !"air.buffer", !"air.location_index", i32 0, i32 1, !"air.read_write", !"air.address_space", i32 1, !"air.arg_type_size", i32 16, !"air.arg_type_align_size", i32 16, !"air.arg_type_name", !"float4", !"air.arg_name", !"out"}
!15 = !{i32 3, !"air.buffer", !"air.buffer_size", i32 8, !"air.location_index", i32 1, i32 1, !"air.read", !"air.address_space", i32 2, !"air.arg_type_size", i32 8, !"air.arg_type_align_size", i32 8, !"air.arg_type_name", !"float2", !"air.arg_name", !"uv"}
!16 = !{void (%struct._texture_2d_t addrspace(1)*, <4 x i32> addrspace(1)*)* @readTexelInt, !10, !17}
!17 = !{!18, !19}
!18 = !{i32 0, !"air.texture", !"air.location_index", i32 0, i32 1, !"air.read", !"air.arg_type_name", !"texture2d<int, read>", !"air.arg_name", !"t"}
!19 = !{i32 1, !"air.buffer", !"air.location_index", i32 0, i32 1, !"air.read_write", !"air.address_space", i32 1, !"air.arg_type_size", i32 16, !"air.arg_type_align_size", i32 16, !"air.arg_type_name", !"int4", !"air.arg_name", !"out"}
!20 = !{void (%struct._texture_2d_t addrspace(1)*, <4 x i32> addrspace(1)*)* @readTexelUint, !10, !21}
!21 = !{!22, !23}
!22 = !{i32 0, !"air.texture", !"air.location_index", i32 0, i32 1, !"air.read", !"air.arg_type_name", !"texture2d<uint, read>", !"air.arg_name", !"t"}
!23 = !{i32 1, !"air.buffer", !"air.location_index", i32 0, i32 1, !"air.read_write", !"air.address_space", i32 1, !"air.arg_type_size", i32 16, !"air.arg_type_align_size", i32 16, !"air.arg_type_name", !"uint4", !"air.arg_name", !"out"}
!24 = !{void (%struct._texture_2d_t addrspace(1)*, %struct._sampler_t addrspace(2)*, <4 x float> addrspace(1)*, <2 x float> addrspace(2)*, i32)* @samplerModes, !10, !25}
!25 = !{!12, !13, !14, !26, !27}
!26 = !{i32 3, !"air.buffer", !"air.location_index", i32 1, i32 1, !"air.read", !"air.address_space", i32 2, !"air.arg_type_size", i32 8, !"air.arg_type_align_size", i32 8, !"air.arg_type_name", !"float2", !"air.arg_name", !"uv"}
!27 = !{i32 4, !"air.thread_position_in_grid", !"air.arg_type_name", !"uint", !"air.arg_name", !"i"}
!28 = !{void (%struct._texture_2d_t addrspace(1)*, %struct._sampler_t addrspace(2)*, <4 x float> addrspace(1)*, float addrspace(2)*)* @sampleLevel, !10, !29}
!29 = !{!12, !13, !14, !30}
!30 = !{i32 3, !"air.buffer", !"air.buffer_size", i32 4, !"air.location_index", i32 1, i32 1, !"air.read", !"air.address_space", i32 2, !"air.arg_type_size", i32 4, !"air.arg_type_align_size", i32 4, !"air.arg_type_name", !"float", !"air.arg_name", !"lod"}
!31 = !{void (%struct._depth_2d_t addrspace(1)*, %struct._sampler_t addrspace(2)*, float addrspace(1)*, float addrspace(2)*, i32)* @sampleCompare, !10, !32}
!32 = !{!33, !13, !34, !35, !27}
!33 = !{i32 0, !"air.texture", !"air.location_index", i32 0, i32 1, !"air.sample", !"air.arg_type_name", !"depth2d<float, sample>", !"air.arg_name", !"t"}
!34 = !{i32 2, !"air.buffer", !"air.location_index", i32 0, i32 1, !"air.read_write", !"air.address_space", i32 1, !"air.arg_type_size", i32 4, !"air.arg_type_align_size", i32 4, !"air.arg_type_name", !"float", !"air.arg_name", !"out"}
!35 = !{i32 3, !"air.buffer", !"air.location_index", i32 1, i32 1, !"air.read", !"air.address_space", i32 2, !"air.arg_type_size", i32 4, !"air.arg_type_align_size", i32 4, !"air.arg_type_name", !"float", !"air.arg_name", !"ref"}
!36 = !{void (%struct._texture_cube_t addrspace(1)*, %struct._sampler_t addrspace(2)*, <4 x float> addrspace(1)*, i32)* @cubeSample, !10, !37}
!37 = !{!38, !13, !14, !39}
!38 = !{i32 0, !"air.texture", !"air.location_index", i32 0, i32 1, !"air.sample", !"air.arg_type_name", !"texturecube<float, sample>", !"air.arg_name", !"t"}
!39 = !{i32 3, !"air.thread_position_in_grid", !"air.arg_type_name", !"uint", !"air.arg_name", !"i"}
!40 = !{void (%struct._texture_3d_t addrspace(1)*, %struct._sampler_t addrspace(2)*, <4 x float> addrspace(1)*, i32)* @volumeRead, !10, !41}
!41 = !{!42, !13, !14, !39}
!42 = !{i32 0, !"air.texture", !"air.location_index", i32 0, i32 1, !"air.sample", !"air.arg_type_name", !"texture3d<float, sample>", !"air.arg_name", !"t"}
!43 = !{!"air.compile.denorms_disable"}
!44 = !{!"air.compile.fast_math_disable"}
!45 = !{!"air.compile.framebuffer_fetch_enable"}
!46 = !{!"Apple metal version 32023.883 (metalfe-32023.883)"}
!47 = !{i32 2, i32 8, i32 0}
!48 = !{!"Metal", i32 3, i32 2, i32 0}
!49 = !{!"/Users/ike/Downloads/air-corpus-r3/src/metaltest/textures2.metal"}
!50 = !{!51, !51, i64 0}
!51 = !{!"omnipotent char", !52, i64 0}
!52 = !{!"Simple C++ TBAA"}
!53 = !{!54}
!54 = distinct !{!54, !55, !"air-alias-scope-arg(3)"}
!55 = distinct !{!55, !"air-alias-scopes(sampleTexel)"}
!56 = !{!57, !58, !59}
!57 = distinct !{!57, !55, !"air-alias-scope-textures"}
!58 = distinct !{!58, !55, !"air-alias-scope-samplers"}
!59 = distinct !{!59, !55, !"air-alias-scope-arg(2)"}
!60 = !{!57, !58}
!61 = !{!59, !54}
!62 = !{!59}
!63 = !{!57, !58, !54}
!64 = !{!65}
!65 = distinct !{!65, !66, !"air-alias-scope-arg(1)"}
!66 = distinct !{!66, !"air-alias-scopes(readTexelInt)"}
!67 = !{!68}
!68 = distinct !{!68, !66, !"air-alias-scope-textures"}
!69 = !{!70}
!70 = distinct !{!70, !71, !"air-alias-scope-arg(1)"}
!71 = distinct !{!71, !"air-alias-scopes(readTexelUint)"}
!72 = !{!73}
!73 = distinct !{!73, !71, !"air-alias-scope-textures"}
!74 = !{!75}
!75 = distinct !{!75, !76, !"air-alias-scope-arg(3)"}
!76 = distinct !{!76, !"air-alias-scopes(samplerModes)"}
!77 = !{!78, !79, !80}
!78 = distinct !{!78, !76, !"air-alias-scope-textures"}
!79 = distinct !{!79, !76, !"air-alias-scope-samplers"}
!80 = distinct !{!80, !76, !"air-alias-scope-arg(2)"}
!81 = !{!78, !79}
!82 = !{!80, !75}
!83 = !{!80}
!84 = !{!78, !79, !75}
!85 = !{!86, !86, i64 0}
!86 = !{!"float", !51, i64 0}
!87 = !{!88}
!88 = distinct !{!88, !89, !"air-alias-scope-arg(3)"}
!89 = distinct !{!89, !"air-alias-scopes(sampleLevel)"}
!90 = !{!91, !92, !93}
!91 = distinct !{!91, !89, !"air-alias-scope-textures"}
!92 = distinct !{!92, !89, !"air-alias-scope-samplers"}
!93 = distinct !{!93, !89, !"air-alias-scope-arg(2)"}
!94 = !{!91, !92}
!95 = !{!93, !88}
!96 = !{!93}
!97 = !{!91, !92, !88}
!98 = !{!99}
!99 = distinct !{!99, !100, !"air-alias-scope-arg(3)"}
!100 = distinct !{!100, !"air-alias-scopes(sampleCompare)"}
!101 = !{!102, !103, !104}
!102 = distinct !{!102, !100, !"air-alias-scope-textures"}
!103 = distinct !{!103, !100, !"air-alias-scope-samplers"}
!104 = distinct !{!104, !100, !"air-alias-scope-arg(2)"}
!105 = !{!102, !103}
!106 = !{!104, !99}
!107 = !{!104}
!108 = !{!102, !103, !99}
!109 = !{!110, !112}
!110 = distinct !{!110, !111, !"air-alias-scope-textures"}
!111 = distinct !{!111, !"air-alias-scopes(cubeSample)"}
!112 = distinct !{!112, !111, !"air-alias-scope-samplers"}
!113 = !{!114}
!114 = distinct !{!114, !111, !"air-alias-scope-arg(2)"}
!115 = !{!116}
!116 = distinct !{!116, !117, !"air-alias-scope-arg(2)"}
!117 = distinct !{!117, !"air-alias-scopes(volumeRead)"}
!118 = !{!119, !120}
!119 = distinct !{!119, !117, !"air-alias-scope-textures"}
!120 = distinct !{!120, !117, !"air-alias-scope-samplers"}
