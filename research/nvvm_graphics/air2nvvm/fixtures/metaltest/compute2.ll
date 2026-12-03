; ModuleID = 'src/metaltest/compute2.metal'
source_filename = "src/metaltest/compute2.metal"
target datalayout = "e-p:64:64:64-i1:8:8-i8:8:8-i16:16:16-i32:32:32-i64:64:64-f32:32:32-f64:64:64-v16:16:16-v24:32:32-v32:32:32-v48:64:64-v64:64:64-v96:128:128-v128:128:128-v192:256:256-v256:256:256-v512:512:512-v1024:1024:1024-n8:16:32"
target triple = "air64_v28-apple-macosx26.0.0"

%"struct.metal::_atomic" = type { i32 }
%struct._texture_buffer_1d_t = type opaque
%struct._sampler_t = type opaque

; Function Attrs: argmemonly mustprogress nofree nosync nounwind willreturn writeonly
define void @dispatchShape(i32 addrspace(1)* nocapture noundef writeonly "air-buffer-no-alias" %0, <3 x i32> addrspace(2)* nocapture noundef readonly align 16 dereferenceable(16) "air-buffer-no-alias" %1, <3 x i32> noundef %2, <3 x i32> noundef %3, <3 x i32> noundef %4, <3 x i32> noundef %5, i32 noundef %6, <3 x i32> noundef %7) local_unnamed_addr #0 {
  %9 = load <3 x i32>, <3 x i32> addrspace(2)* %1, align 16, !tbaa !63, !alias.scope !66, !noalias !69
  %10 = icmp ule <3 x i32> %9, %2
  %11 = tail call i1 @air.any.v3i1(<3 x i1> %10) #14
  br i1 %11, label %52, label %12

12:                                               ; preds = %8
  %13 = extractelement <3 x i32> %2, i64 2
  %14 = extractelement <3 x i32> %9, i64 1
  %15 = mul i32 %14, %13
  %16 = extractelement <3 x i32> %2, i64 1
  %17 = add i32 %15, %16
  %18 = extractelement <3 x i32> %9, i64 0
  %19 = mul i32 %17, %18
  %20 = extractelement <3 x i32> %2, i64 0
  %21 = add i32 %19, %20
  %22 = shl i32 %21, 4
  %23 = zext i32 %22 to i64
  %24 = getelementptr inbounds i32, i32 addrspace(1)* %0, i64 %23
  store i32 %20, i32 addrspace(1)* %24, align 4, !tbaa !71, !alias.scope !69, !noalias !66
  %25 = getelementptr inbounds i32, i32 addrspace(1)* %24, i64 1
  store i32 %16, i32 addrspace(1)* %25, align 4, !tbaa !71, !alias.scope !69, !noalias !66
  %26 = getelementptr inbounds i32, i32 addrspace(1)* %24, i64 2
  store i32 %13, i32 addrspace(1)* %26, align 4, !tbaa !71, !alias.scope !69, !noalias !66
  %27 = extractelement <3 x i32> %3, i64 0
  %28 = getelementptr inbounds i32, i32 addrspace(1)* %24, i64 3
  store i32 %27, i32 addrspace(1)* %28, align 4, !tbaa !71, !alias.scope !69, !noalias !66
  %29 = extractelement <3 x i32> %3, i64 1
  %30 = getelementptr inbounds i32, i32 addrspace(1)* %24, i64 4
  store i32 %29, i32 addrspace(1)* %30, align 4, !tbaa !71, !alias.scope !69, !noalias !66
  %31 = extractelement <3 x i32> %3, i64 2
  %32 = getelementptr inbounds i32, i32 addrspace(1)* %24, i64 5
  store i32 %31, i32 addrspace(1)* %32, align 4, !tbaa !71, !alias.scope !69, !noalias !66
  %33 = extractelement <3 x i32> %4, i64 0
  %34 = getelementptr inbounds i32, i32 addrspace(1)* %24, i64 6
  store i32 %33, i32 addrspace(1)* %34, align 4, !tbaa !71, !alias.scope !69, !noalias !66
  %35 = extractelement <3 x i32> %4, i64 1
  %36 = getelementptr inbounds i32, i32 addrspace(1)* %24, i64 7
  store i32 %35, i32 addrspace(1)* %36, align 4, !tbaa !71, !alias.scope !69, !noalias !66
  %37 = extractelement <3 x i32> %4, i64 2
  %38 = getelementptr inbounds i32, i32 addrspace(1)* %24, i64 8
  store i32 %37, i32 addrspace(1)* %38, align 4, !tbaa !71, !alias.scope !69, !noalias !66
  %39 = extractelement <3 x i32> %5, i64 0
  %40 = getelementptr inbounds i32, i32 addrspace(1)* %24, i64 9
  store i32 %39, i32 addrspace(1)* %40, align 4, !tbaa !71, !alias.scope !69, !noalias !66
  %41 = extractelement <3 x i32> %5, i64 1
  %42 = getelementptr inbounds i32, i32 addrspace(1)* %24, i64 10
  store i32 %41, i32 addrspace(1)* %42, align 4, !tbaa !71, !alias.scope !69, !noalias !66
  %43 = extractelement <3 x i32> %5, i64 2
  %44 = getelementptr inbounds i32, i32 addrspace(1)* %24, i64 11
  store i32 %43, i32 addrspace(1)* %44, align 4, !tbaa !71, !alias.scope !69, !noalias !66
  %45 = getelementptr inbounds i32, i32 addrspace(1)* %24, i64 12
  store i32 %6, i32 addrspace(1)* %45, align 4, !tbaa !71, !alias.scope !69, !noalias !66
  %46 = extractelement <3 x i32> %7, i64 0
  %47 = getelementptr inbounds i32, i32 addrspace(1)* %24, i64 13
  store i32 %46, i32 addrspace(1)* %47, align 4, !tbaa !71, !alias.scope !69, !noalias !66
  %48 = extractelement <3 x i32> %7, i64 1
  %49 = getelementptr inbounds i32, i32 addrspace(1)* %24, i64 14
  store i32 %48, i32 addrspace(1)* %49, align 4, !tbaa !71, !alias.scope !69, !noalias !66
  %50 = extractelement <3 x i32> %7, i64 2
  %51 = getelementptr inbounds i32, i32 addrspace(1)* %24, i64 15
  store i32 %50, i32 addrspace(1)* %51, align 4, !tbaa !71, !alias.scope !69, !noalias !66
  br label %52

52:                                               ; preds = %8, %12
  ret void
}

; Function Attrs: argmemonly mustprogress nofree norecurse nosync nounwind willreturn writeonly
define void @bigGrid(i32 addrspace(1)* nocapture noundef writeonly "air-buffer-no-alias" %0, <3 x i32> noundef %1, i32 noundef %2) local_unnamed_addr #1 {
  %4 = icmp eq i32 %2, 0
  br i1 %4, label %5, label %13

5:                                                ; preds = %3
  %6 = extractelement <3 x i32> %1, i64 1
  %7 = shl i32 %6, 1
  %8 = extractelement <3 x i32> %1, i64 0
  %9 = add i32 %7, %8
  %10 = zext i32 %9 to i64
  %11 = getelementptr inbounds i32, i32 addrspace(1)* %0, i64 %10
  %12 = add i32 %9, 1
  store i32 %12, i32 addrspace(1)* %11, align 4, !tbaa !71, !alias.scope !73
  br label %13

13:                                               ; preds = %5, %3
  ret void
}

; Function Attrs: argmemonly mustprogress nofree norecurse nosync nounwind willreturn writeonly
define void @makeDispatchArgs(i32 addrspace(1)* nocapture noundef writeonly "air-buffer-no-alias" %0, i32 noundef %1) local_unnamed_addr #2 {
  %3 = icmp eq i32 %1, 0
  br i1 %3, label %4, label %7

4:                                                ; preds = %2
  %5 = getelementptr inbounds i32, i32 addrspace(1)* %0, i64 2
  %6 = getelementptr inbounds i32, i32 addrspace(1)* %0, i64 1
  store i32 5, i32 addrspace(1)* %0, align 4, !tbaa !71, !alias.scope !76
  store i32 3, i32 addrspace(1)* %6, align 4, !tbaa !71, !alias.scope !76
  store i32 2, i32 addrspace(1)* %5, align 4, !tbaa !71, !alias.scope !76
  br label %7

7:                                                ; preds = %4, %2
  ret void
}

; Function Attrs: mustprogress nounwind willreturn
define void @indirectTarget(%"struct.metal::_atomic" addrspace(1)* nocapture noundef "air-buffer-no-alias" %0, <3 x i32> noundef %1, <3 x i32> noundef %2) local_unnamed_addr #3 {
  %4 = getelementptr inbounds %"struct.metal::_atomic", %"struct.metal::_atomic" addrspace(1)* %0, i64 0, i32 0
  %5 = tail call i32 @air.atomic.global.add.u.i32(i32 addrspace(1)* nocapture %4, i32 1, i32 0, i32 2, i1 true) #15
  %6 = icmp eq <3 x i32> %1, zeroinitializer
  %7 = tail call i1 @air.all.v3i1(<3 x i1> %6) #14
  br i1 %7, label %8, label %17

8:                                                ; preds = %3
  %9 = extractelement <3 x i32> %2, i64 0
  %10 = mul i32 %9, 10000
  %11 = extractelement <3 x i32> %2, i64 1
  %12 = mul i32 %11, 100
  %13 = extractelement <3 x i32> %2, i64 2
  %14 = add i32 %12, %13
  %15 = add i32 %14, %10
  %16 = getelementptr inbounds %"struct.metal::_atomic", %"struct.metal::_atomic" addrspace(1)* %0, i64 1, i32 0
  tail call void @air.atomic.global.store.i32(i32 addrspace(1)* nocapture %16, i32 %15, i32 0, i32 2, i1 true) #15
  br label %17

17:                                               ; preds = %8, %3
  ret void
}

; Function Attrs: argmemonly mustprogress nofree norecurse nosync nounwind willreturn writeonly
define void @hazardWrite(i32 addrspace(1)* nocapture noundef writeonly "air-buffer-no-alias" %0, i32 addrspace(2)* nocapture noundef readonly align 4 dereferenceable(4) "air-buffer-no-alias" %1, i32 noundef %2) local_unnamed_addr #2 {
  %4 = load i32, i32 addrspace(2)* %1, align 4, !tbaa !71, !alias.scope !79, !noalias !82
  %5 = mul i32 %4, %2
  %6 = add i32 %5, 1
  %7 = zext i32 %2 to i64
  %8 = getelementptr inbounds i32, i32 addrspace(1)* %0, i64 %7
  store i32 %6, i32 addrspace(1)* %8, align 4, !tbaa !71, !alias.scope !82, !noalias !79
  ret void
}

; Function Attrs: argmemonly mustprogress nofree norecurse nosync nounwind willreturn
define void @hazardRead(i32 addrspace(1)* nocapture noundef readonly "air-buffer-no-alias" %0, i32 addrspace(1)* nocapture noundef writeonly "air-buffer-no-alias" %1, i32 addrspace(2)* nocapture noundef readonly align 4 dereferenceable(4) "air-buffer-no-alias" %2, i32 noundef %3) local_unnamed_addr #4 {
  %5 = mul i32 %3, 7919
  %6 = load i32, i32 addrspace(2)* %2, align 4, !tbaa !71, !alias.scope !84, !noalias !87
  %7 = urem i32 %5, %6
  %8 = zext i32 %7 to i64
  %9 = getelementptr inbounds i32, i32 addrspace(1)* %0, i64 %8
  %10 = load i32, i32 addrspace(1)* %9, align 4, !tbaa !71, !alias.scope !90, !noalias !91
  %11 = xor i32 %3, -1
  %12 = add i32 %6, %11
  %13 = zext i32 %12 to i64
  %14 = getelementptr inbounds i32, i32 addrspace(1)* %0, i64 %13
  %15 = load i32, i32 addrspace(1)* %14, align 4, !tbaa !71, !alias.scope !90, !noalias !91
  %16 = add i32 %15, %10
  %17 = zext i32 %3 to i64
  %18 = getelementptr inbounds i32, i32 addrspace(1)* %1, i64 %17
  store i32 %16, i32 addrspace(1)* %18, align 4, !tbaa !71, !alias.scope !92, !noalias !93
  ret void
}

; Function Attrs: mustprogress nounwind willreturn
define void @texBufferWrite(%struct._texture_buffer_1d_t addrspace(1)* %0, i32 noundef %1) local_unnamed_addr #5 {
  %3 = tail call float @air.convert.f.f32.u.i32(i32 %1) #14
  %4 = fmul float %3, 2.000000e+00
  %5 = fmul float %3, 3.000000e+00
  %6 = insertelement <4 x float> <float poison, float poison, float poison, float 1.000000e+00>, float %3, i64 0
  %7 = insertelement <4 x float> %6, float %4, i64 1
  %8 = insertelement <4 x float> %7, float %5, i64 2
  tail call void @air.write_texture_buffer_1d.v4f32(%struct._texture_buffer_1d_t addrspace(1)* nocapture %0, i32 %1, <4 x float> %8, i32 2) #16, !alias.scope !94
  ret void
}

; Function Attrs: mustprogress nofree nosync nounwind readnone willreturn
declare float @air.convert.f.f32.u.i32(i32) local_unnamed_addr #6

; Function Attrs: mustprogress nofree nounwind willreturn
define void @texBufferRead(%struct._texture_buffer_1d_t addrspace(1)* nocapture readonly %0, <4 x float> addrspace(1)* nocapture noundef writeonly "air-buffer-no-alias" %1, i32 noundef %2) local_unnamed_addr #7 {
  %4 = tail call %struct._sampler_t addrspace(2)* @air.get_read_sampler() #17
  %5 = tail call { <4 x float>, i8 } @air.read_texture_buffer_1d.v4f32(%struct._texture_buffer_1d_t addrspace(1)* nocapture readonly %0, %struct._sampler_t addrspace(2)* %4, i32 %2, i32 1) #18
  %6 = extractvalue { <4 x float>, i8 } %5, 0
  %7 = fadd <4 x float> %6, <float 5.000000e-01, float 5.000000e-01, float 5.000000e-01, float 5.000000e-01>
  %8 = zext i32 %2 to i64
  %9 = getelementptr inbounds <4 x float>, <4 x float> addrspace(1)* %1, i64 %8
  store <4 x float> %7, <4 x float> addrspace(1)* %9, align 16, !tbaa !63, !alias.scope !97, !noalias !100
  ret void
}

; Function Attrs: argmemonly mustprogress nofree nosync nounwind willreturn
define void @packedReads([3 x float] addrspace(1)* nocapture noundef readonly "air-buffer-no-alias" %0, <2 x i16> addrspace(1)* nocapture noundef readonly "air-buffer-no-alias" %1, float addrspace(1)* nocapture noundef writeonly "air-buffer-no-alias" %2, i32 noundef %3) local_unnamed_addr #8 {
  %5 = zext i32 %3 to i64
  %6 = getelementptr inbounds [3 x float], [3 x float] addrspace(1)* %0, i64 %5, i64 0
  %7 = load float, float addrspace(1)* %6, align 4, !alias.scope !102, !noalias !105
  %8 = getelementptr inbounds [3 x float], [3 x float] addrspace(1)* %0, i64 %5, i64 1
  %9 = load float, float addrspace(1)* %8, align 4, !alias.scope !102, !noalias !105
  %10 = getelementptr inbounds [3 x float], [3 x float] addrspace(1)* %0, i64 %5, i64 2
  %11 = load float, float addrspace(1)* %10, align 4, !alias.scope !102, !noalias !105
  %12 = tail call float @llvm.fmuladd.f32(float %9, float 2.000000e+00, float %7)
  %13 = tail call float @llvm.fmuladd.f32(float %11, float 4.000000e+00, float %12)
  %14 = getelementptr inbounds <2 x i16>, <2 x i16> addrspace(1)* %1, i64 %5
  %15 = load <2 x i16>, <2 x i16> addrspace(1)* %14, align 4, !alias.scope !108, !noalias !109
  %16 = extractelement <2 x i16> %15, i64 0
  %17 = tail call float @air.convert.f.f32.u.i16(i16 %16) #14
  %18 = fadd float %13, %17
  %19 = extractelement <2 x i16> %15, i64 1
  %20 = tail call float @air.convert.f.f32.u.i16(i16 %19) #14
  %21 = tail call float @llvm.fmuladd.f32(float %20, float 5.000000e-01, float %18)
  %22 = getelementptr inbounds float, float addrspace(1)* %2, i64 %5
  store float %21, float addrspace(1)* %22, align 4, !tbaa !110, !alias.scope !112, !noalias !113
  ret void
}

; Function Attrs: mustprogress nocallback nofree nosync nounwind readnone speculatable willreturn
declare float @llvm.fmuladd.f32(float, float, float) #9

; Function Attrs: mustprogress nofree nosync nounwind readnone willreturn
declare float @air.convert.f.f32.u.i16(i16) local_unnamed_addr #6

; Function Attrs: argmemonly mustprogress nofree norecurse nosync nounwind willreturn
define void @incr(i32 addrspace(1)* nocapture noundef "air-buffer-no-alias" %0, i32 noundef %1) local_unnamed_addr #4 {
  %3 = zext i32 %1 to i64
  %4 = getelementptr inbounds i32, i32 addrspace(1)* %0, i64 %3
  %5 = load i32, i32 addrspace(1)* %4, align 4, !tbaa !71, !alias.scope !114
  %6 = shl i32 %5, 1
  %7 = or i32 %6, 1
  store i32 %7, i32 addrspace(1)* %4, align 4, !tbaa !71, !alias.scope !114
  ret void
}

; Function Attrs: mustprogress nofree nosync nounwind readnone willreturn
declare i1 @air.any.v3i1(<3 x i1>) local_unnamed_addr #6

; Function Attrs: mustprogress nofree nosync nounwind readnone willreturn
declare i1 @air.all.v3i1(<3 x i1>) local_unnamed_addr #6

; Function Attrs: mustprogress nounwind willreturn
declare i32 @air.atomic.global.add.u.i32(i32 addrspace(1)* nocapture, i32, i32, i32, i1) local_unnamed_addr #10

; Function Attrs: mustprogress nounwind willreturn
declare void @air.atomic.global.store.i32(i32 addrspace(1)* nocapture, i32, i32, i32, i1) local_unnamed_addr #10

; Function Attrs: argmemonly mustprogress nounwind willreturn
declare void @air.write_texture_buffer_1d.v4f32(%struct._texture_buffer_1d_t addrspace(1)* nocapture, i32, <4 x float>, i32) local_unnamed_addr #11

; Function Attrs: inaccessiblememonly mustprogress nofree nounwind readonly willreturn
declare %struct._sampler_t addrspace(2)* @air.get_read_sampler() local_unnamed_addr #12

; Function Attrs: argmemonly mustprogress nofree nounwind readonly willreturn
declare { <4 x float>, i8 } @air.read_texture_buffer_1d.v4f32(%struct._texture_buffer_1d_t addrspace(1)* nocapture readonly, %struct._sampler_t addrspace(2)*, i32, i32) local_unnamed_addr #13

attributes #0 = { argmemonly mustprogress nofree nosync nounwind willreturn writeonly "frame-pointer"="all" "min-legal-vector-width"="96" "no-builtins" "no-trapping-math"="true" "stack-protector-buffer-size"="8" }
attributes #1 = { argmemonly mustprogress nofree norecurse nosync nounwind willreturn writeonly "frame-pointer"="all" "min-legal-vector-width"="96" "no-builtins" "no-trapping-math"="true" "stack-protector-buffer-size"="8" }
attributes #2 = { argmemonly mustprogress nofree norecurse nosync nounwind willreturn writeonly "frame-pointer"="all" "min-legal-vector-width"="0" "no-builtins" "no-trapping-math"="true" "stack-protector-buffer-size"="8" }
attributes #3 = { mustprogress nounwind willreturn "frame-pointer"="all" "min-legal-vector-width"="96" "no-builtins" "no-trapping-math"="true" "stack-protector-buffer-size"="8" }
attributes #4 = { argmemonly mustprogress nofree norecurse nosync nounwind willreturn "frame-pointer"="all" "min-legal-vector-width"="0" "no-builtins" "no-trapping-math"="true" "stack-protector-buffer-size"="8" }
attributes #5 = { mustprogress nounwind willreturn "frame-pointer"="all" "min-legal-vector-width"="128" "no-builtins" "no-trapping-math"="true" "stack-protector-buffer-size"="8" }
attributes #6 = { mustprogress nofree nosync nounwind readnone willreturn }
attributes #7 = { mustprogress nofree nounwind willreturn "frame-pointer"="all" "min-legal-vector-width"="128" "no-builtins" "no-trapping-math"="true" "stack-protector-buffer-size"="8" }
attributes #8 = { argmemonly mustprogress nofree nosync nounwind willreturn "frame-pointer"="all" "min-legal-vector-width"="0" "no-builtins" "no-trapping-math"="true" "stack-protector-buffer-size"="8" }
attributes #9 = { mustprogress nocallback nofree nosync nounwind readnone speculatable willreturn }
attributes #10 = { mustprogress nounwind willreturn }
attributes #11 = { argmemonly mustprogress nounwind willreturn }
attributes #12 = { inaccessiblememonly mustprogress nofree nounwind readonly willreturn }
attributes #13 = { argmemonly mustprogress nofree nounwind readonly willreturn }
attributes #14 = { nounwind readnone willreturn }
attributes #15 = { nounwind willreturn }
attributes #16 = { argmemonly nounwind willreturn }
attributes #17 = { inaccessiblememonly nounwind readonly willreturn }
attributes #18 = { argmemonly nounwind readonly willreturn }

!llvm.module.flags = !{!0, !1, !2, !3, !4, !5, !6, !7, !8}
!air.kernel = !{!9, !20, !24, !28, !33, !37, !43, !46, !50, !55}
!air.compile_options = !{!56, !57, !58}
!llvm.ident = !{!59}
!air.version = !{!60}
!air.language_version = !{!61}
!air.source_file_name = !{!62}

!0 = !{i32 2, !"SDK Version", [2 x i32] [i32 26, i32 5]}
!1 = !{i32 1, !"wchar_size", i32 4}
!2 = !{i32 7, !"frame-pointer", i32 2}
!3 = !{i32 7, !"air.max_device_buffers", i32 31}
!4 = !{i32 7, !"air.max_constant_buffers", i32 31}
!5 = !{i32 7, !"air.max_threadgroup_buffers", i32 31}
!6 = !{i32 7, !"air.max_textures", i32 128}
!7 = !{i32 7, !"air.max_read_write_textures", i32 8}
!8 = !{i32 7, !"air.max_samplers", i32 16}
!9 = !{void (i32 addrspace(1)*, <3 x i32> addrspace(2)*, <3 x i32>, <3 x i32>, <3 x i32>, <3 x i32>, i32, <3 x i32>)* @dispatchShape, !10, !11}
!10 = !{}
!11 = !{!12, !13, !14, !15, !16, !17, !18, !19}
!12 = !{i32 0, !"air.buffer", !"air.location_index", i32 0, i32 1, !"air.read_write", !"air.address_space", i32 1, !"air.arg_type_size", i32 4, !"air.arg_type_align_size", i32 4, !"air.arg_type_name", !"uint", !"air.arg_name", !"out"}
!13 = !{i32 1, !"air.buffer", !"air.buffer_size", i32 16, !"air.location_index", i32 1, i32 1, !"air.read", !"air.address_space", i32 2, !"air.arg_type_size", i32 16, !"air.arg_type_align_size", i32 16, !"air.arg_type_name", !"uint3", !"air.arg_name", !"grid"}
!14 = !{i32 2, !"air.thread_position_in_grid", !"air.arg_type_name", !"uint3", !"air.arg_name", !"g"}
!15 = !{i32 3, !"air.threadgroup_position_in_grid", !"air.arg_type_name", !"uint3", !"air.arg_name", !"tg"}
!16 = !{i32 4, !"air.thread_position_in_threadgroup", !"air.arg_type_name", !"uint3", !"air.arg_name", !"l"}
!17 = !{i32 5, !"air.threads_per_threadgroup", !"air.arg_type_name", !"uint3", !"air.arg_name", !"ntg"}
!18 = !{i32 6, !"air.thread_index_in_threadgroup", !"air.arg_type_name", !"uint", !"air.arg_name", !"li"}
!19 = !{i32 7, !"air.threadgroups_per_grid", !"air.arg_type_name", !"uint3", !"air.arg_name", !"ngroups"}
!20 = !{void (i32 addrspace(1)*, <3 x i32>, i32)* @bigGrid, !10, !21}
!21 = !{!12, !22, !23}
!22 = !{i32 1, !"air.threadgroup_position_in_grid", !"air.arg_type_name", !"uint3", !"air.arg_name", !"tg"}
!23 = !{i32 2, !"air.thread_index_in_threadgroup", !"air.arg_type_name", !"uint", !"air.arg_name", !"l"}
!24 = !{void (i32 addrspace(1)*, i32)* @makeDispatchArgs, !10, !25}
!25 = !{!26, !27}
!26 = !{i32 0, !"air.buffer", !"air.location_index", i32 0, i32 1, !"air.read_write", !"air.address_space", i32 1, !"air.arg_type_size", i32 4, !"air.arg_type_align_size", i32 4, !"air.arg_type_name", !"uint", !"air.arg_name", !"a"}
!27 = !{i32 1, !"air.thread_position_in_grid", !"air.arg_type_name", !"uint", !"air.arg_name", !"i"}
!28 = !{void (%"struct.metal::_atomic" addrspace(1)*, <3 x i32>, <3 x i32>)* @indirectTarget, !10, !29}
!29 = !{!30, !22, !32}
!30 = !{i32 0, !"air.buffer", !"air.location_index", i32 0, i32 1, !"air.read_write", !"air.address_space", i32 1, !"air.struct_type_info", !31, !"air.arg_type_size", i32 4, !"air.arg_type_align_size", i32 4, !"air.arg_type_name", !"metal::_atomic", !"air.arg_name", !"c"}
!31 = !{i32 0, i32 4, i32 0, !"uint", !"__s"}
!32 = !{i32 2, !"air.threadgroups_per_grid", !"air.arg_type_name", !"uint3", !"air.arg_name", !"n"}
!33 = !{void (i32 addrspace(1)*, i32 addrspace(2)*, i32)* @hazardWrite, !10, !34}
!34 = !{!26, !35, !36}
!35 = !{i32 1, !"air.buffer", !"air.buffer_size", i32 4, !"air.location_index", i32 1, i32 1, !"air.read", !"air.address_space", i32 2, !"air.arg_type_size", i32 4, !"air.arg_type_align_size", i32 4, !"air.arg_type_name", !"uint", !"air.arg_name", !"k"}
!36 = !{i32 2, !"air.thread_position_in_grid", !"air.arg_type_name", !"uint", !"air.arg_name", !"i"}
!37 = !{void (i32 addrspace(1)*, i32 addrspace(1)*, i32 addrspace(2)*, i32)* @hazardRead, !10, !38}
!38 = !{!39, !40, !41, !42}
!39 = !{i32 0, !"air.buffer", !"air.location_index", i32 0, i32 1, !"air.read", !"air.address_space", i32 1, !"air.arg_type_size", i32 4, !"air.arg_type_align_size", i32 4, !"air.arg_type_name", !"uint", !"air.arg_name", !"a"}
!40 = !{i32 1, !"air.buffer", !"air.location_index", i32 1, i32 1, !"air.read_write", !"air.address_space", i32 1, !"air.arg_type_size", i32 4, !"air.arg_type_align_size", i32 4, !"air.arg_type_name", !"uint", !"air.arg_name", !"b"}
!41 = !{i32 2, !"air.buffer", !"air.buffer_size", i32 4, !"air.location_index", i32 2, i32 1, !"air.read", !"air.address_space", i32 2, !"air.arg_type_size", i32 4, !"air.arg_type_align_size", i32 4, !"air.arg_type_name", !"uint", !"air.arg_name", !"n"}
!42 = !{i32 3, !"air.thread_position_in_grid", !"air.arg_type_name", !"uint", !"air.arg_name", !"i"}
!43 = !{void (%struct._texture_buffer_1d_t addrspace(1)*, i32)* @texBufferWrite, !10, !44}
!44 = !{!45, !27}
!45 = !{i32 0, !"air.texture", !"air.location_index", i32 0, i32 1, !"air.write", !"air.arg_type_name", !"texture_buffer<float, write>", !"air.arg_name", !"t"}
!46 = !{void (%struct._texture_buffer_1d_t addrspace(1)*, <4 x float> addrspace(1)*, i32)* @texBufferRead, !10, !47}
!47 = !{!48, !49, !36}
!48 = !{i32 0, !"air.texture", !"air.location_index", i32 0, i32 1, !"air.read", !"air.arg_type_name", !"texture_buffer<float, read>", !"air.arg_name", !"t"}
!49 = !{i32 1, !"air.buffer", !"air.location_index", i32 0, i32 1, !"air.read_write", !"air.address_space", i32 1, !"air.arg_type_size", i32 16, !"air.arg_type_align_size", i32 16, !"air.arg_type_name", !"float4", !"air.arg_name", !"out"}
!50 = !{void ([3 x float] addrspace(1)*, <2 x i16> addrspace(1)*, float addrspace(1)*, i32)* @packedReads, !10, !51}
!51 = !{!52, !53, !54, !42}
!52 = !{i32 0, !"air.buffer", !"air.location_index", i32 0, i32 1, !"air.read", !"air.address_space", i32 1, !"air.arg_type_size", i32 12, !"air.arg_type_align_size", i32 4, !"air.arg_type_name", !"packed_float3", !"air.arg_name", !"p"}
!53 = !{i32 1, !"air.buffer", !"air.location_index", i32 1, i32 1, !"air.read", !"air.address_space", i32 1, !"air.arg_type_size", i32 4, !"air.arg_type_align_size", i32 4, !"air.arg_type_name", !"ushort2", !"air.arg_name", !"s"}
!54 = !{i32 2, !"air.buffer", !"air.location_index", i32 2, i32 1, !"air.read_write", !"air.address_space", i32 1, !"air.arg_type_size", i32 4, !"air.arg_type_align_size", i32 4, !"air.arg_type_name", !"float", !"air.arg_name", !"out"}
!55 = !{void (i32 addrspace(1)*, i32)* @incr, !10, !25}
!56 = !{!"air.compile.denorms_disable"}
!57 = !{!"air.compile.fast_math_disable"}
!58 = !{!"air.compile.framebuffer_fetch_enable"}
!59 = !{!"Apple metal version 32023.883 (metalfe-32023.883)"}
!60 = !{i32 2, i32 8, i32 0}
!61 = !{!"Metal", i32 3, i32 2, i32 0}
!62 = !{!"/Users/ike/Downloads/air-corpus-r3/src/metaltest/compute2.metal"}
!63 = !{!64, !64, i64 0}
!64 = !{!"omnipotent char", !65, i64 0}
!65 = !{!"Simple C++ TBAA"}
!66 = !{!67}
!67 = distinct !{!67, !68, !"air-alias-scope-arg(1)"}
!68 = distinct !{!68, !"air-alias-scopes(dispatchShape)"}
!69 = !{!70}
!70 = distinct !{!70, !68, !"air-alias-scope-arg(0)"}
!71 = !{!72, !72, i64 0}
!72 = !{!"int", !64, i64 0}
!73 = !{!74}
!74 = distinct !{!74, !75, !"air-alias-scope-arg(0)"}
!75 = distinct !{!75, !"air-alias-scopes(bigGrid)"}
!76 = !{!77}
!77 = distinct !{!77, !78, !"air-alias-scope-arg(0)"}
!78 = distinct !{!78, !"air-alias-scopes(makeDispatchArgs)"}
!79 = !{!80}
!80 = distinct !{!80, !81, !"air-alias-scope-arg(1)"}
!81 = distinct !{!81, !"air-alias-scopes(hazardWrite)"}
!82 = !{!83}
!83 = distinct !{!83, !81, !"air-alias-scope-arg(0)"}
!84 = !{!85}
!85 = distinct !{!85, !86, !"air-alias-scope-arg(2)"}
!86 = distinct !{!86, !"air-alias-scopes(hazardRead)"}
!87 = !{!88, !89}
!88 = distinct !{!88, !86, !"air-alias-scope-arg(0)"}
!89 = distinct !{!89, !86, !"air-alias-scope-arg(1)"}
!90 = !{!88}
!91 = !{!89, !85}
!92 = !{!89}
!93 = !{!88, !85}
!94 = !{!95}
!95 = distinct !{!95, !96, !"air-alias-scope-textures"}
!96 = distinct !{!96, !"air-alias-scopes(texBufferWrite)"}
!97 = !{!98}
!98 = distinct !{!98, !99, !"air-alias-scope-arg(1)"}
!99 = distinct !{!99, !"air-alias-scopes(texBufferRead)"}
!100 = !{!101}
!101 = distinct !{!101, !99, !"air-alias-scope-textures"}
!102 = !{!103}
!103 = distinct !{!103, !104, !"air-alias-scope-arg(0)"}
!104 = distinct !{!104, !"air-alias-scopes(packedReads)"}
!105 = !{!106, !107}
!106 = distinct !{!106, !104, !"air-alias-scope-arg(1)"}
!107 = distinct !{!107, !104, !"air-alias-scope-arg(2)"}
!108 = !{!106}
!109 = !{!103, !107}
!110 = !{!111, !111, i64 0}
!111 = !{!"float", !64, i64 0}
!112 = !{!107}
!113 = !{!103, !106}
!114 = !{!115}
!115 = distinct !{!115, !116, !"air-alias-scope-arg(0)"}
!116 = distinct !{!116, !"air-alias-scopes(incr)"}
