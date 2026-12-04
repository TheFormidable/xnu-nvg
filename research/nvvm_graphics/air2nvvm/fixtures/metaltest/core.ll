; ModuleID = 'src/metaltest/core.metal'
source_filename = "src/metaltest/core.metal"
target datalayout = "e-p:64:64:64-i1:8:8-i8:8:8-i16:16:16-i32:32:32-i64:64:64-f32:32:32-f64:64:64-v16:16:16-v24:32:32-v32:32:32-v48:64:64-v64:64:64-v96:128:128-v128:128:128-v192:256:256-v256:256:256-v512:512:512-v1024:1024:1024-n8:16:32"
target triple = "air64_v28-apple-macosx26.0.0"

%"struct.metal::_atomic" = type { i32 }
%struct._texture_2d_t = type opaque
%struct._sampler_t = type opaque
%struct._texture_2d_array_t = type opaque

@_ZZ11groupOraclePU9MTLdevicejjjE1v = internal unnamed_addr addrspace(3) global [64 x i32] undef, align 4
@__air_sampler_state = internal addrspace(2) constant [2 x i64] [i64 34901797601028681, i64 0], align 8

; Function Attrs: argmemonly mustprogress nofree nosync nounwind
define void @integerOracle(i32 addrspace(1)* nocapture noundef readonly "air-buffer-no-alias" %0, i32 addrspace(1)* nocapture noundef writeonly "air-buffer-no-alias" %1, i32 noundef %2) local_unnamed_addr #0 {
  %4 = zext i32 %2 to i64
  %5 = getelementptr inbounds i32, i32 addrspace(1)* %0, i64 %4
  %6 = load i32, i32 addrspace(1)* %5, align 4, !tbaa !63, !alias.scope !67, !noalias !70
  %7 = xor i32 %6, -1640531527
  %8 = add i32 %6, 17
  br label %12

9:                                                ; preds = %29
  %10 = xor i32 %31, %30
  %11 = getelementptr inbounds i32, i32 addrspace(1)* %1, i64 %4
  store i32 %10, i32 addrspace(1)* %11, align 4, !tbaa !63, !alias.scope !70, !noalias !67
  ret void

12:                                               ; preds = %3, %29
  %13 = phi i32 [ %7, %3 ], [ %31, %29 ]
  %14 = phi i32 [ 0, %3 ], [ %32, %29 ]
  %15 = phi i32 [ %8, %3 ], [ %30, %29 ]
  %16 = shl nuw nsw i32 1, %14
  %17 = and i32 %16, %13
  %18 = icmp eq i32 %17, 0
  br i1 %18, label %24, label %19

19:                                               ; preds = %12
  %20 = tail call i32 @llvm.fshl.i32(i32 %13, i32 %13, i32 5)
  %21 = xor i32 %15, %20
  %22 = mul nuw nsw i32 %14, 3
  %23 = add i32 %22, %13
  br label %29

24:                                               ; preds = %12
  %25 = mul i32 %13, 1664525
  %26 = add i32 %25, 1013904223
  %27 = lshr i32 %26, 7
  %28 = xor i32 %27, %15
  br label %29

29:                                               ; preds = %19, %24
  %30 = phi i32 [ %23, %19 ], [ %28, %24 ]
  %31 = phi i32 [ %21, %19 ], [ %26, %24 ]
  %32 = add nuw nsw i32 %14, 1
  %33 = icmp eq i32 %32, 13
  br i1 %33, label %9, label %12, !llvm.loop !72
}

; Function Attrs: argmemonly mustprogress nofree nosync nounwind willreturn
define void @floatOracle(float addrspace(1)* nocapture noundef readonly "air-buffer-no-alias" %0, float addrspace(1)* nocapture noundef writeonly "air-buffer-no-alias" %1, i32 noundef %2) local_unnamed_addr #1 {
  %4 = zext i32 %2 to i64
  %5 = getelementptr inbounds float, float addrspace(1)* %0, i64 %4
  %6 = load float, float addrspace(1)* %5, align 4, !tbaa !74, !alias.scope !76, !noalias !79
  %7 = fmul float %6, 2.000000e+00
  %8 = fneg float %6
  %9 = insertelement <3 x float> poison, float %6, i64 0
  %10 = shufflevector <3 x float> %9, <3 x float> poison, <3 x i32> zeroinitializer
  %11 = tail call <3 x float> @llvm.fmuladd.v3f32(<3 x float> %10, <3 x float> <float 1.000000e+00, float 2.000000e+00, float 0.000000e+00>, <3 x float> zeroinitializer) #19
  %12 = insertelement <3 x float> poison, float %7, i64 0
  %13 = shufflevector <3 x float> %12, <3 x float> poison, <3 x i32> zeroinitializer
  %14 = tail call <3 x float> @llvm.fmuladd.v3f32(<3 x float> %13, <3 x float> <float 0.000000e+00, float 1.000000e+00, float 1.000000e+00>, <3 x float> %11) #19
  %15 = insertelement <3 x float> poison, float %8, i64 0
  %16 = shufflevector <3 x float> %15, <3 x float> poison, <3 x i32> zeroinitializer
  %17 = tail call <3 x float> @llvm.fmuladd.v3f32(<3 x float> %16, <3 x float> <float 2.000000e+00, float 0.000000e+00, float 1.000000e+00>, <3 x float> %14) #19
  %18 = fmul float %6, 5.000000e-01
  %19 = fptrunc float %18 to half
  %20 = tail call float @air.dot.v3f32(<3 x float> %17, <3 x float> <float 2.500000e-01, float 5.000000e-01, float 1.250000e-01>) #20
  %21 = fpext half %19 to float
  %22 = fadd float %20, %21
  %23 = tail call float @llvm.fmuladd.f32(float %6, float %6, float 1.000000e+00)
  %24 = tail call float @air.sqrt.f32(float %23) #20
  %25 = fadd float %24, %22
  %26 = getelementptr inbounds float, float addrspace(1)* %1, i64 %4
  store float %25, float addrspace(1)* %26, align 4, !tbaa !74, !alias.scope !79, !noalias !76
  ret void
}

; Function Attrs: mustprogress nocallback nofree nosync nounwind readnone speculatable willreturn
declare float @llvm.fmuladd.f32(float, float, float) #2

; Function Attrs: convergent mustprogress nounwind
define void @groupOracle(i32 addrspace(1)* nocapture noundef writeonly "air-buffer-no-alias" %0, i32 noundef %1, i32 noundef %2) local_unnamed_addr #3 {
  %4 = add i32 %2, %1
  %5 = zext i32 %1 to i64
  %6 = getelementptr inbounds [64 x i32], [64 x i32] addrspace(3)* @_ZZ11groupOraclePU9MTLdevicejjjE1v, i64 0, i64 %5
  store i32 %4, i32 addrspace(3)* %6, align 4, !tbaa !63
  tail call void @air.wg.barrier(i32 2, i32 1) #21
  br label %9

7:                                                ; preds = %19
  %8 = icmp eq i32 %1, 0
  br i1 %8, label %22, label %26

9:                                                ; preds = %3, %19
  %10 = phi i32 [ 32, %3 ], [ %20, %19 ]
  %11 = icmp ugt i32 %10, %1
  br i1 %11, label %12, label %19

12:                                               ; preds = %9
  %13 = add i32 %10, %1
  %14 = zext i32 %13 to i64
  %15 = getelementptr inbounds [64 x i32], [64 x i32] addrspace(3)* @_ZZ11groupOraclePU9MTLdevicejjjE1v, i64 0, i64 %14
  %16 = load i32, i32 addrspace(3)* %15, align 4, !tbaa !63
  %17 = load i32, i32 addrspace(3)* %6, align 4, !tbaa !63
  %18 = add i32 %17, %16
  store i32 %18, i32 addrspace(3)* %6, align 4, !tbaa !63
  br label %19

19:                                               ; preds = %12, %9
  tail call void @air.wg.barrier(i32 2, i32 1) #21
  %20 = lshr i32 %10, 1
  %21 = icmp ult i32 %10, 2
  br i1 %21, label %7, label %9, !llvm.loop !81

22:                                               ; preds = %7
  %23 = zext i32 %2 to i64
  %24 = getelementptr inbounds i32, i32 addrspace(1)* %0, i64 %23
  %25 = load i32, i32 addrspace(3)* getelementptr inbounds ([64 x i32], [64 x i32] addrspace(3)* @_ZZ11groupOraclePU9MTLdevicejjjE1v, i64 0, i64 0), align 4, !tbaa !63
  store i32 %25, i32 addrspace(1)* %24, align 4, !tbaa !63, !alias.scope !82
  br label %26

26:                                               ; preds = %22, %7
  ret void
}

; Function Attrs: mustprogress nounwind willreturn
define void @atomicOracle(%"struct.metal::_atomic" addrspace(1)* nocapture noundef "air-buffer-no-alias" %0, i32 noundef %1) local_unnamed_addr #4 {
  %3 = and i32 %1, 7
  %4 = zext i32 %3 to i64
  %5 = urem i32 %1, 17
  %6 = add nuw nsw i32 %5, 1
  %7 = getelementptr inbounds %"struct.metal::_atomic", %"struct.metal::_atomic" addrspace(1)* %0, i64 %4, i32 0
  %8 = tail call i32 @air.atomic.global.add.u.i32(i32 addrspace(1)* nocapture %7, i32 %6, i32 0, i32 2, i1 true) #22
  ret void
}

; Function Attrs: mustprogress nounwind willreturn
define void @textureWrite(%struct._texture_2d_t addrspace(1)* %0, <2 x i32> noundef %1) local_unnamed_addr #5 {
  %3 = tail call i32 @air.get_width_texture_2d(%struct._texture_2d_t addrspace(1)* nocapture readonly %0, i32 0) #23, !alias.scope !85
  %4 = insertelement <2 x i32> undef, i32 %3, i64 0
  %5 = tail call i32 @air.get_height_texture_2d(%struct._texture_2d_t addrspace(1)* nocapture readonly %0, i32 0) #23, !alias.scope !85
  %6 = insertelement <2 x i32> %4, i32 %5, i64 1
  %7 = icmp ule <2 x i32> %6, %1
  %8 = tail call i1 @air.any.v2i1(<2 x i1> %7) #20
  br i1 %8, label %15, label %9

9:                                                ; preds = %2
  %10 = extractelement <2 x i32> %1, i64 0
  %11 = extractelement <2 x i32> %1, i64 1
  %12 = mul i32 %11, 17
  %13 = add i32 %12, %10
  %14 = insertelement <4 x i32> <i32 poison, i32 0, i32 0, i32 0>, i32 %13, i64 0
  tail call void @air.write_texture_2d.u.v4i32(%struct._texture_2d_t addrspace(1)* nocapture %0, <2 x i32> %1, <4 x i32> %14, i32 0, i32 2) #24, !alias.scope !85
  br label %15

15:                                               ; preds = %2, %9
  ret void
}

; Function Attrs: mustprogress nofree nounwind willreturn
define void @textureRead(%struct._texture_2d_t addrspace(1)* %0, i32 addrspace(1)* nocapture noundef writeonly "air-buffer-no-alias" %1, <2 x i32> noundef %2) local_unnamed_addr #6 {
  %4 = tail call i32 @air.get_width_texture_2d(%struct._texture_2d_t addrspace(1)* nocapture readonly %0, i32 0) #23, !alias.scope !88, !noalias !91
  %5 = insertelement <2 x i32> undef, i32 %4, i64 0
  %6 = tail call i32 @air.get_height_texture_2d(%struct._texture_2d_t addrspace(1)* nocapture readonly %0, i32 0) #23, !alias.scope !88, !noalias !91
  %7 = insertelement <2 x i32> %5, i32 %6, i64 1
  %8 = icmp ule <2 x i32> %7, %2
  %9 = tail call i1 @air.any.v2i1(<2 x i1> %8) #20
  br i1 %9, label %21, label %10

10:                                               ; preds = %3
  %11 = tail call %struct._sampler_t addrspace(2)* @air.get_read_sampler() #25
  %12 = tail call { <4 x i32>, i8 } @air.read_texture_2d.u.v4i32(%struct._texture_2d_t addrspace(1)* nocapture readonly %0, %struct._sampler_t addrspace(2)* %11, <2 x i32> %2, <2 x i32> zeroinitializer, i32 0, i32 1) #23
  %13 = extractvalue { <4 x i32>, i8 } %12, 0
  %14 = extractelement <4 x i32> %13, i64 0
  %15 = extractelement <2 x i32> %2, i64 1
  %16 = mul i32 %4, %15
  %17 = extractelement <2 x i32> %2, i64 0
  %18 = add i32 %16, %17
  %19 = zext i32 %18 to i64
  %20 = getelementptr inbounds i32, i32 addrspace(1)* %1, i64 %19
  store i32 %14, i32 addrspace(1)* %20, align 4, !tbaa !63, !alias.scope !91, !noalias !88
  br label %21

21:                                               ; preds = %3, %10
  ret void
}

; Function Attrs: mustprogress nofree nosync nounwind readnone willreturn
define <{ <4 x float> }> @testVert(i32 noundef %0, float addrspace(2)* nocapture noundef readonly align 4 dereferenceable(4) "air-buffer-no-alias" %1) local_unnamed_addr #7 {
  %3 = shl i32 %0, 1
  %4 = and i32 %3, 2
  %5 = tail call float @air.convert.f.f32.u.i32(i32 %4) #20
  %6 = insertelement <2 x float> undef, float %5, i64 0
  %7 = and i32 %0, 2
  %8 = tail call float @air.convert.f.f32.u.i32(i32 %7) #20
  %9 = insertelement <2 x float> %6, float %8, i64 1
  %10 = tail call <2 x float> @llvm.fmuladd.v2f32(<2 x float> %9, <2 x float> <float 2.000000e+00, float 2.000000e+00>, <2 x float> <float -1.000000e+00, float -1.000000e+00>)
  %11 = shufflevector <2 x float> %10, <2 x float> poison, <4 x i32> <i32 0, i32 1, i32 undef, i32 undef>
  %12 = load float, float addrspace(2)* %1, align 4, !tbaa !74, !alias.scope !93
  %13 = insertelement <4 x float> %11, float 1.000000e+00, i64 3
  %14 = insertelement <4 x float> %13, float %12, i64 2
  %15 = insertvalue <{ <4 x float> }> undef, <4 x float> %14, 0
  ret <{ <4 x float> }> %15
}

; Function Attrs: mustprogress nofree nosync nounwind readnone willreturn
declare float @air.convert.f.f32.u.i32(i32) local_unnamed_addr #8

; Function Attrs: mustprogress nocallback nofree nosync nounwind readnone speculatable willreturn
declare <2 x float> @llvm.fmuladd.v2f32(<2 x float>, <2 x float>, <2 x float>) #2

; Function Attrs: mustprogress nofree norecurse nosync nounwind readnone willreturn
define <4 x float> @testFrag(<4 x float> addrspace(2)* nocapture noundef readonly align 16 dereferenceable(16) "air-buffer-no-alias" %0) local_unnamed_addr #9 {
  %2 = load <4 x float>, <4 x float> addrspace(2)* %0, align 16, !tbaa !96, !alias.scope !97
  ret <4 x float> %2
}

; Function Attrs: argmemonly mustprogress nofree norecurse nosync nounwind willreturn writeonly
define void @makeIndirect(i32 addrspace(1)* nocapture noundef writeonly "air-buffer-no-alias" %0, i32 noundef %1) local_unnamed_addr #10 {
  %3 = icmp eq i32 %1, 0
  br i1 %3, label %4, label %8

4:                                                ; preds = %2
  %5 = getelementptr inbounds i32, i32 addrspace(1)* %0, i64 3
  %6 = getelementptr inbounds i32, i32 addrspace(1)* %0, i64 2
  %7 = getelementptr inbounds i32, i32 addrspace(1)* %0, i64 1
  store i32 3, i32 addrspace(1)* %0, align 4, !tbaa !63, !alias.scope !100
  store i32 1, i32 addrspace(1)* %7, align 4, !tbaa !63, !alias.scope !100
  store i32 0, i32 addrspace(1)* %6, align 4, !tbaa !63, !alias.scope !100
  store i32 0, i32 addrspace(1)* %5, align 4, !tbaa !63, !alias.scope !100
  br label %8

8:                                                ; preds = %4, %2
  ret void
}

; Function Attrs: argmemonly convergent mustprogress nofree nounwind willreturn
define void @arrayMipOracle(%struct._texture_2d_array_t addrspace(1)* nocapture readonly %0, i32 addrspace(1)* nocapture noundef writeonly "air-buffer-no-alias" %1, i32 noundef %2) local_unnamed_addr #11 {
  %4 = lshr i32 %2, 2
  %5 = and i32 %4, 1
  %6 = and i32 %2, 3
  %7 = tail call float @air.convert.f.f32.u.i32(i32 %6) #20
  %8 = tail call { <4 x float>, i8 } @air.sample_texture_2d_array.v4f32(%struct._texture_2d_array_t addrspace(1)* nocapture readonly %0, %struct._sampler_t addrspace(2)* nocapture readonly bitcast ([2 x i64] addrspace(2)* @__air_sampler_state to %struct._sampler_t addrspace(2)*), <2 x float> <float 0x3FD7AE1480000000, float 0x3FE428F5C0000000>, i32 %5, i1 true, <2 x i32> zeroinitializer, i1 true, float %7, float 0.000000e+00, i32 0) #26
  %9 = extractvalue { <4 x float>, i8 } %8, 0
  %10 = extractelement <4 x float> %9, i64 0
  %11 = fmul float %10, 2.550000e+02
  %12 = tail call float @air.round.f32(float %11) #20
  %13 = tail call i32 @air.convert.u.i32.f.f32(float %12) #20
  %14 = zext i32 %2 to i64
  %15 = getelementptr inbounds i32, i32 addrspace(1)* %1, i64 %14
  store i32 %13, i32 addrspace(1)* %15, align 4, !tbaa !63, !alias.scope !103, !noalias !106
  ret void
}

; Function Attrs: mustprogress nofree nosync nounwind readnone willreturn
declare i32 @air.convert.u.i32.f.f32(float) local_unnamed_addr #8

; Function Attrs: mustprogress nofree nosync nounwind readnone willreturn
declare float @air.dot.v3f32(<3 x float>, <3 x float>) local_unnamed_addr #8

; Function Attrs: mustprogress nofree nosync nounwind readnone willreturn
declare float @air.sqrt.f32(float) local_unnamed_addr #8

; Function Attrs: convergent mustprogress nounwind willreturn
declare void @air.wg.barrier(i32, i32) local_unnamed_addr #12

; Function Attrs: mustprogress nofree nosync nounwind readnone willreturn
declare i1 @air.any.v2i1(<2 x i1>) local_unnamed_addr #8

; Function Attrs: mustprogress nofree nosync nounwind readnone willreturn
declare float @air.round.f32(float) local_unnamed_addr #8

; Function Attrs: mustprogress nocallback nofree nosync nounwind readnone speculatable willreturn
declare <3 x float> @llvm.fmuladd.v3f32(<3 x float>, <3 x float>, <3 x float>) #2

; Function Attrs: mustprogress nounwind willreturn
declare i32 @air.atomic.global.add.u.i32(i32 addrspace(1)* nocapture, i32, i32, i32, i1) local_unnamed_addr #13

; Function Attrs: argmemonly mustprogress nofree nounwind readonly willreturn
declare i32 @air.get_width_texture_2d(%struct._texture_2d_t addrspace(1)* nocapture readonly, i32) local_unnamed_addr #14

; Function Attrs: argmemonly mustprogress nofree nounwind readonly willreturn
declare i32 @air.get_height_texture_2d(%struct._texture_2d_t addrspace(1)* nocapture readonly, i32) local_unnamed_addr #14

; Function Attrs: argmemonly mustprogress nounwind willreturn
declare void @air.write_texture_2d.u.v4i32(%struct._texture_2d_t addrspace(1)* nocapture, <2 x i32>, <4 x i32>, i32, i32) local_unnamed_addr #15

; Function Attrs: inaccessiblememonly mustprogress nofree nounwind readonly willreturn
declare %struct._sampler_t addrspace(2)* @air.get_read_sampler() local_unnamed_addr #16

; Function Attrs: argmemonly mustprogress nofree nounwind readonly willreturn
declare { <4 x i32>, i8 } @air.read_texture_2d.u.v4i32(%struct._texture_2d_t addrspace(1)* nocapture readonly, %struct._sampler_t addrspace(2)*, <2 x i32>, <2 x i32>, i32, i32) local_unnamed_addr #14

; Function Attrs: argmemonly convergent mustprogress nofree nounwind readonly willreturn
declare { <4 x float>, i8 } @air.sample_texture_2d_array.v4f32(%struct._texture_2d_array_t addrspace(1)* nocapture readonly, %struct._sampler_t addrspace(2)* nocapture readonly, <2 x float>, i32, i1, <2 x i32>, i1, float, float, i32) local_unnamed_addr #17

; Function Attrs: nocallback nofree nosync nounwind readnone speculatable willreturn
declare i32 @llvm.fshl.i32(i32, i32, i32) #18

attributes #0 = { argmemonly mustprogress nofree nosync nounwind "frame-pointer"="all" "min-legal-vector-width"="0" "no-builtins" "no-trapping-math"="true" "stack-protector-buffer-size"="8" }
attributes #1 = { argmemonly mustprogress nofree nosync nounwind willreturn "frame-pointer"="all" "min-legal-vector-width"="96" "no-builtins" "no-trapping-math"="true" "stack-protector-buffer-size"="8" }
attributes #2 = { mustprogress nocallback nofree nosync nounwind readnone speculatable willreturn }
attributes #3 = { convergent mustprogress nounwind "frame-pointer"="all" "min-legal-vector-width"="0" "no-builtins" "no-trapping-math"="true" "stack-protector-buffer-size"="8" }
attributes #4 = { mustprogress nounwind willreturn "frame-pointer"="all" "min-legal-vector-width"="0" "no-builtins" "no-trapping-math"="true" "stack-protector-buffer-size"="8" }
attributes #5 = { mustprogress nounwind willreturn "frame-pointer"="all" "min-legal-vector-width"="128" "no-builtins" "no-trapping-math"="true" "stack-protector-buffer-size"="8" }
attributes #6 = { mustprogress nofree nounwind willreturn "frame-pointer"="all" "min-legal-vector-width"="128" "no-builtins" "no-trapping-math"="true" "stack-protector-buffer-size"="8" }
attributes #7 = { mustprogress nofree nosync nounwind readnone willreturn "frame-pointer"="all" "min-legal-vector-width"="0" "no-builtins" "no-trapping-math"="true" "stack-protector-buffer-size"="8" }
attributes #8 = { mustprogress nofree nosync nounwind readnone willreturn }
attributes #9 = { mustprogress nofree norecurse nosync nounwind readnone willreturn "frame-pointer"="all" "min-legal-vector-width"="128" "no-builtins" "no-trapping-math"="true" "stack-protector-buffer-size"="8" }
attributes #10 = { argmemonly mustprogress nofree norecurse nosync nounwind willreturn writeonly "frame-pointer"="all" "min-legal-vector-width"="0" "no-builtins" "no-trapping-math"="true" "stack-protector-buffer-size"="8" }
attributes #11 = { argmemonly convergent mustprogress nofree nounwind willreturn "frame-pointer"="all" "min-legal-vector-width"="128" "no-builtins" "no-trapping-math"="true" "stack-protector-buffer-size"="8" }
attributes #12 = { convergent mustprogress nounwind willreturn }
attributes #13 = { mustprogress nounwind willreturn }
attributes #14 = { argmemonly mustprogress nofree nounwind readonly willreturn }
attributes #15 = { argmemonly mustprogress nounwind willreturn }
attributes #16 = { inaccessiblememonly mustprogress nofree nounwind readonly willreturn }
attributes #17 = { argmemonly convergent mustprogress nofree nounwind readonly willreturn }
attributes #18 = { nocallback nofree nosync nounwind readnone speculatable willreturn }
attributes #19 = { nounwind }
attributes #20 = { nounwind readnone willreturn }
attributes #21 = { convergent nounwind willreturn }
attributes #22 = { nounwind willreturn }
attributes #23 = { argmemonly nounwind readonly willreturn }
attributes #24 = { argmemonly nounwind willreturn }
attributes #25 = { inaccessiblememonly nounwind readonly willreturn }
attributes #26 = { argmemonly convergent nounwind readonly willreturn }

!llvm.module.flags = !{!0, !1, !2, !3, !4, !5, !6, !7, !8}
!air.kernel = !{!9, !15, !19, !24, !29, !33, !38, !41}
!air.vertex = !{!44}
!air.fragment = !{!50}
!air.compile_options = !{!55, !56, !57}
!air.sampler_states = !{!58}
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
!9 = !{void (i32 addrspace(1)*, i32 addrspace(1)*, i32)* @integerOracle, !10, !11}
!10 = !{}
!11 = !{!12, !13, !14}
!12 = !{i32 0, !"air.buffer", !"air.location_index", i32 0, i32 1, !"air.read", !"air.address_space", i32 1, !"air.arg_type_size", i32 4, !"air.arg_type_align_size", i32 4, !"air.arg_type_name", !"uint", !"air.arg_name", !"in"}
!13 = !{i32 1, !"air.buffer", !"air.location_index", i32 1, i32 1, !"air.read_write", !"air.address_space", i32 1, !"air.arg_type_size", i32 4, !"air.arg_type_align_size", i32 4, !"air.arg_type_name", !"uint", !"air.arg_name", !"out"}
!14 = !{i32 2, !"air.thread_position_in_grid", !"air.arg_type_name", !"uint", !"air.arg_name", !"i"}
!15 = !{void (float addrspace(1)*, float addrspace(1)*, i32)* @floatOracle, !10, !16}
!16 = !{!17, !18, !14}
!17 = !{i32 0, !"air.buffer", !"air.location_index", i32 0, i32 1, !"air.read", !"air.address_space", i32 1, !"air.arg_type_size", i32 4, !"air.arg_type_align_size", i32 4, !"air.arg_type_name", !"float", !"air.arg_name", !"in"}
!18 = !{i32 1, !"air.buffer", !"air.location_index", i32 1, i32 1, !"air.read_write", !"air.address_space", i32 1, !"air.arg_type_size", i32 4, !"air.arg_type_align_size", i32 4, !"air.arg_type_name", !"float", !"air.arg_name", !"out"}
!19 = !{void (i32 addrspace(1)*, i32, i32)* @groupOracle, !10, !20}
!20 = !{!21, !22, !23}
!21 = !{i32 0, !"air.buffer", !"air.location_index", i32 0, i32 1, !"air.read_write", !"air.address_space", i32 1, !"air.arg_type_size", i32 4, !"air.arg_type_align_size", i32 4, !"air.arg_type_name", !"uint", !"air.arg_name", !"out"}
!22 = !{i32 1, !"air.thread_index_in_threadgroup", !"air.arg_type_name", !"uint", !"air.arg_name", !"tid"}
!23 = !{i32 2, !"air.threadgroup_position_in_grid", !"air.arg_type_name", !"uint", !"air.arg_name", !"gid"}
!24 = !{void (%"struct.metal::_atomic" addrspace(1)*, i32)* @atomicOracle, !10, !25}
!25 = !{!26, !28}
!26 = !{i32 0, !"air.buffer", !"air.location_index", i32 0, i32 1, !"air.read_write", !"air.address_space", i32 1, !"air.struct_type_info", !27, !"air.arg_type_size", i32 4, !"air.arg_type_align_size", i32 4, !"air.arg_type_name", !"metal::_atomic", !"air.arg_name", !"out"}
!27 = !{i32 0, i32 4, i32 0, !"uint", !"__s"}
!28 = !{i32 1, !"air.thread_position_in_grid", !"air.arg_type_name", !"uint", !"air.arg_name", !"i"}
!29 = !{void (%struct._texture_2d_t addrspace(1)*, <2 x i32>)* @textureWrite, !10, !30}
!30 = !{!31, !32}
!31 = !{i32 0, !"air.texture", !"air.location_index", i32 0, i32 1, !"air.write", !"air.arg_type_name", !"texture2d<uint, write>", !"air.arg_name", !"t"}
!32 = !{i32 1, !"air.thread_position_in_grid", !"air.arg_type_name", !"uint2", !"air.arg_name", !"p"}
!33 = !{void (%struct._texture_2d_t addrspace(1)*, i32 addrspace(1)*, <2 x i32>)* @textureRead, !10, !34}
!34 = !{!35, !36, !37}
!35 = !{i32 0, !"air.texture", !"air.location_index", i32 0, i32 1, !"air.read", !"air.arg_type_name", !"texture2d<uint, read>", !"air.arg_name", !"t"}
!36 = !{i32 1, !"air.buffer", !"air.location_index", i32 0, i32 1, !"air.read_write", !"air.address_space", i32 1, !"air.arg_type_size", i32 4, !"air.arg_type_align_size", i32 4, !"air.arg_type_name", !"uint", !"air.arg_name", !"out"}
!37 = !{i32 2, !"air.thread_position_in_grid", !"air.arg_type_name", !"uint2", !"air.arg_name", !"p"}
!38 = !{void (i32 addrspace(1)*, i32)* @makeIndirect, !10, !39}
!39 = !{!40, !28}
!40 = !{i32 0, !"air.buffer", !"air.location_index", i32 0, i32 1, !"air.read_write", !"air.address_space", i32 1, !"air.arg_type_size", i32 4, !"air.arg_type_align_size", i32 4, !"air.arg_type_name", !"uint", !"air.arg_name", !"a"}
!41 = !{void (%struct._texture_2d_array_t addrspace(1)*, i32 addrspace(1)*, i32)* @arrayMipOracle, !10, !42}
!42 = !{!43, !36, !14}
!43 = !{i32 0, !"air.texture", !"air.location_index", i32 0, i32 1, !"air.sample", !"air.arg_type_name", !"texture2d_array<float, sample>", !"air.arg_name", !"t"}
!44 = !{<{ <4 x float> }> (i32, float addrspace(2)*)* @testVert, !45, !47}
!45 = !{!46}
!46 = !{!"air.position", !"air.arg_type_name", !"float4", !"air.arg_name", !"pos"}
!47 = !{!48, !49}
!48 = !{i32 0, !"air.vertex_id", !"air.arg_type_name", !"uint", !"air.arg_name", !"id"}
!49 = !{i32 1, !"air.buffer", !"air.buffer_size", i32 4, !"air.location_index", i32 0, i32 1, !"air.read", !"air.address_space", i32 2, !"air.arg_type_size", i32 4, !"air.arg_type_align_size", i32 4, !"air.arg_type_name", !"float", !"air.arg_name", !"z"}
!50 = !{<4 x float> (<4 x float> addrspace(2)*)* @testFrag, !51, !53}
!51 = !{!52}
!52 = !{!"air.render_target", i32 0, i32 0, !"air.arg_type_name", !"float4"}
!53 = !{!54}
!54 = !{i32 0, !"air.buffer", !"air.buffer_size", i32 16, !"air.location_index", i32 0, i32 1, !"air.read", !"air.address_space", i32 2, !"air.arg_type_size", i32 16, !"air.arg_type_align_size", i32 16, !"air.arg_type_name", !"float4", !"air.arg_name", !"color"}
!55 = !{!"air.compile.denorms_disable"}
!56 = !{!"air.compile.fast_math_disable"}
!57 = !{!"air.compile.framebuffer_fetch_enable"}
!58 = !{!"air.sampler_state", [2 x i64] addrspace(2)* @__air_sampler_state}
!59 = !{!"Apple metal version 32023.883 (metalfe-32023.883)"}
!60 = !{i32 2, i32 8, i32 0}
!61 = !{!"Metal", i32 3, i32 2, i32 0}
!62 = !{!"/Users/ike/Downloads/air-corpus-r3/src/metaltest/core.metal"}
!63 = !{!64, !64, i64 0}
!64 = !{!"int", !65, i64 0}
!65 = !{!"omnipotent char", !66, i64 0}
!66 = !{!"Simple C++ TBAA"}
!67 = !{!68}
!68 = distinct !{!68, !69, !"air-alias-scope-arg(0)"}
!69 = distinct !{!69, !"air-alias-scopes(integerOracle)"}
!70 = !{!71}
!71 = distinct !{!71, !69, !"air-alias-scope-arg(1)"}
!72 = distinct !{!72, !73}
!73 = !{!"llvm.loop.mustprogress"}
!74 = !{!75, !75, i64 0}
!75 = !{!"float", !65, i64 0}
!76 = !{!77}
!77 = distinct !{!77, !78, !"air-alias-scope-arg(0)"}
!78 = distinct !{!78, !"air-alias-scopes(floatOracle)"}
!79 = !{!80}
!80 = distinct !{!80, !78, !"air-alias-scope-arg(1)"}
!81 = distinct !{!81, !73}
!82 = !{!83}
!83 = distinct !{!83, !84, !"air-alias-scope-arg(0)"}
!84 = distinct !{!84, !"air-alias-scopes(groupOracle)"}
!85 = !{!86}
!86 = distinct !{!86, !87, !"air-alias-scope-textures"}
!87 = distinct !{!87, !"air-alias-scopes(textureWrite)"}
!88 = !{!89}
!89 = distinct !{!89, !90, !"air-alias-scope-textures"}
!90 = distinct !{!90, !"air-alias-scopes(textureRead)"}
!91 = !{!92}
!92 = distinct !{!92, !90, !"air-alias-scope-arg(1)"}
!93 = !{!94}
!94 = distinct !{!94, !95, !"air-alias-scope-arg(1)"}
!95 = distinct !{!95, !"air-alias-scopes(testVert)"}
!96 = !{!65, !65, i64 0}
!97 = !{!98}
!98 = distinct !{!98, !99, !"air-alias-scope-arg(0)"}
!99 = distinct !{!99, !"air-alias-scopes(testFrag)"}
!100 = !{!101}
!101 = distinct !{!101, !102, !"air-alias-scope-arg(0)"}
!102 = distinct !{!102, !"air-alias-scopes(makeIndirect)"}
!103 = !{!104}
!104 = distinct !{!104, !105, !"air-alias-scope-arg(1)"}
!105 = distinct !{!105, !"air-alias-scopes(arrayMipOracle)"}
!106 = !{!107}
!107 = distinct !{!107, !105, !"air-alias-scope-textures"}
