; ModuleID = 'src/metaltest/micro.metal'
source_filename = "src/metaltest/micro.metal"
target datalayout = "e-p:64:64:64-i1:8:8-i8:8:8-i16:16:16-i32:32:32-i64:64:64-f32:32:32-f64:64:64-v16:16:16-v24:32:32-v32:32:32-v48:64:64-v64:64:64-v96:128:128-v128:128:128-v192:256:256-v256:256:256-v512:512:512-v1024:1024:1024-n8:16:32"
target triple = "air64_v28-apple-macosx26.0.0"

%struct._texture_2d_t = type opaque
%struct._sampler_t = type opaque
%"struct.metal::_atomic" = type { i32 }

@_ZZ7microTgPU9MTLdevicefRU11MTLconstantKjjjE2sh = internal unnamed_addr addrspace(3) global [256 x float] undef, align 4

; Function Attrs: argmemonly mustprogress nofree norecurse nosync nounwind willreturn writeonly
define void @microNop(i32 addrspace(1)* nocapture noundef writeonly "air-buffer-no-alias" %0, i32 addrspace(2)* nocapture noundef readonly align 4 dereferenceable(4) "air-buffer-no-alias" %1, i32 noundef %2) local_unnamed_addr #0 {
  %4 = load i32, i32 addrspace(2)* %1, align 4, !tbaa !73, !alias.scope !77, !noalias !80
  %5 = add i32 %4, %2
  %6 = and i32 %2, 1023
  %7 = zext i32 %6 to i64
  %8 = getelementptr inbounds i32, i32 addrspace(1)* %0, i64 %7
  store i32 %5, i32 addrspace(1)* %8, align 4, !tbaa !73, !alias.scope !80, !noalias !77
  ret void
}

; Function Attrs: mustprogress nofree nosync nounwind readnone willreturn
define <{ <4 x float> }> @microVert(i32 noundef %0, <4 x float> addrspace(2)* nocapture noundef readonly align 16 dereferenceable(16) "air-buffer-no-alias" %1) local_unnamed_addr #1 {
  %3 = icmp eq i32 %0, 0
  %4 = icmp eq i32 %0, 1
  %5 = select i1 %4, <2 x float> <float 1.000000e+00, float 0.000000e+00>, <2 x float> <float 0.000000e+00, float 1.000000e+00>
  %6 = select i1 %3, <2 x float> zeroinitializer, <2 x float> %5
  %7 = load <4 x float>, <4 x float> addrspace(2)* %1, align 16, !alias.scope !82
  %8 = shufflevector <4 x float> %7, <4 x float> poison, <2 x i32> <i32 0, i32 1>
  %9 = shufflevector <4 x float> %7, <4 x float> poison, <2 x i32> <i32 2, i32 3>
  %10 = tail call <2 x float> @llvm.fmuladd.v2f32(<2 x float> %6, <2 x float> %9, <2 x float> %8)
  %11 = shufflevector <2 x float> %10, <2 x float> poison, <4 x i32> <i32 0, i32 1, i32 undef, i32 undef>
  %12 = shufflevector <4 x float> %11, <4 x float> <float poison, float poison, float 5.000000e-01, float 1.000000e+00>, <4 x i32> <i32 0, i32 1, i32 6, i32 7>
  %13 = insertvalue <{ <4 x float> }> undef, <4 x float> %12, 0
  ret <{ <4 x float> }> %13
}

; Function Attrs: mustprogress nocallback nofree nosync nounwind readnone speculatable willreturn
declare <2 x float> @llvm.fmuladd.v2f32(<2 x float>, <2 x float>, <2 x float>) #2

; Function Attrs: mustprogress nofree norecurse nosync nounwind readnone willreturn
define <4 x float> @microFrag(<4 x float> addrspace(2)* nocapture noundef readonly align 16 dereferenceable(16) "air-buffer-no-alias" %0) local_unnamed_addr #3 {
  %2 = load <4 x float>, <4 x float> addrspace(2)* %0, align 16, !tbaa !85, !alias.scope !86
  ret <4 x float> %2
}

; Function Attrs: mustprogress nofree nounwind readonly willreturn
define <4 x float> @microFragTex(<4 x float> %0, %struct._texture_2d_t addrspace(1)* nocapture readonly %1) local_unnamed_addr #4 {
  %3 = tail call %struct._sampler_t addrspace(2)* @air.get_read_sampler() #19
  %4 = tail call { <4 x float>, i8 } @air.read_texture_2d.v4f32(%struct._texture_2d_t addrspace(1)* nocapture readonly %1, %struct._sampler_t addrspace(2)* %3, <2 x i32> zeroinitializer, <2 x i32> zeroinitializer, i32 0, i32 0) #20
  %5 = extractvalue { <4 x float>, i8 } %4, 0
  ret <4 x float> %5
}

; Function Attrs: argmemonly mustprogress nofree nosync nounwind willreturn
define void @microCopy4(<4 x float> addrspace(1)* nocapture noundef readonly "air-buffer-no-alias" %0, <4 x float> addrspace(1)* nocapture noundef writeonly "air-buffer-no-alias" %1, i32 noundef %2) local_unnamed_addr #5 {
  %4 = zext i32 %2 to i64
  %5 = getelementptr inbounds <4 x float>, <4 x float> addrspace(1)* %0, i64 %4
  %6 = load <4 x float>, <4 x float> addrspace(1)* %5, align 16, !tbaa !85, !alias.scope !89, !noalias !92
  %7 = tail call <4 x float> @llvm.fmuladd.v4f32(<4 x float> %6, <4 x float> <float 2.000000e+00, float 2.000000e+00, float 2.000000e+00, float 2.000000e+00>, <4 x float> <float 1.000000e+00, float 1.000000e+00, float 1.000000e+00, float 1.000000e+00>)
  %8 = getelementptr inbounds <4 x float>, <4 x float> addrspace(1)* %1, i64 %4
  store <4 x float> %7, <4 x float> addrspace(1)* %8, align 16, !tbaa !85, !alias.scope !92, !noalias !89
  ret void
}

; Function Attrs: mustprogress nocallback nofree nosync nounwind readnone speculatable willreturn
declare <4 x float> @llvm.fmuladd.v4f32(<4 x float>, <4 x float>, <4 x float>) #2

; Function Attrs: argmemonly mustprogress nofree nosync nounwind writeonly
define void @microFma32(float addrspace(1)* nocapture noundef writeonly "air-buffer-no-alias" %0, i32 addrspace(2)* nocapture noundef readonly align 4 dereferenceable(4) "air-buffer-no-alias" %1, i32 noundef %2) local_unnamed_addr #6 {
  %4 = and i32 %2, 255
  %5 = tail call float @air.convert.f.f32.u.i32(i32 %4) #21
  %6 = fmul float %5, 0x3F50624DE0000000
  %7 = fadd float %6, 0x3FB99999A0000000
  %8 = fadd float %6, 0x3FC99999A0000000
  %9 = fadd float %6, 0x3FD3333340000000
  %10 = fadd float %6, 0x3FD99999A0000000
  %11 = fadd float %6, 5.000000e-01
  %12 = fadd float %6, 0x3FE3333340000000
  %13 = fadd float %6, 0x3FE6666660000000
  %14 = load i32, i32 addrspace(2)* %1, align 4, !tbaa !73, !alias.scope !94, !noalias !97
  %15 = icmp eq i32 %14, 0
  br i1 %15, label %16, label %34

16:                                               ; preds = %34, %3
  %17 = phi float [ %8, %3 ], [ %46, %34 ]
  %18 = phi float [ %9, %3 ], [ %47, %34 ]
  %19 = phi float [ %10, %3 ], [ %48, %34 ]
  %20 = phi float [ %11, %3 ], [ %49, %34 ]
  %21 = phi float [ %12, %3 ], [ %50, %34 ]
  %22 = phi float [ %13, %3 ], [ %51, %34 ]
  %23 = phi float [ %7, %3 ], [ %45, %34 ]
  %24 = phi float [ %6, %3 ], [ %44, %34 ]
  %25 = fadd float %23, %24
  %26 = fadd float %17, %18
  %27 = fadd float %26, %25
  %28 = fadd float %19, %20
  %29 = fadd float %21, %22
  %30 = fadd float %28, %29
  %31 = fadd float %30, %27
  %32 = zext i32 %2 to i64
  %33 = getelementptr inbounds float, float addrspace(1)* %0, i64 %32
  store float %31, float addrspace(1)* %33, align 4, !tbaa !99, !alias.scope !97, !noalias !94
  ret void

34:                                               ; preds = %3, %34
  %35 = phi i32 [ %52, %34 ], [ 0, %3 ]
  %36 = phi float [ %44, %34 ], [ %6, %3 ]
  %37 = phi float [ %45, %34 ], [ %7, %3 ]
  %38 = phi float [ %51, %34 ], [ %13, %3 ]
  %39 = phi float [ %50, %34 ], [ %12, %3 ]
  %40 = phi float [ %49, %34 ], [ %11, %3 ]
  %41 = phi float [ %48, %34 ], [ %10, %3 ]
  %42 = phi float [ %47, %34 ], [ %9, %3 ]
  %43 = phi float [ %46, %34 ], [ %8, %3 ]
  %44 = tail call float @air.fma.f32(float %36, float 0x3FEFFF2E40000000, float 0x3F1A36E2E0000000) #21
  %45 = tail call float @air.fma.f32(float %37, float 0x3FEFFF2E40000000, float 0x3F1A36E2E0000000) #21
  %46 = tail call float @air.fma.f32(float %43, float 0x3FEFFF2E40000000, float 0x3F1A36E2E0000000) #21
  %47 = tail call float @air.fma.f32(float %42, float 0x3FEFFF2E40000000, float 0x3F1A36E2E0000000) #21
  %48 = tail call float @air.fma.f32(float %41, float 0x3FEFFF2E40000000, float 0x3F1A36E2E0000000) #21
  %49 = tail call float @air.fma.f32(float %40, float 0x3FEFFF2E40000000, float 0x3F1A36E2E0000000) #21
  %50 = tail call float @air.fma.f32(float %39, float 0x3FEFFF2E40000000, float 0x3F1A36E2E0000000) #21
  %51 = tail call float @air.fma.f32(float %38, float 0x3FEFFF2E40000000, float 0x3F1A36E2E0000000) #21
  %52 = add nuw i32 %35, 1
  %53 = icmp eq i32 %52, %14
  br i1 %53, label %16, label %34, !llvm.loop !101
}

; Function Attrs: mustprogress nofree nosync nounwind readnone willreturn
declare float @air.convert.f.f32.u.i32(i32) local_unnamed_addr #7

; Function Attrs: argmemonly mustprogress nofree nosync nounwind writeonly
define void @microFma16(float addrspace(1)* nocapture noundef writeonly "air-buffer-no-alias" %0, i32 addrspace(2)* nocapture noundef readonly align 4 dereferenceable(4) "air-buffer-no-alias" %1, i32 noundef %2) local_unnamed_addr #8 {
  %4 = and i32 %2, 255
  %5 = tail call float @air.convert.f.f32.u.i32(i32 %4) #21
  %6 = fmul float %5, 0x3F50624DE0000000
  %7 = fptrunc float %6 to half
  %8 = insertelement <2 x half> poison, half %7, i64 0
  %9 = shufflevector <2 x half> %8, <2 x half> poison, <2 x i32> zeroinitializer
  %10 = fadd <2 x half> %9, <half 0xH2E66, half 0xH2E66>
  %11 = fadd <2 x half> %9, <half 0xH3266, half 0xH3266>
  %12 = fadd <2 x half> %9, <half 0xH34CD, half 0xH34CD>
  %13 = load i32, i32 addrspace(2)* %1, align 4, !tbaa !73, !alias.scope !103, !noalias !106
  %14 = icmp eq i32 %13, 0
  br i1 %14, label %15, label %30

15:                                               ; preds = %30, %3
  %16 = phi <2 x half> [ %12, %3 ], [ %39, %30 ]
  %17 = phi <2 x half> [ %11, %3 ], [ %38, %30 ]
  %18 = phi <2 x half> [ %10, %3 ], [ %37, %30 ]
  %19 = phi <2 x half> [ %9, %3 ], [ %36, %30 ]
  %20 = fadd <2 x half> %18, %19
  %21 = fadd <2 x half> %16, %17
  %22 = fadd <2 x half> %21, %20
  %23 = extractelement <2 x half> %22, i64 0
  %24 = fpext half %23 to float
  %25 = extractelement <2 x half> %22, i64 1
  %26 = fpext half %25 to float
  %27 = fadd float %24, %26
  %28 = zext i32 %2 to i64
  %29 = getelementptr inbounds float, float addrspace(1)* %0, i64 %28
  store float %27, float addrspace(1)* %29, align 4, !tbaa !99, !alias.scope !106, !noalias !103
  ret void

30:                                               ; preds = %3, %30
  %31 = phi <2 x half> [ %36, %30 ], [ %9, %3 ]
  %32 = phi i32 [ %40, %30 ], [ 0, %3 ]
  %33 = phi <2 x half> [ %37, %30 ], [ %10, %3 ]
  %34 = phi <2 x half> [ %38, %30 ], [ %11, %3 ]
  %35 = phi <2 x half> [ %39, %30 ], [ %12, %3 ]
  %36 = tail call <2 x half> @air.fma.v2f16(<2 x half> %31, <2 x half> <half 0xH3BFE, half 0xH3BFE>, <2 x half> <half 0xH1419, half 0xH1419>) #21
  %37 = tail call <2 x half> @air.fma.v2f16(<2 x half> %33, <2 x half> <half 0xH3BFE, half 0xH3BFE>, <2 x half> <half 0xH1419, half 0xH1419>) #21
  %38 = tail call <2 x half> @air.fma.v2f16(<2 x half> %34, <2 x half> <half 0xH3BFE, half 0xH3BFE>, <2 x half> <half 0xH1419, half 0xH1419>) #21
  %39 = tail call <2 x half> @air.fma.v2f16(<2 x half> %35, <2 x half> <half 0xH3BFE, half 0xH3BFE>, <2 x half> <half 0xH1419, half 0xH1419>) #21
  %40 = add nuw i32 %32, 1
  %41 = icmp eq i32 %40, %13
  br i1 %41, label %15, label %30, !llvm.loop !108
}

; Function Attrs: argmemonly mustprogress nofree norecurse nosync nounwind writeonly
define void @microInt32(i32 addrspace(1)* nocapture noundef writeonly "air-buffer-no-alias" %0, i32 addrspace(2)* nocapture noundef readonly align 4 dereferenceable(4) "air-buffer-no-alias" %1, i32 noundef %2) local_unnamed_addr #9 {
  %4 = add i32 %2, 1
  %5 = add i32 %2, 2
  %6 = add i32 %2, 3
  %7 = add i32 %2, 4
  %8 = add i32 %2, 5
  %9 = add i32 %2, 6
  %10 = add i32 %2, 7
  %11 = load i32, i32 addrspace(2)* %1, align 4, !tbaa !73, !alias.scope !109, !noalias !112
  %12 = icmp eq i32 %11, 0
  br i1 %12, label %13, label %31

13:                                               ; preds = %31, %3
  %14 = phi i32 [ %2, %3 ], [ %42, %31 ]
  %15 = phi i32 [ %4, %3 ], [ %44, %31 ]
  %16 = phi i32 [ %5, %3 ], [ %46, %31 ]
  %17 = phi i32 [ %6, %3 ], [ %48, %31 ]
  %18 = phi i32 [ %7, %3 ], [ %50, %31 ]
  %19 = phi i32 [ %8, %3 ], [ %52, %31 ]
  %20 = phi i32 [ %9, %3 ], [ %54, %31 ]
  %21 = phi i32 [ %10, %3 ], [ %56, %31 ]
  %22 = xor i32 %15, %14
  %23 = xor i32 %22, %16
  %24 = xor i32 %23, %17
  %25 = xor i32 %24, %18
  %26 = xor i32 %25, %19
  %27 = xor i32 %26, %20
  %28 = xor i32 %27, %21
  %29 = zext i32 %2 to i64
  %30 = getelementptr inbounds i32, i32 addrspace(1)* %0, i64 %29
  store i32 %28, i32 addrspace(1)* %30, align 4, !tbaa !73, !alias.scope !112, !noalias !109
  ret void

31:                                               ; preds = %3, %31
  %32 = phi i32 [ %57, %31 ], [ 0, %3 ]
  %33 = phi i32 [ %56, %31 ], [ %10, %3 ]
  %34 = phi i32 [ %54, %31 ], [ %9, %3 ]
  %35 = phi i32 [ %52, %31 ], [ %8, %3 ]
  %36 = phi i32 [ %50, %31 ], [ %7, %3 ]
  %37 = phi i32 [ %48, %31 ], [ %6, %3 ]
  %38 = phi i32 [ %46, %31 ], [ %5, %3 ]
  %39 = phi i32 [ %44, %31 ], [ %4, %3 ]
  %40 = phi i32 [ %42, %31 ], [ %2, %3 ]
  %41 = mul i32 %40, 1664525
  %42 = add i32 %41, 1013904223
  %43 = mul i32 %39, 1664525
  %44 = add i32 %43, 1013904223
  %45 = mul i32 %38, 1664525
  %46 = add i32 %45, 1013904223
  %47 = mul i32 %37, 1664525
  %48 = add i32 %47, 1013904223
  %49 = mul i32 %36, 1664525
  %50 = add i32 %49, 1013904223
  %51 = mul i32 %35, 1664525
  %52 = add i32 %51, 1013904223
  %53 = mul i32 %34, 1664525
  %54 = add i32 %53, 1013904223
  %55 = mul i32 %33, 1664525
  %56 = add i32 %55, 1013904223
  %57 = add nuw i32 %32, 1
  %58 = icmp eq i32 %57, %11
  br i1 %58, label %13, label %31, !llvm.loop !114
}

; Function Attrs: convergent mustprogress nofree nounwind
define void @microSample(%struct._texture_2d_t addrspace(1)* %0, %struct._sampler_t addrspace(2)* nocapture readonly %1, float addrspace(1)* nocapture noundef writeonly "air-buffer-no-alias" %2, i32 addrspace(2)* nocapture noundef readonly align 4 dereferenceable(4) "air-buffer-no-alias" %3, <2 x i32> noundef %4) local_unnamed_addr #10 {
  %6 = tail call <2 x float> @air.convert.f.v2f32.u.v2i32(<2 x i32> %4) #21
  %7 = fadd <2 x float> %6, <float 5.000000e-01, float 5.000000e-01>
  %8 = load i32, i32 addrspace(2)* %3, align 4, !tbaa !73, !alias.scope !115, !noalias !118
  %9 = tail call float @air.convert.f.f32.u.i32(i32 %8) #21
  %10 = insertelement <2 x float> poison, float %9, i64 0
  %11 = shufflevector <2 x float> %10, <2 x float> poison, <2 x i32> zeroinitializer
  %12 = fdiv <2 x float> %7, %11
  %13 = fdiv float 0x3FD7AE1480000000, %9
  %14 = insertelement <2 x float> poison, float %13, i64 0
  %15 = shufflevector <2 x float> %14, <2 x float> poison, <2 x i32> zeroinitializer
  br label %30

16:                                               ; preds = %30
  %17 = extractelement <4 x float> %43, i64 0
  %18 = extractelement <4 x float> %43, i64 1
  %19 = fadd float %17, %18
  %20 = extractelement <4 x float> %43, i64 2
  %21 = fadd float %20, %19
  %22 = extractelement <4 x float> %43, i64 3
  %23 = fadd float %22, %21
  %24 = extractelement <2 x i32> %4, i64 1
  %25 = mul i32 %8, %24
  %26 = extractelement <2 x i32> %4, i64 0
  %27 = add i32 %25, %26
  %28 = zext i32 %27 to i64
  %29 = getelementptr inbounds float, float addrspace(1)* %2, i64 %28
  store float %23, float addrspace(1)* %29, align 4, !tbaa !99, !alias.scope !122, !noalias !123
  ret void

30:                                               ; preds = %5, %30
  %31 = phi <4 x float> [ zeroinitializer, %5 ], [ %43, %30 ]
  %32 = phi i32 [ 0, %5 ], [ %44, %30 ]
  %33 = and i32 %32, 3
  %34 = tail call float @air.convert.f.f32.u.i32(i32 %33) #21
  %35 = insertelement <2 x float> undef, float %34, i64 0
  %36 = lshr i32 %32, 2
  %37 = tail call float @air.convert.f.f32.u.i32(i32 %36) #21
  %38 = insertelement <2 x float> %35, float %37, i64 1
  %39 = fmul <2 x float> %15, %38
  %40 = fadd <2 x float> %12, %39
  %41 = tail call { <4 x float>, i8 } @air.sample_texture_2d.v4f32(%struct._texture_2d_t addrspace(1)* nocapture readonly %0, %struct._sampler_t addrspace(2)* nocapture readonly %1, <2 x float> %40, i1 true, <2 x i32> zeroinitializer, i1 false, float 0.000000e+00, float 0.000000e+00, i32 0) #22, !alias.scope !124, !noalias !125
  %42 = extractvalue { <4 x float>, i8 } %41, 0
  %43 = fadd <4 x float> %31, %42
  %44 = add nuw nsw i32 %32, 1
  %45 = icmp eq i32 %44, 16
  br i1 %45, label %16, label %30, !llvm.loop !126
}

; Function Attrs: mustprogress nofree nosync nounwind readnone willreturn
declare <2 x float> @air.convert.f.v2f32.u.v2i32(<2 x i32>) local_unnamed_addr #7

; Function Attrs: mustprogress nofree nosync nounwind readnone willreturn
define <{ <4 x float> }> @microFull(i32 noundef %0) local_unnamed_addr #1 {
  %2 = shl i32 %0, 1
  %3 = and i32 %2, 2
  %4 = tail call float @air.convert.f.f32.u.i32(i32 %3) #21
  %5 = insertelement <2 x float> undef, float %4, i64 0
  %6 = and i32 %0, 2
  %7 = tail call float @air.convert.f.f32.u.i32(i32 %6) #21
  %8 = insertelement <2 x float> %5, float %7, i64 1
  %9 = tail call <2 x float> @llvm.fmuladd.v2f32(<2 x float> %8, <2 x float> <float 2.000000e+00, float 2.000000e+00>, <2 x float> <float -1.000000e+00, float -1.000000e+00>)
  %10 = shufflevector <2 x float> %9, <2 x float> poison, <4 x i32> <i32 0, i32 1, i32 undef, i32 undef>
  %11 = shufflevector <4 x float> %10, <4 x float> <float poison, float poison, float 5.000000e-01, float 1.000000e+00>, <4 x i32> <i32 0, i32 1, i32 6, i32 7>
  %12 = insertvalue <{ <4 x float> }> undef, <4 x float> %11, 0
  ret <{ <4 x float> }> %12
}

; Function Attrs: mustprogress nofree norecurse nosync nounwind readnone willreturn
define <4 x float> @microSolid(<4 x float> addrspace(2)* nocapture noundef readonly align 16 dereferenceable(16) "air-buffer-no-alias" %0) local_unnamed_addr #3 {
  %2 = load <4 x float>, <4 x float> addrspace(2)* %0, align 16, !tbaa !85, !alias.scope !127
  ret <4 x float> %2
}

; Function Attrs: convergent mustprogress nounwind
define void @microTg(float addrspace(1)* nocapture noundef writeonly "air-buffer-no-alias" %0, i32 addrspace(2)* nocapture noundef readonly align 4 dereferenceable(4) "air-buffer-no-alias" %1, i32 noundef %2, i32 noundef %3) local_unnamed_addr #11 {
  %5 = tail call float @air.convert.f.f32.u.i32(i32 %2) #21
  %6 = zext i32 %2 to i64
  %7 = getelementptr inbounds [256 x float], [256 x float] addrspace(3)* @_ZZ7microTgPU9MTLdevicefRU11MTLconstantKjjjE2sh, i64 0, i64 %6
  store float %5, float addrspace(3)* %7, align 4, !tbaa !99
  tail call void @air.wg.barrier(i32 2, i32 1) #23
  %8 = load i32, i32 addrspace(2)* %1, align 4, !tbaa !73, !alias.scope !130, !noalias !133
  %9 = icmp eq i32 %8, 0
  br i1 %9, label %10, label %16

10:                                               ; preds = %16, %4
  %11 = phi float [ 0.000000e+00, %4 ], [ %25, %16 ]
  %12 = shl i32 %3, 8
  %13 = add i32 %12, %2
  %14 = zext i32 %13 to i64
  %15 = getelementptr inbounds float, float addrspace(1)* %0, i64 %14
  store float %11, float addrspace(1)* %15, align 4, !tbaa !99, !alias.scope !133, !noalias !130
  ret void

16:                                               ; preds = %4, %16
  %17 = phi i32 [ %26, %16 ], [ 0, %4 ]
  %18 = phi float [ %25, %16 ], [ 0.000000e+00, %4 ]
  %19 = mul i32 %17, 33
  %20 = add i32 %19, %2
  %21 = and i32 %20, 255
  %22 = zext i32 %21 to i64
  %23 = getelementptr inbounds [256 x float], [256 x float] addrspace(3)* @_ZZ7microTgPU9MTLdevicefRU11MTLconstantKjjjE2sh, i64 0, i64 %22
  %24 = load float, float addrspace(3)* %23, align 4, !tbaa !99
  %25 = fadd float %18, %24
  %26 = add nuw i32 %17, 1
  %27 = icmp eq i32 %26, %8
  br i1 %27, label %10, label %16, !llvm.loop !135
}

; Function Attrs: mustprogress nounwind willreturn
define void @microAtomic(%"struct.metal::_atomic" addrspace(1)* nocapture noundef "air-buffer-no-alias" %0, i32 addrspace(2)* nocapture noundef readonly align 4 dereferenceable(4) "air-buffer-no-alias" %1, i32 noundef %2) local_unnamed_addr #12 {
  %4 = load i32, i32 addrspace(2)* %1, align 4, !tbaa !73, !alias.scope !136, !noalias !139
  %5 = urem i32 %2, %4
  %6 = zext i32 %5 to i64
  %7 = getelementptr inbounds %"struct.metal::_atomic", %"struct.metal::_atomic" addrspace(1)* %0, i64 %6, i32 0
  %8 = tail call i32 @air.atomic.global.add.u.i32(i32 addrspace(1)* nocapture %7, i32 1, i32 0, i32 2, i1 true) #24
  ret void
}

; Function Attrs: convergent mustprogress nounwind willreturn
define void @microSum(<4 x i32> addrspace(1)* nocapture noundef readonly "air-buffer-no-alias" %0, %"struct.metal::_atomic" addrspace(1)* nocapture noundef "air-buffer-no-alias" %1, i32 noundef %2, i32 noundef %3) local_unnamed_addr #13 {
  %5 = zext i32 %2 to i64
  %6 = getelementptr inbounds <4 x i32>, <4 x i32> addrspace(1)* %0, i64 %5
  %7 = load <4 x i32>, <4 x i32> addrspace(1)* %6, align 16, !tbaa !85, !alias.scope !141, !noalias !144
  %8 = extractelement <4 x i32> %7, i64 0
  %9 = extractelement <4 x i32> %7, i64 1
  %10 = add i32 %8, %9
  %11 = extractelement <4 x i32> %7, i64 2
  %12 = add i32 %10, %11
  %13 = extractelement <4 x i32> %7, i64 3
  %14 = add i32 %12, %13
  %15 = tail call i32 @air.simd_sum.u.i32(i32 %14) #23
  %16 = icmp eq i32 %3, 0
  br i1 %16, label %17, label %20

17:                                               ; preds = %4
  %18 = getelementptr inbounds %"struct.metal::_atomic", %"struct.metal::_atomic" addrspace(1)* %1, i64 0, i32 0
  %19 = tail call i32 @air.atomic.global.add.u.i32(i32 addrspace(1)* nocapture %18, i32 %15, i32 0, i32 2, i1 true) #24
  br label %20

20:                                               ; preds = %17, %4
  ret void
}

; Function Attrs: mustprogress nofree nosync nounwind readnone willreturn
declare float @air.fma.f32(float, float, float) local_unnamed_addr #7

; Function Attrs: mustprogress nofree nosync nounwind readnone willreturn
declare <2 x half> @air.fma.v2f16(<2 x half>, <2 x half>, <2 x half>) local_unnamed_addr #7

; Function Attrs: convergent mustprogress nounwind willreturn
declare void @air.wg.barrier(i32, i32) local_unnamed_addr #14

; Function Attrs: inaccessiblememonly mustprogress nofree nounwind readonly willreturn
declare %struct._sampler_t addrspace(2)* @air.get_read_sampler() local_unnamed_addr #15

; Function Attrs: argmemonly mustprogress nofree nounwind readonly willreturn
declare { <4 x float>, i8 } @air.read_texture_2d.v4f32(%struct._texture_2d_t addrspace(1)* nocapture readonly, %struct._sampler_t addrspace(2)*, <2 x i32>, <2 x i32>, i32, i32) local_unnamed_addr #16

; Function Attrs: argmemonly convergent mustprogress nofree nounwind readonly willreturn
declare { <4 x float>, i8 } @air.sample_texture_2d.v4f32(%struct._texture_2d_t addrspace(1)* nocapture readonly, %struct._sampler_t addrspace(2)* nocapture readonly, <2 x float>, i1, <2 x i32>, i1, float, float, i32) local_unnamed_addr #17

; Function Attrs: mustprogress nounwind willreturn
declare i32 @air.atomic.global.add.u.i32(i32 addrspace(1)* nocapture, i32, i32, i32, i1) local_unnamed_addr #18

; Function Attrs: convergent mustprogress nounwind willreturn
declare i32 @air.simd_sum.u.i32(i32) local_unnamed_addr #14

attributes #0 = { argmemonly mustprogress nofree norecurse nosync nounwind willreturn writeonly "frame-pointer"="all" "min-legal-vector-width"="0" "no-builtins" "no-trapping-math"="true" "stack-protector-buffer-size"="8" }
attributes #1 = { mustprogress nofree nosync nounwind readnone willreturn "frame-pointer"="all" "min-legal-vector-width"="0" "no-builtins" "no-trapping-math"="true" "stack-protector-buffer-size"="8" }
attributes #2 = { mustprogress nocallback nofree nosync nounwind readnone speculatable willreturn }
attributes #3 = { mustprogress nofree norecurse nosync nounwind readnone willreturn "frame-pointer"="all" "min-legal-vector-width"="128" "no-builtins" "no-trapping-math"="true" "stack-protector-buffer-size"="8" }
attributes #4 = { mustprogress nofree nounwind readonly willreturn "frame-pointer"="all" "min-legal-vector-width"="128" "no-builtins" "no-trapping-math"="true" "stack-protector-buffer-size"="8" }
attributes #5 = { argmemonly mustprogress nofree nosync nounwind willreturn "frame-pointer"="all" "min-legal-vector-width"="0" "no-builtins" "no-trapping-math"="true" "stack-protector-buffer-size"="8" }
attributes #6 = { argmemonly mustprogress nofree nosync nounwind writeonly "frame-pointer"="all" "min-legal-vector-width"="0" "no-builtins" "no-trapping-math"="true" "stack-protector-buffer-size"="8" }
attributes #7 = { mustprogress nofree nosync nounwind readnone willreturn }
attributes #8 = { argmemonly mustprogress nofree nosync nounwind writeonly "frame-pointer"="all" "min-legal-vector-width"="32" "no-builtins" "no-trapping-math"="true" "stack-protector-buffer-size"="8" }
attributes #9 = { argmemonly mustprogress nofree norecurse nosync nounwind writeonly "frame-pointer"="all" "min-legal-vector-width"="0" "no-builtins" "no-trapping-math"="true" "stack-protector-buffer-size"="8" }
attributes #10 = { convergent mustprogress nofree nounwind "frame-pointer"="all" "min-legal-vector-width"="128" "no-builtins" "no-trapping-math"="true" "stack-protector-buffer-size"="8" }
attributes #11 = { convergent mustprogress nounwind "frame-pointer"="all" "min-legal-vector-width"="0" "no-builtins" "no-trapping-math"="true" "stack-protector-buffer-size"="8" }
attributes #12 = { mustprogress nounwind willreturn "frame-pointer"="all" "min-legal-vector-width"="0" "no-builtins" "no-trapping-math"="true" "stack-protector-buffer-size"="8" }
attributes #13 = { convergent mustprogress nounwind willreturn "frame-pointer"="all" "min-legal-vector-width"="0" "no-builtins" "no-trapping-math"="true" "stack-protector-buffer-size"="8" }
attributes #14 = { convergent mustprogress nounwind willreturn }
attributes #15 = { inaccessiblememonly mustprogress nofree nounwind readonly willreturn }
attributes #16 = { argmemonly mustprogress nofree nounwind readonly willreturn }
attributes #17 = { argmemonly convergent mustprogress nofree nounwind readonly willreturn }
attributes #18 = { mustprogress nounwind willreturn }
attributes #19 = { inaccessiblememonly nounwind readonly willreturn }
attributes #20 = { argmemonly nounwind readonly willreturn }
attributes #21 = { nounwind readnone willreturn }
attributes #22 = { argmemonly convergent nounwind readonly willreturn }
attributes #23 = { convergent nounwind willreturn }
attributes #24 = { nounwind willreturn }

!llvm.module.flags = !{!0, !1, !2, !3, !4, !5, !6, !7, !8}
!air.kernel = !{!9, !15, !19, !23, !24, !27, !34, !38, !43}
!air.vertex = !{!48, !54}
!air.fragment = !{!56, !61, !65}
!air.compile_options = !{!66, !67, !68}
!llvm.ident = !{!69}
!air.version = !{!70}
!air.language_version = !{!71}
!air.source_file_name = !{!72}

!0 = !{i32 2, !"SDK Version", [2 x i32] [i32 26, i32 5]}
!1 = !{i32 1, !"wchar_size", i32 4}
!2 = !{i32 7, !"frame-pointer", i32 2}
!3 = !{i32 7, !"air.max_device_buffers", i32 31}
!4 = !{i32 7, !"air.max_constant_buffers", i32 31}
!5 = !{i32 7, !"air.max_threadgroup_buffers", i32 31}
!6 = !{i32 7, !"air.max_textures", i32 128}
!7 = !{i32 7, !"air.max_read_write_textures", i32 8}
!8 = !{i32 7, !"air.max_samplers", i32 16}
!9 = !{void (i32 addrspace(1)*, i32 addrspace(2)*, i32)* @microNop, !10, !11}
!10 = !{}
!11 = !{!12, !13, !14}
!12 = !{i32 0, !"air.buffer", !"air.location_index", i32 0, i32 1, !"air.read_write", !"air.address_space", i32 1, !"air.arg_type_size", i32 4, !"air.arg_type_align_size", i32 4, !"air.arg_type_name", !"uint", !"air.arg_name", !"o"}
!13 = !{i32 1, !"air.buffer", !"air.buffer_size", i32 4, !"air.location_index", i32 1, i32 1, !"air.read", !"air.address_space", i32 2, !"air.arg_type_size", i32 4, !"air.arg_type_align_size", i32 4, !"air.arg_type_name", !"uint", !"air.arg_name", !"k"}
!14 = !{i32 2, !"air.thread_position_in_grid", !"air.arg_type_name", !"uint", !"air.arg_name", !"i"}
!15 = !{void (<4 x float> addrspace(1)*, <4 x float> addrspace(1)*, i32)* @microCopy4, !10, !16}
!16 = !{!17, !18, !14}
!17 = !{i32 0, !"air.buffer", !"air.location_index", i32 0, i32 1, !"air.read", !"air.address_space", i32 1, !"air.arg_type_size", i32 16, !"air.arg_type_align_size", i32 16, !"air.arg_type_name", !"float4", !"air.arg_name", !"a"}
!18 = !{i32 1, !"air.buffer", !"air.location_index", i32 1, i32 1, !"air.read_write", !"air.address_space", i32 1, !"air.arg_type_size", i32 16, !"air.arg_type_align_size", i32 16, !"air.arg_type_name", !"float4", !"air.arg_name", !"b"}
!19 = !{void (float addrspace(1)*, i32 addrspace(2)*, i32)* @microFma32, !10, !20}
!20 = !{!21, !22, !14}
!21 = !{i32 0, !"air.buffer", !"air.location_index", i32 0, i32 1, !"air.read_write", !"air.address_space", i32 1, !"air.arg_type_size", i32 4, !"air.arg_type_align_size", i32 4, !"air.arg_type_name", !"float", !"air.arg_name", !"out"}
!22 = !{i32 1, !"air.buffer", !"air.buffer_size", i32 4, !"air.location_index", i32 1, i32 1, !"air.read", !"air.address_space", i32 2, !"air.arg_type_size", i32 4, !"air.arg_type_align_size", i32 4, !"air.arg_type_name", !"uint", !"air.arg_name", !"iters"}
!23 = !{void (float addrspace(1)*, i32 addrspace(2)*, i32)* @microFma16, !10, !20}
!24 = !{void (i32 addrspace(1)*, i32 addrspace(2)*, i32)* @microInt32, !10, !25}
!25 = !{!26, !22, !14}
!26 = !{i32 0, !"air.buffer", !"air.location_index", i32 0, i32 1, !"air.read_write", !"air.address_space", i32 1, !"air.arg_type_size", i32 4, !"air.arg_type_align_size", i32 4, !"air.arg_type_name", !"uint", !"air.arg_name", !"out"}
!27 = !{void (%struct._texture_2d_t addrspace(1)*, %struct._sampler_t addrspace(2)*, float addrspace(1)*, i32 addrspace(2)*, <2 x i32>)* @microSample, !10, !28}
!28 = !{!29, !30, !31, !32, !33}
!29 = !{i32 0, !"air.texture", !"air.location_index", i32 0, i32 1, !"air.sample", !"air.arg_type_name", !"texture2d<float, sample>", !"air.arg_name", !"t"}
!30 = !{i32 1, !"air.sampler", !"air.location_index", i32 0, i32 1, !"air.arg_type_name", !"sampler", !"air.arg_name", !"s"}
!31 = !{i32 2, !"air.buffer", !"air.location_index", i32 0, i32 1, !"air.read_write", !"air.address_space", i32 1, !"air.arg_type_size", i32 4, !"air.arg_type_align_size", i32 4, !"air.arg_type_name", !"float", !"air.arg_name", !"out"}
!32 = !{i32 3, !"air.buffer", !"air.buffer_size", i32 4, !"air.location_index", i32 1, i32 1, !"air.read", !"air.address_space", i32 2, !"air.arg_type_size", i32 4, !"air.arg_type_align_size", i32 4, !"air.arg_type_name", !"uint", !"air.arg_name", !"w"}
!33 = !{i32 4, !"air.thread_position_in_grid", !"air.arg_type_name", !"uint2", !"air.arg_name", !"p"}
!34 = !{void (float addrspace(1)*, i32 addrspace(2)*, i32, i32)* @microTg, !10, !35}
!35 = !{!21, !22, !36, !37}
!36 = !{i32 2, !"air.thread_index_in_threadgroup", !"air.arg_type_name", !"uint", !"air.arg_name", !"l"}
!37 = !{i32 3, !"air.threadgroup_position_in_grid", !"air.arg_type_name", !"uint", !"air.arg_name", !"g"}
!38 = !{void (%"struct.metal::_atomic" addrspace(1)*, i32 addrspace(2)*, i32)* @microAtomic, !10, !39}
!39 = !{!40, !42, !14}
!40 = !{i32 0, !"air.buffer", !"air.location_index", i32 0, i32 1, !"air.read_write", !"air.address_space", i32 1, !"air.struct_type_info", !41, !"air.arg_type_size", i32 4, !"air.arg_type_align_size", i32 4, !"air.arg_type_name", !"metal::_atomic", !"air.arg_name", !"c"}
!41 = !{i32 0, i32 4, i32 0, !"uint", !"__s"}
!42 = !{i32 1, !"air.buffer", !"air.buffer_size", i32 4, !"air.location_index", i32 1, i32 1, !"air.read", !"air.address_space", i32 2, !"air.arg_type_size", i32 4, !"air.arg_type_align_size", i32 4, !"air.arg_type_name", !"uint", !"air.arg_name", !"spread"}
!43 = !{void (<4 x i32> addrspace(1)*, %"struct.metal::_atomic" addrspace(1)*, i32, i32)* @microSum, !10, !44}
!44 = !{!45, !46, !14, !47}
!45 = !{i32 0, !"air.buffer", !"air.location_index", i32 0, i32 1, !"air.read", !"air.address_space", i32 1, !"air.arg_type_size", i32 16, !"air.arg_type_align_size", i32 16, !"air.arg_type_name", !"uint4", !"air.arg_name", !"a"}
!46 = !{i32 1, !"air.buffer", !"air.location_index", i32 1, i32 1, !"air.read_write", !"air.address_space", i32 1, !"air.struct_type_info", !41, !"air.arg_type_size", i32 4, !"air.arg_type_align_size", i32 4, !"air.arg_type_name", !"metal::_atomic", !"air.arg_name", !"total"}
!47 = !{i32 3, !"air.thread_index_in_simdgroup", !"air.arg_type_name", !"uint", !"air.arg_name", !"lane"}
!48 = !{<{ <4 x float> }> (i32, <4 x float> addrspace(2)*)* @microVert, !49, !51}
!49 = !{!50}
!50 = !{!"air.position", !"air.arg_type_name", !"float4", !"air.arg_name", !"position"}
!51 = !{!52, !53}
!52 = !{i32 0, !"air.vertex_id", !"air.arg_type_name", !"uint", !"air.arg_name", !"vid"}
!53 = !{i32 1, !"air.buffer", !"air.buffer_size", i32 16, !"air.location_index", i32 0, i32 1, !"air.read", !"air.address_space", i32 2, !"air.arg_type_size", i32 16, !"air.arg_type_align_size", i32 16, !"air.arg_type_name", !"float4", !"air.arg_name", !"r"}
!54 = !{<{ <4 x float> }> (i32)* @microFull, !49, !55}
!55 = !{!52}
!56 = !{<4 x float> (<4 x float> addrspace(2)*)* @microFrag, !57, !59}
!57 = !{!58}
!58 = !{!"air.render_target", i32 0, i32 0, !"air.arg_type_name", !"float4"}
!59 = !{!60}
!60 = !{i32 0, !"air.buffer", !"air.buffer_size", i32 16, !"air.location_index", i32 0, i32 1, !"air.read", !"air.address_space", i32 2, !"air.arg_type_size", i32 16, !"air.arg_type_align_size", i32 16, !"air.arg_type_name", !"float4", !"air.arg_name", !"c"}
!61 = !{<4 x float> (<4 x float>, %struct._texture_2d_t addrspace(1)*)* @microFragTex, !57, !62}
!62 = !{!63, !64}
!63 = !{i32 0, !"air.position", !"air.center", !"air.no_perspective", !"air.arg_type_name", !"float4", !"air.arg_name", !"position", !"air.arg_unused"}
!64 = !{i32 1, !"air.texture", !"air.location_index", i32 0, i32 1, !"air.sample", !"air.arg_type_name", !"texture2d<float, sample>", !"air.arg_name", !"t"}
!65 = !{<4 x float> (<4 x float> addrspace(2)*)* @microSolid, !57, !59}
!66 = !{!"air.compile.denorms_disable"}
!67 = !{!"air.compile.fast_math_disable"}
!68 = !{!"air.compile.framebuffer_fetch_enable"}
!69 = !{!"Apple metal version 32023.883 (metalfe-32023.883)"}
!70 = !{i32 2, i32 8, i32 0}
!71 = !{!"Metal", i32 3, i32 2, i32 0}
!72 = !{!"/Users/ike/Downloads/air-corpus-r3/src/metaltest/micro.metal"}
!73 = !{!74, !74, i64 0}
!74 = !{!"int", !75, i64 0}
!75 = !{!"omnipotent char", !76, i64 0}
!76 = !{!"Simple C++ TBAA"}
!77 = !{!78}
!78 = distinct !{!78, !79, !"air-alias-scope-arg(1)"}
!79 = distinct !{!79, !"air-alias-scopes(microNop)"}
!80 = !{!81}
!81 = distinct !{!81, !79, !"air-alias-scope-arg(0)"}
!82 = !{!83}
!83 = distinct !{!83, !84, !"air-alias-scope-arg(1)"}
!84 = distinct !{!84, !"air-alias-scopes(microVert)"}
!85 = !{!75, !75, i64 0}
!86 = !{!87}
!87 = distinct !{!87, !88, !"air-alias-scope-arg(0)"}
!88 = distinct !{!88, !"air-alias-scopes(microFrag)"}
!89 = !{!90}
!90 = distinct !{!90, !91, !"air-alias-scope-arg(0)"}
!91 = distinct !{!91, !"air-alias-scopes(microCopy4)"}
!92 = !{!93}
!93 = distinct !{!93, !91, !"air-alias-scope-arg(1)"}
!94 = !{!95}
!95 = distinct !{!95, !96, !"air-alias-scope-arg(1)"}
!96 = distinct !{!96, !"air-alias-scopes(microFma32)"}
!97 = !{!98}
!98 = distinct !{!98, !96, !"air-alias-scope-arg(0)"}
!99 = !{!100, !100, i64 0}
!100 = !{!"float", !75, i64 0}
!101 = distinct !{!101, !102}
!102 = !{!"llvm.loop.mustprogress"}
!103 = !{!104}
!104 = distinct !{!104, !105, !"air-alias-scope-arg(1)"}
!105 = distinct !{!105, !"air-alias-scopes(microFma16)"}
!106 = !{!107}
!107 = distinct !{!107, !105, !"air-alias-scope-arg(0)"}
!108 = distinct !{!108, !102}
!109 = !{!110}
!110 = distinct !{!110, !111, !"air-alias-scope-arg(1)"}
!111 = distinct !{!111, !"air-alias-scopes(microInt32)"}
!112 = !{!113}
!113 = distinct !{!113, !111, !"air-alias-scope-arg(0)"}
!114 = distinct !{!114, !102}
!115 = !{!116}
!116 = distinct !{!116, !117, !"air-alias-scope-arg(3)"}
!117 = distinct !{!117, !"air-alias-scopes(microSample)"}
!118 = !{!119, !120, !121}
!119 = distinct !{!119, !117, !"air-alias-scope-textures"}
!120 = distinct !{!120, !117, !"air-alias-scope-samplers"}
!121 = distinct !{!121, !117, !"air-alias-scope-arg(2)"}
!122 = !{!121}
!123 = !{!119, !120, !116}
!124 = !{!119, !120}
!125 = !{!121, !116}
!126 = distinct !{!126, !102}
!127 = !{!128}
!128 = distinct !{!128, !129, !"air-alias-scope-arg(0)"}
!129 = distinct !{!129, !"air-alias-scopes(microSolid)"}
!130 = !{!131}
!131 = distinct !{!131, !132, !"air-alias-scope-arg(1)"}
!132 = distinct !{!132, !"air-alias-scopes(microTg)"}
!133 = !{!134}
!134 = distinct !{!134, !132, !"air-alias-scope-arg(0)"}
!135 = distinct !{!135, !102}
!136 = !{!137}
!137 = distinct !{!137, !138, !"air-alias-scope-arg(1)"}
!138 = distinct !{!138, !"air-alias-scopes(microAtomic)"}
!139 = !{!140}
!140 = distinct !{!140, !138, !"air-alias-scope-arg(0)"}
!141 = !{!142}
!142 = distinct !{!142, !143, !"air-alias-scope-arg(0)"}
!143 = distinct !{!143, !"air-alias-scopes(microSum)"}
!144 = !{!145}
!145 = distinct !{!145, !143, !"air-alias-scope-arg(1)"}
