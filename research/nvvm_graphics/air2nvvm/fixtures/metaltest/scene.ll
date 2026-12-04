; ModuleID = 'src/metaltest/scene.metal'
source_filename = "src/metaltest/scene.metal"
target datalayout = "e-p:64:64:64-i1:8:8-i8:8:8-i16:16:16-i32:32:32-i64:64:64-f32:32:32-f64:64:64-v16:16:16-v24:32:32-v32:32:32-v48:64:64-v64:64:64-v96:128:128-v128:128:128-v192:256:256-v256:256:256-v512:512:512-v1024:1024:1024-n8:16:32"
target triple = "air64_v28-apple-macosx26.0.0"

%struct.Params = type { i32, i32, i32, i32, float, i32, i32, i32 }
%struct.Obj = type { <4 x float>, <4 x float> }
%struct._texture_2d_t = type opaque
%struct._sampler_t = type opaque

@__air_sampler_state = internal addrspace(2) constant [2 x i64] [i64 34901797601020489, i64 0], align 8

; Function Attrs: mustprogress nofree nosync nounwind readnone willreturn
define <{ <4 x float>, <2 x float> }> @fullscreen(i32 noundef %0) local_unnamed_addr #0 {
  %2 = shl i32 %0, 1
  %3 = and i32 %2, 2
  %4 = tail call float @air.convert.f.f32.u.i32(i32 %3) #16
  %5 = insertelement <2 x float> undef, float %4, i64 0
  %6 = and i32 %0, 2
  %7 = tail call float @air.convert.f.f32.u.i32(i32 %6) #16
  %8 = insertelement <2 x float> %5, float %7, i64 1
  %9 = tail call <2 x float> @llvm.fmuladd.v2f32(<2 x float> %8, <2 x float> <float 2.000000e+00, float 2.000000e+00>, <2 x float> <float -1.000000e+00, float -1.000000e+00>)
  %10 = shufflevector <2 x float> %9, <2 x float> poison, <4 x i32> <i32 0, i32 1, i32 undef, i32 undef>
  %11 = shufflevector <4 x float> %10, <4 x float> <float poison, float poison, float 0.000000e+00, float 1.000000e+00>, <4 x i32> <i32 0, i32 1, i32 6, i32 7>
  %12 = insertvalue <{ <4 x float>, <2 x float> }> undef, <4 x float> %11, 0
  %13 = insertvalue <{ <4 x float>, <2 x float> }> %12, <2 x float> %8, 1
  ret <{ <4 x float>, <2 x float> }> %13
}

; Function Attrs: argmemonly mustprogress nocallback nofree nosync nounwind willreturn
declare void @llvm.lifetime.start.p0i8(i64 immarg, i8* nocapture) #1

; Function Attrs: mustprogress nofree nosync nounwind readnone willreturn
declare float @air.convert.f.f32.u.i32(i32) local_unnamed_addr #2

; Function Attrs: mustprogress nofree nosync nounwind readnone willreturn
declare float @air.convert.f.f32.s.i32(i32) local_unnamed_addr #2

; Function Attrs: mustprogress nocallback nofree nosync nounwind readnone speculatable willreturn
declare <2 x float> @llvm.fmuladd.v2f32(<2 x float>, <2 x float>, <2 x float>) #3

; Function Attrs: argmemonly mustprogress nocallback nofree nosync nounwind willreturn
declare void @llvm.lifetime.end.p0i8(i64 immarg, i8* nocapture) #1

; Function Attrs: mustprogress nofree nosync nounwind readnone willreturn
define float @_Z4bulbDv3_fj(<3 x float> noundef %0, i32 noundef %1) local_unnamed_addr #4 {
  %3 = icmp eq i32 %1, 0
  br i1 %3, label %58, label %4

4:                                                ; preds = %2, %29
  %5 = phi <3 x float> [ %55, %29 ], [ %0, %2 ]
  %6 = phi float [ %40, %29 ], [ 1.000000e+00, %2 ]
  %7 = phi i32 [ %56, %29 ], [ 0, %2 ]
  %8 = tail call float @air.dot.v3f32(<3 x float> %5, <3 x float> %5) #16
  %9 = bitcast float %8 to i32
  %10 = and i32 %9, 2147483647
  %11 = icmp eq i32 %10, 2139095040
  br i1 %11, label %12, label %17

12:                                               ; preds = %4
  %13 = fmul <3 x float> %5, <float 0x3BD0000000000000, float 0x3BD0000000000000, float 0x3BD0000000000000>
  %14 = tail call float @air.dot.v3f32(<3 x float> %13, <3 x float> %13) #16
  %15 = tail call float @air.sqrt.f32(float %14) #16
  %16 = fmul float %15, 0x4410000000000000
  br label %26

17:                                               ; preds = %4
  %18 = fcmp olt float %8, 0x3980000000000000
  br i1 %18, label %19, label %24

19:                                               ; preds = %17
  %20 = fmul <3 x float> %5, <float 0x43F0000000000000, float 0x43F0000000000000, float 0x43F0000000000000>
  %21 = tail call float @air.dot.v3f32(<3 x float> %20, <3 x float> %20) #16
  %22 = tail call float @air.sqrt.f32(float %21) #16
  %23 = fmul float %22, 0x3BF0000000000000
  br label %26

24:                                               ; preds = %17
  %25 = tail call float @air.sqrt.f32(float %8) #16
  br label %26

26:                                               ; preds = %12, %19, %24
  %27 = phi float [ %16, %12 ], [ %23, %19 ], [ %25, %24 ]
  %28 = fcmp ogt float %27, 2.500000e+00
  br i1 %28, label %58, label %29

29:                                               ; preds = %26
  %30 = tail call float @air.fmax.f32(float %27, float 0x3F1A36E2E0000000) #16
  %31 = extractelement <3 x float> %5, i64 2
  %32 = fdiv float %31, %30
  %33 = tail call float @air.clamp.f32(float %32, float -1.000000e+00, float 1.000000e+00) #16
  %34 = tail call float @air.acos.f32(float %33) #16
  %35 = extractelement <3 x float> %5, i64 1
  %36 = extractelement <3 x float> %5, i64 0
  %37 = tail call float @air.atan2.f32(float %35, float %36) #16
  %38 = tail call float @air.pow.f32(float %30, float 7.000000e+00) #16
  %39 = fmul float %38, 8.000000e+00
  %40 = tail call float @llvm.fmuladd.f32(float %39, float %6, float 1.000000e+00)
  %41 = fmul float %30, %38
  %42 = fmul float %34, 8.000000e+00
  %43 = fmul float %37, 8.000000e+00
  %44 = insertelement <3 x float> poison, float %41, i64 0
  %45 = shufflevector <3 x float> %44, <3 x float> poison, <3 x i32> zeroinitializer
  %46 = tail call float @air.sin.f32(float %42) #16
  %47 = tail call float @air.cos.f32(float %43) #16
  %48 = fmul float %46, %47
  %49 = insertelement <3 x float> undef, float %48, i64 0
  %50 = tail call float @air.sin.f32(float %43) #16
  %51 = fmul float %46, %50
  %52 = insertelement <3 x float> %49, float %51, i64 1
  %53 = tail call float @air.cos.f32(float %42) #16
  %54 = insertelement <3 x float> %52, float %53, i64 2
  %55 = tail call <3 x float> @llvm.fmuladd.v3f32(<3 x float> %45, <3 x float> %54, <3 x float> %0)
  %56 = add nuw i32 %7, 1
  %57 = icmp eq i32 %56, %1
  br i1 %57, label %58, label %4, !llvm.loop !64

58:                                               ; preds = %29, %26, %2
  %59 = phi float [ 1.000000e+00, %2 ], [ %40, %29 ], [ %6, %26 ]
  %60 = phi float [ 0.000000e+00, %2 ], [ %30, %29 ], [ %27, %26 ]
  %61 = tail call float @air.fmax.f32(float %60, float 0x3F1A36E2E0000000) #16
  %62 = tail call float @air.log.f32(float %61) #16
  %63 = fmul float %62, 5.000000e-01
  %64 = fmul float %60, %63
  %65 = tail call float @air.fmax.f32(float %59, float 0x3F1A36E2E0000000) #16
  %66 = fdiv float %64, %65
  ret float %66
}

; Function Attrs: mustprogress nocallback nofree nosync nounwind readnone speculatable willreturn
declare float @llvm.fmuladd.f32(float, float, float) #3

; Function Attrs: mustprogress nocallback nofree nosync nounwind readnone speculatable willreturn
declare <3 x float> @llvm.fmuladd.v3f32(<3 x float>, <3 x float>, <3 x float>) #3

; Function Attrs: convergent mustprogress nofree nosync nounwind readnone willreturn
define float @_Z5fieldDv3_fj(<3 x float> noundef %0, i32 noundef %1) local_unnamed_addr #5 {
  %3 = tail call float @_Z4bulbDv3_fj(<3 x float> noundef %0, i32 noundef %1) #17
  %4 = extractelement <3 x float> %0, i64 1
  %5 = fadd float %4, 0x3FF59999A0000000
  %6 = tail call float @air.fmin.f32(float %3, float %5) #16
  ret float %6
}

; Function Attrs: mustprogress nofree nosync nounwind readnone willreturn
define <3 x float> @_Z8normalAtDv3_fj(<3 x float> noundef %0, i32 noundef %1) local_unnamed_addr #4 {
  %3 = fadd <3 x float> %0, <float 0x3F589374C0000000, float 0.000000e+00, float 0.000000e+00>
  %4 = tail call float @_Z4bulbDv3_fj(<3 x float> noundef %3, i32 noundef %1) #18
  %5 = extractelement <3 x float> %3, i64 1
  %6 = fadd float %5, 0x3FF59999A0000000
  %7 = tail call float @air.fmin.f32(float %4, float %6) #16
  %8 = fadd <3 x float> %0, <float 0xBF589374C0000000, float -0.000000e+00, float -0.000000e+00>
  %9 = tail call float @_Z4bulbDv3_fj(<3 x float> noundef %8, i32 noundef %1) #18
  %10 = extractelement <3 x float> %8, i64 1
  %11 = fadd float %10, 0x3FF59999A0000000
  %12 = tail call float @air.fmin.f32(float %9, float %11) #16
  %13 = fsub float %7, %12
  %14 = insertelement <3 x float> undef, float %13, i64 0
  %15 = fadd <3 x float> %0, <float 0.000000e+00, float 0x3F589374C0000000, float 0.000000e+00>
  %16 = tail call float @_Z4bulbDv3_fj(<3 x float> noundef %15, i32 noundef %1) #18
  %17 = extractelement <3 x float> %15, i64 1
  %18 = fadd float %17, 0x3FF59999A0000000
  %19 = tail call float @air.fmin.f32(float %16, float %18) #16
  %20 = fadd <3 x float> %0, <float -0.000000e+00, float 0xBF589374C0000000, float -0.000000e+00>
  %21 = tail call float @_Z4bulbDv3_fj(<3 x float> noundef %20, i32 noundef %1) #18
  %22 = extractelement <3 x float> %20, i64 1
  %23 = fadd float %22, 0x3FF59999A0000000
  %24 = tail call float @air.fmin.f32(float %21, float %23) #16
  %25 = fsub float %19, %24
  %26 = insertelement <3 x float> %14, float %25, i64 1
  %27 = fadd <3 x float> %0, <float 0.000000e+00, float 0.000000e+00, float 0x3F589374C0000000>
  %28 = tail call float @_Z4bulbDv3_fj(<3 x float> noundef %27, i32 noundef %1) #18
  %29 = extractelement <3 x float> %27, i64 1
  %30 = fadd float %29, 0x3FF59999A0000000
  %31 = tail call float @air.fmin.f32(float %28, float %30) #16
  %32 = fadd <3 x float> %0, <float -0.000000e+00, float -0.000000e+00, float 0xBF589374C0000000>
  %33 = tail call float @_Z4bulbDv3_fj(<3 x float> noundef %32, i32 noundef %1) #18
  %34 = extractelement <3 x float> %32, i64 1
  %35 = fadd float %34, 0x3FF59999A0000000
  %36 = tail call float @air.fmin.f32(float %33, float %35) #16
  %37 = fsub float %31, %36
  %38 = insertelement <3 x float> %26, float %37, i64 2
  %39 = fadd <3 x float> %38, <float 0x3E45798EE0000000, float 0x3E45798EE0000000, float 0x3E45798EE0000000>
  %40 = bitcast <3 x float> %39 to <3 x i32>
  %41 = and <3 x i32> %40, <i32 2147483647, i32 2147483647, i32 2147483647>
  %42 = icmp eq <3 x i32> %41, <i32 2139095040, i32 2139095040, i32 2139095040>
  %43 = tail call i1 @air.any.v3i1(<3 x i1> %42) #16
  br i1 %43, label %76, label %44

44:                                               ; preds = %2
  %45 = tail call float @air.dot.v3f32(<3 x float> %39, <3 x float> %39) #16
  %46 = bitcast float %45 to i32
  %47 = and i32 %46, 2147483647
  %48 = icmp eq i32 %47, 2139095040
  br i1 %48, label %49, label %63

49:                                               ; preds = %44
  %50 = fmul <3 x float> %39, <float 0x3BD0000000000000, float 0x3BD0000000000000, float 0x3BD0000000000000>
  %51 = tail call float @air.dot.v3f32(<3 x float> %50, <3 x float> %50) #16
  %52 = bitcast float %51 to i32
  %53 = and i32 %52, 2147483647
  %54 = icmp eq i32 %53, 2139095040
  br i1 %54, label %55, label %69

55:                                               ; preds = %49
  %56 = bitcast <3 x float> %50 to <3 x i32>
  %57 = and <3 x i32> %56, <i32 2147483647, i32 2147483647, i32 2147483647>
  %58 = icmp eq <3 x i32> %57, <i32 2139095040, i32 2139095040, i32 2139095040>
  %59 = and <3 x i32> %56, <i32 -2147483648, i32 -2147483648, i32 -2147483648>
  %60 = select <3 x i1> %58, <3 x i32> <i32 1065353216, i32 1065353216, i32 1065353216>, <3 x i32> zeroinitializer
  %61 = or <3 x i32> %60, %59
  %62 = bitcast <3 x i32> %61 to <3 x float>
  br label %76

63:                                               ; preds = %44
  %64 = fcmp olt float %45, 0x3980000000000000
  br i1 %64, label %65, label %69

65:                                               ; preds = %63
  %66 = fmul <3 x float> %39, <float 0x43F0000000000000, float 0x43F0000000000000, float 0x43F0000000000000>
  %67 = tail call float @air.dot.v3f32(<3 x float> %66, <3 x float> %66) #16
  %68 = fcmp oeq float %67, 0.000000e+00
  br i1 %68, label %76, label %69

69:                                               ; preds = %65, %63, %49
  %70 = phi <3 x float> [ %50, %49 ], [ %66, %65 ], [ %39, %63 ]
  %71 = phi float [ %51, %49 ], [ %67, %65 ], [ %45, %63 ]
  %72 = tail call float @air.rsqrt.f32(float %71) #16
  %73 = insertelement <3 x float> poison, float %72, i64 0
  %74 = shufflevector <3 x float> %73, <3 x float> poison, <3 x i32> zeroinitializer
  %75 = fmul <3 x float> %70, %74
  br label %76

76:                                               ; preds = %2, %55, %69, %65
  %77 = phi <3 x float> [ %62, %55 ], [ %75, %69 ], [ %66, %65 ], [ <float 0x7FF8000000000000, float 0x7FF8000000000000, float 0x7FF8000000000000>, %2 ]
  ret <3 x float> %77
}

; Function Attrs: convergent mustprogress nofree nosync nounwind readnone willreturn
define <{ <4 x half>, <4 x half> }> @sceneFragment(<4 x float> %0, <2 x float> %1, %struct.Params addrspace(2)* nocapture noundef readonly align 4 dereferenceable(32) "air-buffer-no-alias" %2) local_unnamed_addr #6 {
  %4 = tail call <2 x float> @llvm.fmuladd.v2f32(<2 x float> %1, <2 x float> <float 2.000000e+00, float 2.000000e+00>, <2 x float> <float -1.000000e+00, float -1.000000e+00>)
  %5 = getelementptr inbounds %struct.Params, %struct.Params addrspace(2)* %2, i64 0, i32 0
  %6 = load i32, i32 addrspace(2)* %5, align 4, !tbaa !66, !alias.scope !72
  %7 = tail call float @air.convert.f.f32.u.i32(i32 %6) #16
  %8 = getelementptr inbounds %struct.Params, %struct.Params addrspace(2)* %2, i64 0, i32 1
  %9 = load i32, i32 addrspace(2)* %8, align 4, !tbaa !75, !alias.scope !72
  %10 = tail call float @air.convert.f.f32.u.i32(i32 %9) #16
  %11 = fdiv float %7, %10
  %12 = insertelement <2 x float> <float poison, float 1.000000e+00>, float %11, i64 0
  %13 = fmul <2 x float> %4, %12
  %14 = getelementptr inbounds %struct.Params, %struct.Params addrspace(2)* %2, i64 0, i32 4
  %15 = load float, float addrspace(2)* %14, align 4, !tbaa !76, !alias.scope !72
  %16 = fmul float %15, 0x3FD1EB8520000000
  %17 = tail call float @air.sin.f32(float %16) #16
  %18 = fmul float %17, 0x400D9999A0000000
  %19 = insertelement <3 x float> undef, float %18, i64 0
  %20 = fmul float %16, 2.000000e+00
  %21 = tail call float @air.sin.f32(float %20) #16
  %22 = tail call float @llvm.fmuladd.f32(float %21, float 0x3FC99999A0000000, float 0x3FE4CCCCC0000000)
  %23 = insertelement <3 x float> %19, float %22, i64 1
  %24 = tail call float @air.cos.f32(float %16) #16
  %25 = fmul float %24, 0x400D9999A0000000
  %26 = insertelement <3 x float> %23, float %25, i64 2
  %27 = fneg <3 x float> %26
  %28 = bitcast <3 x float> %27 to <3 x i32>
  %29 = and <3 x i32> %28, <i32 2147483647, i32 2147483647, i32 2147483647>
  %30 = icmp eq <3 x i32> %29, <i32 2139095040, i32 2139095040, i32 2139095040>
  %31 = tail call i1 @air.any.v3i1(<3 x i1> %30) #16
  br i1 %31, label %64, label %32

32:                                               ; preds = %3
  %33 = tail call float @air.dot.v3f32(<3 x float> %27, <3 x float> %27) #16
  %34 = bitcast float %33 to i32
  %35 = and i32 %34, 2147483647
  %36 = icmp eq i32 %35, 2139095040
  br i1 %36, label %37, label %51

37:                                               ; preds = %32
  %38 = fmul <3 x float> %26, <float 0xBBD0000000000000, float 0xBBD0000000000000, float 0xBBD0000000000000>
  %39 = tail call float @air.dot.v3f32(<3 x float> %38, <3 x float> %38) #16
  %40 = bitcast float %39 to i32
  %41 = and i32 %40, 2147483647
  %42 = icmp eq i32 %41, 2139095040
  br i1 %42, label %43, label %57

43:                                               ; preds = %37
  %44 = bitcast <3 x float> %38 to <3 x i32>
  %45 = and <3 x i32> %44, <i32 2147483647, i32 2147483647, i32 2147483647>
  %46 = icmp eq <3 x i32> %45, <i32 2139095040, i32 2139095040, i32 2139095040>
  %47 = and <3 x i32> %44, <i32 -2147483648, i32 -2147483648, i32 -2147483648>
  %48 = select <3 x i1> %46, <3 x i32> <i32 1065353216, i32 1065353216, i32 1065353216>, <3 x i32> zeroinitializer
  %49 = or <3 x i32> %48, %47
  %50 = bitcast <3 x i32> %49 to <3 x float>
  br label %64

51:                                               ; preds = %32
  %52 = fcmp olt float %33, 0x3980000000000000
  br i1 %52, label %53, label %57

53:                                               ; preds = %51
  %54 = fmul <3 x float> %26, <float 0xC3F0000000000000, float 0xC3F0000000000000, float 0xC3F0000000000000>
  %55 = tail call float @air.dot.v3f32(<3 x float> %54, <3 x float> %54) #16
  %56 = fcmp oeq float %55, 0.000000e+00
  br i1 %56, label %64, label %57

57:                                               ; preds = %53, %51, %37
  %58 = phi <3 x float> [ %38, %37 ], [ %54, %53 ], [ %27, %51 ]
  %59 = phi float [ %39, %37 ], [ %55, %53 ], [ %33, %51 ]
  %60 = tail call float @air.rsqrt.f32(float %59) #16
  %61 = insertelement <3 x float> poison, float %60, i64 0
  %62 = shufflevector <3 x float> %61, <3 x float> poison, <3 x i32> zeroinitializer
  %63 = fmul <3 x float> %58, %62
  br label %64

64:                                               ; preds = %3, %43, %57, %53
  %65 = phi <3 x float> [ %50, %43 ], [ %63, %57 ], [ %54, %53 ], [ <float 0x7FF8000000000000, float 0x7FF8000000000000, float 0x7FF8000000000000>, %3 ]
  %66 = extractelement <3 x float> %65, i64 1
  %67 = extractelement <3 x float> %65, i64 2
  %68 = fneg float %67
  %69 = tail call float @llvm.fmuladd.f32(float %66, float 0.000000e+00, float %68) #19
  %70 = insertelement <3 x float> undef, float %69, i64 0
  %71 = extractelement <3 x float> %65, i64 0
  %72 = fmul float %71, -0.000000e+00
  %73 = tail call float @llvm.fmuladd.f32(float %67, float 0.000000e+00, float %72) #19
  %74 = insertelement <3 x float> %70, float %73, i64 1
  %75 = fmul float %66, 0.000000e+00
  %76 = fsub float %71, %75
  %77 = insertelement <3 x float> %74, float %76, i64 2
  %78 = bitcast <3 x float> %77 to <3 x i32>
  %79 = and <3 x i32> %78, <i32 2147483647, i32 2147483647, i32 2147483647>
  %80 = icmp eq <3 x i32> %79, <i32 2139095040, i32 2139095040, i32 2139095040>
  %81 = tail call i1 @air.any.v3i1(<3 x i1> %80) #16
  br i1 %81, label %114, label %82

82:                                               ; preds = %64
  %83 = tail call float @air.dot.v3f32(<3 x float> %77, <3 x float> %77) #16
  %84 = bitcast float %83 to i32
  %85 = and i32 %84, 2147483647
  %86 = icmp eq i32 %85, 2139095040
  br i1 %86, label %87, label %101

87:                                               ; preds = %82
  %88 = fmul <3 x float> %77, <float 0x3BD0000000000000, float 0x3BD0000000000000, float 0x3BD0000000000000>
  %89 = tail call float @air.dot.v3f32(<3 x float> %88, <3 x float> %88) #16
  %90 = bitcast float %89 to i32
  %91 = and i32 %90, 2147483647
  %92 = icmp eq i32 %91, 2139095040
  br i1 %92, label %93, label %107

93:                                               ; preds = %87
  %94 = bitcast <3 x float> %88 to <3 x i32>
  %95 = and <3 x i32> %94, <i32 2147483647, i32 2147483647, i32 2147483647>
  %96 = icmp eq <3 x i32> %95, <i32 2139095040, i32 2139095040, i32 2139095040>
  %97 = and <3 x i32> %94, <i32 -2147483648, i32 -2147483648, i32 -2147483648>
  %98 = select <3 x i1> %96, <3 x i32> <i32 1065353216, i32 1065353216, i32 1065353216>, <3 x i32> zeroinitializer
  %99 = or <3 x i32> %98, %97
  %100 = bitcast <3 x i32> %99 to <3 x float>
  br label %114

101:                                              ; preds = %82
  %102 = fcmp olt float %83, 0x3980000000000000
  br i1 %102, label %103, label %107

103:                                              ; preds = %101
  %104 = fmul <3 x float> %77, <float 0x43F0000000000000, float 0x43F0000000000000, float 0x43F0000000000000>
  %105 = tail call float @air.dot.v3f32(<3 x float> %104, <3 x float> %104) #16
  %106 = fcmp oeq float %105, 0.000000e+00
  br i1 %106, label %114, label %107

107:                                              ; preds = %103, %101, %87
  %108 = phi <3 x float> [ %88, %87 ], [ %104, %103 ], [ %77, %101 ]
  %109 = phi float [ %89, %87 ], [ %105, %103 ], [ %83, %101 ]
  %110 = tail call float @air.rsqrt.f32(float %109) #16
  %111 = insertelement <3 x float> poison, float %110, i64 0
  %112 = shufflevector <3 x float> %111, <3 x float> poison, <3 x i32> zeroinitializer
  %113 = fmul <3 x float> %108, %112
  br label %114

114:                                              ; preds = %64, %93, %107, %103
  %115 = phi <3 x float> [ %100, %93 ], [ %113, %107 ], [ %104, %103 ], [ <float 0x7FF8000000000000, float 0x7FF8000000000000, float 0x7FF8000000000000>, %64 ]
  %116 = extractelement <3 x float> %115, i64 1
  %117 = extractelement <3 x float> %115, i64 2
  %118 = fneg float %66
  %119 = fmul float %117, %118
  %120 = tail call float @llvm.fmuladd.f32(float %116, float %67, float %119) #19
  %121 = insertelement <3 x float> undef, float %120, i64 0
  %122 = extractelement <3 x float> %115, i64 0
  %123 = fmul float %122, %68
  %124 = tail call float @llvm.fmuladd.f32(float %117, float %71, float %123) #19
  %125 = insertelement <3 x float> %121, float %124, i64 1
  %126 = fneg float %71
  %127 = fmul float %116, %126
  %128 = tail call float @llvm.fmuladd.f32(float %122, float %66, float %127) #19
  %129 = insertelement <3 x float> %125, float %128, i64 2
  %130 = shufflevector <2 x float> %13, <2 x float> undef, <3 x i32> zeroinitializer
  %131 = fmul <3 x float> %130, %115
  %132 = tail call <3 x float> @llvm.fmuladd.v3f32(<3 x float> %131, <3 x float> <float 0x3FE8F5C280000000, float 0x3FE8F5C280000000, float 0x3FE8F5C280000000>, <3 x float> %65)
  %133 = shufflevector <2 x float> %13, <2 x float> undef, <3 x i32> <i32 1, i32 1, i32 1>
  %134 = fmul <3 x float> %133, %129
  %135 = tail call <3 x float> @llvm.fmuladd.v3f32(<3 x float> %134, <3 x float> <float 0x3FE8F5C280000000, float 0x3FE8F5C280000000, float 0x3FE8F5C280000000>, <3 x float> %132)
  %136 = bitcast <3 x float> %135 to <3 x i32>
  %137 = and <3 x i32> %136, <i32 2147483647, i32 2147483647, i32 2147483647>
  %138 = icmp eq <3 x i32> %137, <i32 2139095040, i32 2139095040, i32 2139095040>
  %139 = tail call i1 @air.any.v3i1(<3 x i1> %138) #16
  br i1 %139, label %172, label %140

140:                                              ; preds = %114
  %141 = tail call float @air.dot.v3f32(<3 x float> %135, <3 x float> %135) #16
  %142 = bitcast float %141 to i32
  %143 = and i32 %142, 2147483647
  %144 = icmp eq i32 %143, 2139095040
  br i1 %144, label %145, label %159

145:                                              ; preds = %140
  %146 = fmul <3 x float> %135, <float 0x3BD0000000000000, float 0x3BD0000000000000, float 0x3BD0000000000000>
  %147 = tail call float @air.dot.v3f32(<3 x float> %146, <3 x float> %146) #16
  %148 = bitcast float %147 to i32
  %149 = and i32 %148, 2147483647
  %150 = icmp eq i32 %149, 2139095040
  br i1 %150, label %151, label %165

151:                                              ; preds = %145
  %152 = bitcast <3 x float> %146 to <3 x i32>
  %153 = and <3 x i32> %152, <i32 2147483647, i32 2147483647, i32 2147483647>
  %154 = icmp eq <3 x i32> %153, <i32 2139095040, i32 2139095040, i32 2139095040>
  %155 = and <3 x i32> %152, <i32 -2147483648, i32 -2147483648, i32 -2147483648>
  %156 = select <3 x i1> %154, <3 x i32> <i32 1065353216, i32 1065353216, i32 1065353216>, <3 x i32> zeroinitializer
  %157 = or <3 x i32> %156, %155
  %158 = bitcast <3 x i32> %157 to <3 x float>
  br label %172

159:                                              ; preds = %140
  %160 = fcmp olt float %141, 0x3980000000000000
  br i1 %160, label %161, label %165

161:                                              ; preds = %159
  %162 = fmul <3 x float> %135, <float 0x43F0000000000000, float 0x43F0000000000000, float 0x43F0000000000000>
  %163 = tail call float @air.dot.v3f32(<3 x float> %162, <3 x float> %162) #16
  %164 = fcmp oeq float %163, 0.000000e+00
  br i1 %164, label %172, label %165

165:                                              ; preds = %161, %159, %145
  %166 = phi <3 x float> [ %146, %145 ], [ %162, %161 ], [ %135, %159 ]
  %167 = phi float [ %147, %145 ], [ %163, %161 ], [ %141, %159 ]
  %168 = tail call float @air.rsqrt.f32(float %167) #16
  %169 = insertelement <3 x float> poison, float %168, i64 0
  %170 = shufflevector <3 x float> %169, <3 x float> poison, <3 x i32> zeroinitializer
  %171 = fmul <3 x float> %166, %170
  br label %172

172:                                              ; preds = %114, %151, %165, %161
  %173 = phi <3 x float> [ %158, %151 ], [ %171, %165 ], [ %162, %161 ], [ <float 0x7FF8000000000000, float 0x7FF8000000000000, float 0x7FF8000000000000>, %114 ]
  %174 = getelementptr inbounds %struct.Params, %struct.Params addrspace(2)* %2, i64 0, i32 2
  %175 = load i32, i32 addrspace(2)* %174, align 4, !tbaa !77, !alias.scope !72
  %176 = icmp eq i32 %175, 0
  br i1 %176, label %210, label %177

177:                                              ; preds = %172
  %178 = getelementptr inbounds %struct.Params, %struct.Params addrspace(2)* %2, i64 0, i32 3
  %179 = load i32, i32 addrspace(2)* %178, align 4, !tbaa !78, !alias.scope !72
  br label %180

180:                                              ; preds = %202, %177
  %181 = phi float [ 0.000000e+00, %177 ], [ %205, %202 ]
  %182 = phi float [ 0.000000e+00, %177 ], [ %195, %202 ]
  %183 = phi i8 [ 0, %177 ], [ %204, %202 ]
  %184 = phi i32 [ 0, %177 ], [ %207, %202 ]
  %185 = insertelement <3 x float> poison, float %181, i64 0
  %186 = shufflevector <3 x float> %185, <3 x float> poison, <3 x i32> zeroinitializer
  %187 = tail call <3 x float> @llvm.fmuladd.v3f32(<3 x float> %173, <3 x float> %186, <3 x float> %26)
  %188 = tail call float @_Z4bulbDv3_fj(<3 x float> noundef %187, i32 noundef %179) #18
  %189 = extractelement <3 x float> %187, i64 1
  %190 = fadd float %189, 0x3FF59999A0000000
  %191 = tail call float @air.fmin.f32(float %188, float %190) #16
  %192 = tail call float @air.fabs.f32(float %191) #16
  %193 = fmul float %192, -1.800000e+01
  %194 = tail call float @air.exp.f32(float %193) #16
  %195 = tail call float @llvm.fmuladd.f32(float %194, float 0x3F889374C0000000, float %182)
  %196 = fcmp olt float %191, 0x3F589374C0000000
  br i1 %196, label %202, label %197

197:                                              ; preds = %180
  %198 = fmul float %191, 0x3FE8F5C280000000
  %199 = tail call float @air.clamp.f32(float %198, float 0x3F50624DE0000000, float 0x3FDCCCCCC0000000) #16
  %200 = fadd float %181, %199
  %201 = fcmp ule float %200, 1.400000e+01
  br label %202

202:                                              ; preds = %197, %180
  %203 = phi i1 [ false, %180 ], [ %201, %197 ]
  %204 = phi i8 [ 1, %180 ], [ %183, %197 ]
  %205 = phi float [ %181, %180 ], [ %200, %197 ]
  %206 = xor i1 %203, true
  %207 = add nuw i32 %184, 1
  %208 = icmp eq i32 %207, %175
  %209 = select i1 %206, i1 true, i1 %208
  br i1 %209, label %210, label %180, !llvm.loop !79

210:                                              ; preds = %202, %172
  %211 = phi <3 x float> [ %26, %172 ], [ %187, %202 ]
  %212 = phi i8 [ 0, %172 ], [ %204, %202 ]
  %213 = phi float [ 0.000000e+00, %172 ], [ %195, %202 ]
  %214 = phi float [ 0.000000e+00, %172 ], [ %205, %202 ]
  %215 = extractelement <3 x float> %173, i64 1
  %216 = tail call float @air.fmax.f32(float %215, float 0.000000e+00) #16
  %217 = insertelement <3 x float> poison, float %216, i64 0
  %218 = shufflevector <3 x float> %217, <3 x float> poison, <3 x i32> zeroinitializer
  %219 = tail call <3 x float> @llvm.fmuladd.v3f32(<3 x float> %218, <3 x float> <float 0x3FA47AE140000000, float 0x3FB99999A0000000, float 0x3FC851EB80000000>, <3 x float> <float 0x3F926E9780000000, float 0x3FA0624DE0000000, float 0x3FB47AE140000000>)
  %220 = and i8 %212, 1
  %221 = icmp ne i8 %220, 0
  br i1 %221, label %222, label %410

222:                                              ; preds = %210
  %223 = getelementptr inbounds %struct.Params, %struct.Params addrspace(2)* %2, i64 0, i32 3
  %224 = load i32, i32 addrspace(2)* %223, align 4, !tbaa !78, !alias.scope !72
  %225 = tail call <3 x float> @_Z8normalAtDv3_fj(<3 x float> noundef %211, i32 noundef %224) #17
  %226 = tail call i1 @air.any.v3i1(<3 x i1> zeroinitializer) #16
  br i1 %226, label %249, label %227

227:                                              ; preds = %222
  %228 = tail call float @air.dot.v3f32(<3 x float> <float 0xBFE6666660000000, float 1.000000e+00, float 0x3FD99999A0000000>, <3 x float> <float 0xBFE6666660000000, float 1.000000e+00, float 0x3FD99999A0000000>) #16
  %229 = bitcast float %228 to i32
  %230 = and i32 %229, 2147483647
  %231 = icmp eq i32 %230, 2139095040
  br i1 %231, label %232, label %237

232:                                              ; preds = %227
  %233 = tail call float @air.dot.v3f32(<3 x float> <float 0xBBC6666660000000, float 0x3BD0000000000000, float 0x3BB99999A0000000>, <3 x float> <float 0xBBC6666660000000, float 0x3BD0000000000000, float 0x3BB99999A0000000>) #16
  %234 = bitcast float %233 to i32
  %235 = and i32 %234, 2147483647
  %236 = icmp eq i32 %235, 2139095040
  br i1 %236, label %249, label %242

237:                                              ; preds = %227
  %238 = fcmp olt float %228, 0x3980000000000000
  br i1 %238, label %239, label %242

239:                                              ; preds = %237
  %240 = tail call float @air.dot.v3f32(<3 x float> <float 0xC3E6666660000000, float 0x43F0000000000000, float 0x43D99999A0000000>, <3 x float> <float 0xC3E6666660000000, float 0x43F0000000000000, float 0x43D99999A0000000>) #16
  %241 = fcmp oeq float %240, 0.000000e+00
  br i1 %241, label %249, label %242

242:                                              ; preds = %239, %237, %232
  %243 = phi <3 x float> [ <float 0xBBC6666660000000, float 0x3BD0000000000000, float 0x3BB99999A0000000>, %232 ], [ <float 0xC3E6666660000000, float 0x43F0000000000000, float 0x43D99999A0000000>, %239 ], [ <float 0xBFE6666660000000, float 1.000000e+00, float 0x3FD99999A0000000>, %237 ]
  %244 = phi float [ %233, %232 ], [ %240, %239 ], [ %228, %237 ]
  %245 = tail call float @air.rsqrt.f32(float %244) #16
  %246 = insertelement <3 x float> poison, float %245, i64 0
  %247 = shufflevector <3 x float> %246, <3 x float> poison, <3 x i32> zeroinitializer
  %248 = fmul <3 x float> %243, %247
  br label %249

249:                                              ; preds = %222, %242, %232, %239
  %250 = phi <3 x float> [ %248, %242 ], [ <float -0.000000e+00, float 0.000000e+00, float 0.000000e+00>, %232 ], [ <float 0xC3E6666660000000, float 0x43F0000000000000, float 0x43D99999A0000000>, %239 ], [ <float 0x7FF8000000000000, float 0x7FF8000000000000, float 0x7FF8000000000000>, %222 ]
  %251 = tail call float @air.dot.v3f32(<3 x float> %225, <3 x float> %250) #16
  %252 = tail call float @air.fmax.f32(float %251, float 0.000000e+00) #16
  %253 = tail call <3 x float> @llvm.fmuladd.v3f32(<3 x float> %225, <3 x float> <float 0x3F70624DE0000000, float 0x3F70624DE0000000, float 0x3F70624DE0000000>, <3 x float> %211)
  br label %254

254:                                              ; preds = %254, %249
  %255 = phi i32 [ 0, %249 ], [ %272, %254 ]
  %256 = phi float [ 0x3F947AE140000000, %249 ], [ %270, %254 ]
  %257 = phi float [ 1.000000e+00, %249 ], [ %268, %254 ]
  %258 = insertelement <3 x float> poison, float %256, i64 0
  %259 = shufflevector <3 x float> %258, <3 x float> poison, <3 x i32> zeroinitializer
  %260 = tail call <3 x float> @llvm.fmuladd.v3f32(<3 x float> %250, <3 x float> %259, <3 x float> %253)
  %261 = tail call float @_Z4bulbDv3_fj(<3 x float> noundef %260, i32 noundef %224) #18
  %262 = extractelement <3 x float> %260, i64 1
  %263 = fadd float %262, 0x3FF59999A0000000
  %264 = tail call float @air.fmin.f32(float %261, float %263) #16
  %265 = tail call float @air.fmax.f32(float %264, float 0.000000e+00) #16
  %266 = fmul float %265, 1.200000e+01
  %267 = fdiv float %266, %256
  %268 = tail call float @air.fmin.f32(float %257, float %267) #16
  %269 = tail call float @air.clamp.f32(float %264, float 0x3F8EB851E0000000, float 0x3FD3333340000000) #16
  %270 = fadd float %256, %269
  %271 = fcmp ogt float %270, 4.000000e+00
  %272 = add nuw nsw i32 %255, 1
  %273 = icmp eq i32 %272, 24
  %274 = select i1 %271, i1 true, i1 %273
  br i1 %274, label %309, label %254, !llvm.loop !80

275:                                              ; preds = %309
  %276 = tail call float @air.clamp.f32(float %324, float 0x3FC3333340000000, float 1.000000e+00) #16
  %277 = tail call float @air.dot.v3f32(<3 x float> %211, <3 x float> %211) #16
  %278 = bitcast float %277 to i32
  %279 = and i32 %278, 2147483647
  %280 = icmp eq i32 %279, 2139095040
  br i1 %280, label %281, label %286

281:                                              ; preds = %275
  %282 = fmul <3 x float> %211, <float 0x3BD0000000000000, float 0x3BD0000000000000, float 0x3BD0000000000000>
  %283 = tail call float @air.dot.v3f32(<3 x float> %282, <3 x float> %282) #16
  %284 = tail call float @air.sqrt.f32(float %283) #16
  %285 = fmul float %284, 0x4410000000000000
  br label %295

286:                                              ; preds = %275
  %287 = fcmp olt float %277, 0x3980000000000000
  br i1 %287, label %288, label %293

288:                                              ; preds = %286
  %289 = fmul <3 x float> %211, <float 0x43F0000000000000, float 0x43F0000000000000, float 0x43F0000000000000>
  %290 = tail call float @air.dot.v3f32(<3 x float> %289, <3 x float> %289) #16
  %291 = tail call float @air.sqrt.f32(float %290) #16
  %292 = fmul float %291, 0x3BF0000000000000
  br label %295

293:                                              ; preds = %286
  %294 = tail call float @air.sqrt.f32(float %277) #16
  br label %295

295:                                              ; preds = %281, %288, %293
  %296 = phi float [ %285, %281 ], [ %292, %288 ], [ %294, %293 ]
  %297 = fmul float %296, 5.500000e+00
  %298 = insertelement <3 x float> poison, float %297, i64 0
  %299 = shufflevector <3 x float> %298, <3 x float> poison, <3 x i32> zeroinitializer
  %300 = fadd <3 x float> %299, <float 0.000000e+00, float 2.000000e+00, float 4.000000e+00>
  %301 = extractelement <3 x float> %211, i64 1
  %302 = fmul float %301, 3.000000e+00
  %303 = insertelement <3 x float> poison, float %302, i64 0
  %304 = shufflevector <3 x float> %303, <3 x float> poison, <3 x i32> zeroinitializer
  %305 = fadd <3 x float> %304, %300
  %306 = tail call <3 x float> @air.cos.v3f32(<3 x float> %305) #16
  %307 = tail call <3 x float> @llvm.fmuladd.v3f32(<3 x float> %306, <3 x float> <float 5.000000e-01, float 5.000000e-01, float 5.000000e-01>, <3 x float> <float 5.000000e-01, float 5.000000e-01, float 5.000000e-01>)
  %308 = fcmp olt float %301, 0xBFF570A3E0000000
  br i1 %308, label %327, label %341

309:                                              ; preds = %254, %309
  %310 = phi i32 [ %325, %309 ], [ 1, %254 ]
  %311 = phi float [ %324, %309 ], [ 1.000000e+00, %254 ]
  %312 = tail call float @air.convert.f.f32.u.i32(i32 %310) #16
  %313 = fmul float %312, 0x3FA1EB8520000000
  %314 = insertelement <3 x float> poison, float %313, i64 0
  %315 = shufflevector <3 x float> %314, <3 x float> poison, <3 x i32> zeroinitializer
  %316 = tail call <3 x float> @llvm.fmuladd.v3f32(<3 x float> %225, <3 x float> %315, <3 x float> %211)
  %317 = tail call float @_Z4bulbDv3_fj(<3 x float> noundef %316, i32 noundef %224) #18
  %318 = extractelement <3 x float> %316, i64 1
  %319 = fadd float %318, 0x3FF59999A0000000
  %320 = tail call float @air.fmin.f32(float %317, float %319) #16
  %321 = fsub float %313, %320
  %322 = tail call float @air.fmax.f32(float %321, float 0.000000e+00) #16
  %323 = fneg float %322
  %324 = tail call float @llvm.fmuladd.f32(float %323, float 0x3FF3333340000000, float %311)
  %325 = add nuw nsw i32 %310, 1
  %326 = icmp eq i32 %325, 5
  br i1 %326, label %275, label %309, !llvm.loop !81

327:                                              ; preds = %295
  %328 = extractelement <3 x float> %211, i64 0
  %329 = fmul float %328, 2.000000e+00
  %330 = tail call float @air.fract.f32(float %329) #16
  %331 = extractelement <3 x float> %211, i64 2
  %332 = fmul float %331, 2.000000e+00
  %333 = tail call float @air.fract.f32(float %332) #16
  %334 = fadd float %330, %333
  %335 = fcmp oge float %334, 5.000000e-01
  %336 = tail call float @air.convert.f.f32.u.i1(i1 %335) #16
  %337 = tail call float @llvm.fmuladd.f32(float %336, float 5.000000e-01, float 5.000000e-01)
  %338 = insertelement <3 x float> poison, float %337, i64 0
  %339 = shufflevector <3 x float> %338, <3 x float> poison, <3 x i32> zeroinitializer
  %340 = fmul <3 x float> %339, <float 0x3FB99999A0000000, float 0x3FC0A3D700000000, float 0x3FC99999A0000000>
  br label %341

341:                                              ; preds = %327, %295
  %342 = phi <3 x float> [ %340, %327 ], [ %307, %295 ]
  %343 = fsub <3 x float> %250, %173
  %344 = bitcast <3 x float> %343 to <3 x i32>
  %345 = and <3 x i32> %344, <i32 2147483647, i32 2147483647, i32 2147483647>
  %346 = icmp eq <3 x i32> %345, <i32 2139095040, i32 2139095040, i32 2139095040>
  %347 = tail call i1 @air.any.v3i1(<3 x i1> %346) #16
  br i1 %347, label %380, label %348

348:                                              ; preds = %341
  %349 = tail call float @air.dot.v3f32(<3 x float> %343, <3 x float> %343) #16
  %350 = bitcast float %349 to i32
  %351 = and i32 %350, 2147483647
  %352 = icmp eq i32 %351, 2139095040
  br i1 %352, label %353, label %367

353:                                              ; preds = %348
  %354 = fmul <3 x float> %343, <float 0x3BD0000000000000, float 0x3BD0000000000000, float 0x3BD0000000000000>
  %355 = tail call float @air.dot.v3f32(<3 x float> %354, <3 x float> %354) #16
  %356 = bitcast float %355 to i32
  %357 = and i32 %356, 2147483647
  %358 = icmp eq i32 %357, 2139095040
  br i1 %358, label %359, label %373

359:                                              ; preds = %353
  %360 = bitcast <3 x float> %354 to <3 x i32>
  %361 = and <3 x i32> %360, <i32 2147483647, i32 2147483647, i32 2147483647>
  %362 = icmp eq <3 x i32> %361, <i32 2139095040, i32 2139095040, i32 2139095040>
  %363 = and <3 x i32> %360, <i32 -2147483648, i32 -2147483648, i32 -2147483648>
  %364 = select <3 x i1> %362, <3 x i32> <i32 1065353216, i32 1065353216, i32 1065353216>, <3 x i32> zeroinitializer
  %365 = or <3 x i32> %364, %363
  %366 = bitcast <3 x i32> %365 to <3 x float>
  br label %380

367:                                              ; preds = %348
  %368 = fcmp olt float %349, 0x3980000000000000
  br i1 %368, label %369, label %373

369:                                              ; preds = %367
  %370 = fmul <3 x float> %343, <float 0x43F0000000000000, float 0x43F0000000000000, float 0x43F0000000000000>
  %371 = tail call float @air.dot.v3f32(<3 x float> %370, <3 x float> %370) #16
  %372 = fcmp oeq float %371, 0.000000e+00
  br i1 %372, label %380, label %373

373:                                              ; preds = %369, %367, %353
  %374 = phi <3 x float> [ %354, %353 ], [ %370, %369 ], [ %343, %367 ]
  %375 = phi float [ %355, %353 ], [ %371, %369 ], [ %349, %367 ]
  %376 = tail call float @air.rsqrt.f32(float %375) #16
  %377 = insertelement <3 x float> poison, float %376, i64 0
  %378 = shufflevector <3 x float> %377, <3 x float> poison, <3 x i32> zeroinitializer
  %379 = fmul <3 x float> %374, %378
  br label %380

380:                                              ; preds = %341, %359, %373, %369
  %381 = phi <3 x float> [ %366, %359 ], [ %379, %373 ], [ %370, %369 ], [ <float 0x7FF8000000000000, float 0x7FF8000000000000, float 0x7FF8000000000000>, %341 ]
  %382 = tail call float @air.dot.v3f32(<3 x float> %225, <3 x float> %381) #16
  %383 = tail call float @air.fmax.f32(float %382, float 0.000000e+00) #16
  %384 = tail call float @air.pow.f32(float %383, float 4.800000e+01) #16
  %385 = fmul float %252, 0x3FF99999A0000000
  %386 = tail call float @llvm.fmuladd.f32(float %385, float %268, float 0x3FC70A3D80000000)
  %387 = insertelement <3 x float> poison, float %386, i64 0
  %388 = shufflevector <3 x float> %387, <3 x float> poison, <3 x i32> zeroinitializer
  %389 = fmul <3 x float> %388, %342
  %390 = insertelement <3 x float> poison, float %276, i64 0
  %391 = shufflevector <3 x float> %390, <3 x float> poison, <3 x i32> zeroinitializer
  %392 = fmul float %384, 0x3FFCCCCCC0000000
  %393 = insertelement <3 x float> poison, float %392, i64 0
  %394 = shufflevector <3 x float> %393, <3 x float> poison, <3 x i32> zeroinitializer
  %395 = tail call <3 x float> @llvm.fmuladd.v3f32(<3 x float> %389, <3 x float> %391, <3 x float> %394)
  %396 = fneg <3 x float> %173
  %397 = tail call float @air.dot.v3f32(<3 x float> %225, <3 x float> %396) #16
  %398 = tail call float @air.fmax.f32(float %397, float 0.000000e+00) #16
  %399 = fsub float 1.000000e+00, %398
  %400 = tail call float @air.pow.f32(float %399, float 3.000000e+00) #16
  %401 = insertelement <3 x float> poison, float %400, i64 0
  %402 = shufflevector <3 x float> %401, <3 x float> poison, <3 x i32> zeroinitializer
  %403 = tail call <3 x float> @llvm.fmuladd.v3f32(<3 x float> %402, <3 x float> <float 0x3FB99999A0000000, float 0x3FDAE147A0000000, float 0x3FE6666660000000>, <3 x float> %395)
  %404 = fmul float %214, 0xBFA70A3D80000000
  %405 = tail call float @air.exp.f32(float %404) #16
  %406 = fsub float 1.000000e+00, %405
  %407 = insertelement <3 x float> poison, float %406, i64 0
  %408 = shufflevector <3 x float> %407, <3 x float> poison, <3 x i32> zeroinitializer
  %409 = tail call <3 x float> @air.mix.v3f32(<3 x float> %403, <3 x float> <float 0x3FA1EB8520000000, float 0x3FA99999A0000000, float 0x3FB99999A0000000>, <3 x float> %408) #16
  br label %410

410:                                              ; preds = %380, %210
  %411 = phi <3 x float> [ %225, %380 ], [ zeroinitializer, %210 ]
  %412 = phi <3 x float> [ %409, %380 ], [ %219, %210 ]
  br i1 %221, label %413, label %417

413:                                              ; preds = %410
  %414 = fdiv float %214, 1.400000e+01
  %415 = tail call float @air.clamp.f32(float %414, float 0.000000e+00, float 1.000000e+00) #16
  %416 = fptrunc float %415 to half
  br label %417

417:                                              ; preds = %410, %413
  %418 = phi half [ %416, %413 ], [ 0xH3C00, %410 ]
  %419 = tail call <3 x float> @llvm.fmuladd.v3f32(<3 x float> %411, <3 x float> <float 5.000000e-01, float 5.000000e-01, float 5.000000e-01>, <3 x float> <float 5.000000e-01, float 5.000000e-01, float 5.000000e-01>)
  %420 = tail call <3 x half> @air.convert.f.v3f16.f.v3f32(<3 x float> %419) #16
  %421 = shufflevector <3 x half> %420, <3 x half> poison, <4 x i32> <i32 0, i32 1, i32 2, i32 undef>
  %422 = insertelement <3 x float> poison, float %213, i64 0
  %423 = shufflevector <3 x float> %422, <3 x float> poison, <3 x i32> zeroinitializer
  %424 = tail call <3 x float> @llvm.fmuladd.v3f32(<3 x float> %423, <3 x float> <float 0x3FC0A3D700000000, float 0x3FE19999A0000000, float 1.000000e+00>, <3 x float> %412)
  %425 = tail call <3 x half> @air.convert.f.v3f16.f.v3f32(<3 x float> %424) #16
  %426 = shufflevector <3 x half> %425, <3 x half> poison, <4 x i32> <i32 0, i32 1, i32 2, i32 undef>
  %427 = insertelement <4 x half> %426, half 0xH3C00, i64 3
  %428 = insertelement <4 x half> %421, half %418, i64 3
  %429 = insertvalue <{ <4 x half>, <4 x half> }> undef, <4 x half> %427, 0
  %430 = insertvalue <{ <4 x half>, <4 x half> }> %429, <4 x half> %428, 1
  ret <{ <4 x half>, <4 x half> }> %430
}

; Function Attrs: mustprogress nofree nosync nounwind readnone willreturn
declare <3 x half> @air.convert.f.v3f16.f.v3f32(<3 x float>) local_unnamed_addr #2

; Function Attrs: argmemonly mustprogress nofree nosync nounwind willreturn writeonly
define void @animate(%struct.Obj addrspace(1)* nocapture noundef writeonly "air-buffer-no-alias" %0, %struct.Params addrspace(2)* nocapture noundef readonly align 4 dereferenceable(32) "air-buffer-no-alias" %1, i32 noundef %2) local_unnamed_addr #7 {
  %4 = getelementptr inbounds %struct.Params, %struct.Params addrspace(2)* %1, i64 0, i32 5
  %5 = load i32, i32 addrspace(2)* %4, align 4, !tbaa !82, !alias.scope !83, !noalias !86
  %6 = icmp ugt i32 %5, %2
  br i1 %6, label %7, label %40

7:                                                ; preds = %3
  %8 = tail call float @air.convert.f.f32.u.i32(i32 %2) #16
  %9 = getelementptr inbounds %struct.Params, %struct.Params addrspace(2)* %1, i64 0, i32 4
  %10 = load float, float addrspace(2)* %9, align 4, !tbaa !76, !alias.scope !83, !noalias !86
  %11 = fmul float %10, 0x3FCD70A3E0000000
  %12 = tail call float @llvm.fmuladd.f32(float %8, float 0x4003331FC0000000, float %11)
  %13 = urem i32 %2, 19
  %14 = tail call float @air.convert.f.f32.u.i32(i32 %13) #16
  %15 = tail call float @llvm.fmuladd.f32(float %14, float 0x3FB3333340000000, float 0x3FF7333340000000)
  %16 = tail call float @air.cos.f32(float %12) #16
  %17 = fmul float %16, %15
  %18 = insertelement <4 x float> undef, float %17, i64 0
  %19 = fmul float %12, 0x3FFB333340000000
  %20 = tail call float @air.sin.f32(float %19) #16
  %21 = fmul float %20, 0x3FECCCCCC0000000
  %22 = insertelement <4 x float> %18, float %21, i64 1
  %23 = tail call float @air.sin.f32(float %12) #16
  %24 = fmul float %15, %23
  %25 = insertelement <4 x float> %22, float %24, i64 2
  %26 = urem i32 %2, 7
  %27 = tail call float @air.convert.f.f32.u.i32(i32 %26) #16
  %28 = tail call float @llvm.fmuladd.f32(float %27, float 0x3F826E9780000000, float 0x3F999999A0000000)
  %29 = insertelement <4 x float> %25, float %28, i64 3
  %30 = zext i32 %2 to i64
  %31 = getelementptr inbounds %struct.Obj, %struct.Obj addrspace(1)* %0, i64 %30, i32 0
  store <4 x float> %29, <4 x float> addrspace(1)* %31, align 16, !tbaa !88, !alias.scope !86, !noalias !83
  %32 = insertelement <3 x float> poison, float %12, i64 0
  %33 = shufflevector <3 x float> %32, <3 x float> poison, <3 x i32> zeroinitializer
  %34 = fadd <3 x float> %33, <float 0.000000e+00, float 2.000000e+00, float 4.000000e+00>
  %35 = tail call <3 x float> @air.cos.v3f32(<3 x float> %34) #16
  %36 = tail call <3 x float> @llvm.fmuladd.v3f32(<3 x float> %35, <3 x float> <float 5.000000e-01, float 5.000000e-01, float 5.000000e-01>, <3 x float> <float 5.000000e-01, float 5.000000e-01, float 5.000000e-01>)
  %37 = shufflevector <3 x float> %36, <3 x float> poison, <4 x i32> <i32 0, i32 1, i32 2, i32 undef>
  %38 = insertelement <4 x float> %37, float 1.000000e+00, i64 3
  %39 = getelementptr inbounds %struct.Obj, %struct.Obj addrspace(1)* %0, i64 %30, i32 1
  store <4 x float> %38, <4 x float> addrspace(1)* %39, align 16, !tbaa !88, !alias.scope !86, !noalias !83
  br label %40

40:                                               ; preds = %3, %7
  ret void
}

; Function Attrs: argmemonly mustprogress nofree nosync nounwind readonly willreturn
define <{ <4 x float>, <3 x float>, <3 x float> }> @geometry(i32 noundef %0, i32 noundef %1, %struct.Obj addrspace(1)* nocapture noundef readonly "air-buffer-no-alias" %2, %struct.Params addrspace(2)* nocapture noundef readonly align 4 dereferenceable(32) "air-buffer-no-alias" %3) local_unnamed_addr #8 {
  %5 = alloca [8 x <3 x float>], align 16
  %6 = alloca [36 x i32], align 4
  %7 = bitcast [8 x <3 x float>]* %5 to i8*
  call void @llvm.lifetime.start.p0i8(i64 128, i8* nonnull %7) #19
  %8 = getelementptr inbounds [8 x <3 x float>], [8 x <3 x float>]* %5, i64 0, i64 0
  store <3 x float> <float -1.000000e+00, float -1.000000e+00, float -1.000000e+00>, <3 x float>* %8, align 16
  %9 = getelementptr inbounds [8 x <3 x float>], [8 x <3 x float>]* %5, i64 0, i64 1
  store <3 x float> <float 1.000000e+00, float -1.000000e+00, float -1.000000e+00>, <3 x float>* %9, align 16
  %10 = getelementptr inbounds [8 x <3 x float>], [8 x <3 x float>]* %5, i64 0, i64 2
  store <3 x float> <float 1.000000e+00, float 1.000000e+00, float -1.000000e+00>, <3 x float>* %10, align 16
  %11 = getelementptr inbounds [8 x <3 x float>], [8 x <3 x float>]* %5, i64 0, i64 3
  store <3 x float> <float -1.000000e+00, float 1.000000e+00, float -1.000000e+00>, <3 x float>* %11, align 16
  %12 = getelementptr inbounds [8 x <3 x float>], [8 x <3 x float>]* %5, i64 0, i64 4
  store <3 x float> <float -1.000000e+00, float -1.000000e+00, float 1.000000e+00>, <3 x float>* %12, align 16
  %13 = getelementptr inbounds [8 x <3 x float>], [8 x <3 x float>]* %5, i64 0, i64 5
  store <3 x float> <float 1.000000e+00, float -1.000000e+00, float 1.000000e+00>, <3 x float>* %13, align 16
  %14 = getelementptr inbounds [8 x <3 x float>], [8 x <3 x float>]* %5, i64 0, i64 6
  store <3 x float> <float 1.000000e+00, float 1.000000e+00, float 1.000000e+00>, <3 x float>* %14, align 16
  %15 = getelementptr inbounds [8 x <3 x float>], [8 x <3 x float>]* %5, i64 0, i64 7
  store <3 x float> <float -1.000000e+00, float 1.000000e+00, float 1.000000e+00>, <3 x float>* %15, align 16
  %16 = bitcast [36 x i32]* %6 to i8*
  call void @llvm.lifetime.start.p0i8(i64 144, i8* nonnull %16) #19
  %17 = getelementptr inbounds [36 x i32], [36 x i32]* %6, i64 0, i64 0
  store i32 0, i32* %17, align 4
  %18 = getelementptr inbounds [36 x i32], [36 x i32]* %6, i64 0, i64 1
  store i32 2, i32* %18, align 4
  %19 = getelementptr inbounds [36 x i32], [36 x i32]* %6, i64 0, i64 2
  store i32 1, i32* %19, align 4
  %20 = getelementptr inbounds [36 x i32], [36 x i32]* %6, i64 0, i64 3
  store i32 0, i32* %20, align 4
  %21 = getelementptr inbounds [36 x i32], [36 x i32]* %6, i64 0, i64 4
  store i32 3, i32* %21, align 4
  %22 = getelementptr inbounds [36 x i32], [36 x i32]* %6, i64 0, i64 5
  store i32 2, i32* %22, align 4
  %23 = getelementptr inbounds [36 x i32], [36 x i32]* %6, i64 0, i64 6
  store i32 4, i32* %23, align 4
  %24 = getelementptr inbounds [36 x i32], [36 x i32]* %6, i64 0, i64 7
  store i32 5, i32* %24, align 4
  %25 = getelementptr inbounds [36 x i32], [36 x i32]* %6, i64 0, i64 8
  store i32 6, i32* %25, align 4
  %26 = getelementptr inbounds [36 x i32], [36 x i32]* %6, i64 0, i64 9
  store i32 4, i32* %26, align 4
  %27 = getelementptr inbounds [36 x i32], [36 x i32]* %6, i64 0, i64 10
  store i32 6, i32* %27, align 4
  %28 = getelementptr inbounds [36 x i32], [36 x i32]* %6, i64 0, i64 11
  store i32 7, i32* %28, align 4
  %29 = getelementptr inbounds [36 x i32], [36 x i32]* %6, i64 0, i64 12
  store i32 0, i32* %29, align 4
  %30 = getelementptr inbounds [36 x i32], [36 x i32]* %6, i64 0, i64 13
  store i32 1, i32* %30, align 4
  %31 = getelementptr inbounds [36 x i32], [36 x i32]* %6, i64 0, i64 14
  store i32 5, i32* %31, align 4
  %32 = getelementptr inbounds [36 x i32], [36 x i32]* %6, i64 0, i64 15
  store i32 0, i32* %32, align 4
  %33 = getelementptr inbounds [36 x i32], [36 x i32]* %6, i64 0, i64 16
  store i32 5, i32* %33, align 4
  %34 = getelementptr inbounds [36 x i32], [36 x i32]* %6, i64 0, i64 17
  store i32 4, i32* %34, align 4
  %35 = getelementptr inbounds [36 x i32], [36 x i32]* %6, i64 0, i64 18
  store i32 3, i32* %35, align 4
  %36 = getelementptr inbounds [36 x i32], [36 x i32]* %6, i64 0, i64 19
  store i32 7, i32* %36, align 4
  %37 = getelementptr inbounds [36 x i32], [36 x i32]* %6, i64 0, i64 20
  store i32 6, i32* %37, align 4
  %38 = getelementptr inbounds [36 x i32], [36 x i32]* %6, i64 0, i64 21
  store i32 3, i32* %38, align 4
  %39 = getelementptr inbounds [36 x i32], [36 x i32]* %6, i64 0, i64 22
  store i32 6, i32* %39, align 4
  %40 = getelementptr inbounds [36 x i32], [36 x i32]* %6, i64 0, i64 23
  store i32 2, i32* %40, align 4
  %41 = getelementptr inbounds [36 x i32], [36 x i32]* %6, i64 0, i64 24
  store i32 0, i32* %41, align 4
  %42 = getelementptr inbounds [36 x i32], [36 x i32]* %6, i64 0, i64 25
  store i32 4, i32* %42, align 4
  %43 = getelementptr inbounds [36 x i32], [36 x i32]* %6, i64 0, i64 26
  store i32 7, i32* %43, align 4
  %44 = getelementptr inbounds [36 x i32], [36 x i32]* %6, i64 0, i64 27
  store i32 0, i32* %44, align 4
  %45 = getelementptr inbounds [36 x i32], [36 x i32]* %6, i64 0, i64 28
  store i32 7, i32* %45, align 4
  %46 = getelementptr inbounds [36 x i32], [36 x i32]* %6, i64 0, i64 29
  store i32 3, i32* %46, align 4
  %47 = getelementptr inbounds [36 x i32], [36 x i32]* %6, i64 0, i64 30
  store i32 1, i32* %47, align 4
  %48 = getelementptr inbounds [36 x i32], [36 x i32]* %6, i64 0, i64 31
  store i32 2, i32* %48, align 4
  %49 = getelementptr inbounds [36 x i32], [36 x i32]* %6, i64 0, i64 32
  store i32 6, i32* %49, align 4
  %50 = getelementptr inbounds [36 x i32], [36 x i32]* %6, i64 0, i64 33
  store i32 1, i32* %50, align 4
  %51 = getelementptr inbounds [36 x i32], [36 x i32]* %6, i64 0, i64 34
  store i32 6, i32* %51, align 4
  %52 = getelementptr inbounds [36 x i32], [36 x i32]* %6, i64 0, i64 35
  store i32 5, i32* %52, align 4
  %53 = urem i32 %0, 36
  %54 = zext i32 %53 to i64
  %55 = getelementptr inbounds [36 x i32], [36 x i32]* %6, i64 0, i64 %54
  %56 = load i32, i32* %55, align 4, !tbaa !89
  %57 = zext i32 %56 to i64
  %58 = getelementptr inbounds [8 x <3 x float>], [8 x <3 x float>]* %5, i64 0, i64 %57
  %59 = load <3 x float>, <3 x float>* %58, align 16, !tbaa !88
  %60 = bitcast <3 x float> %59 to <3 x i32>
  %61 = and <3 x i32> %60, <i32 2147483647, i32 2147483647, i32 2147483647>
  %62 = icmp eq <3 x i32> %61, <i32 2139095040, i32 2139095040, i32 2139095040>
  %63 = tail call i1 @air.any.v3i1(<3 x i1> %62) #16
  br i1 %63, label %96, label %64

64:                                               ; preds = %4
  %65 = tail call float @air.dot.v3f32(<3 x float> %59, <3 x float> %59) #16
  %66 = bitcast float %65 to i32
  %67 = and i32 %66, 2147483647
  %68 = icmp eq i32 %67, 2139095040
  br i1 %68, label %69, label %83

69:                                               ; preds = %64
  %70 = fmul <3 x float> %59, <float 0x3BD0000000000000, float 0x3BD0000000000000, float 0x3BD0000000000000>
  %71 = tail call float @air.dot.v3f32(<3 x float> %70, <3 x float> %70) #16
  %72 = bitcast float %71 to i32
  %73 = and i32 %72, 2147483647
  %74 = icmp eq i32 %73, 2139095040
  br i1 %74, label %75, label %89

75:                                               ; preds = %69
  %76 = bitcast <3 x float> %70 to <3 x i32>
  %77 = and <3 x i32> %76, <i32 2147483647, i32 2147483647, i32 2147483647>
  %78 = icmp eq <3 x i32> %77, <i32 2139095040, i32 2139095040, i32 2139095040>
  %79 = and <3 x i32> %76, <i32 -2147483648, i32 -2147483648, i32 -2147483648>
  %80 = select <3 x i1> %78, <3 x i32> <i32 1065353216, i32 1065353216, i32 1065353216>, <3 x i32> zeroinitializer
  %81 = or <3 x i32> %80, %79
  %82 = bitcast <3 x i32> %81 to <3 x float>
  br label %96

83:                                               ; preds = %64
  %84 = fcmp olt float %65, 0x3980000000000000
  br i1 %84, label %85, label %89

85:                                               ; preds = %83
  %86 = fmul <3 x float> %59, <float 0x43F0000000000000, float 0x43F0000000000000, float 0x43F0000000000000>
  %87 = tail call float @air.dot.v3f32(<3 x float> %86, <3 x float> %86) #16
  %88 = fcmp oeq float %87, 0.000000e+00
  br i1 %88, label %96, label %89

89:                                               ; preds = %85, %83, %69
  %90 = phi <3 x float> [ %70, %69 ], [ %86, %85 ], [ %59, %83 ]
  %91 = phi float [ %71, %69 ], [ %87, %85 ], [ %65, %83 ]
  %92 = tail call float @air.rsqrt.f32(float %91) #16
  %93 = insertelement <3 x float> poison, float %92, i64 0
  %94 = shufflevector <3 x float> %93, <3 x float> poison, <3 x i32> zeroinitializer
  %95 = fmul <3 x float> %90, %94
  br label %96

96:                                               ; preds = %4, %75, %89, %85
  %97 = phi <3 x float> [ %82, %75 ], [ %95, %89 ], [ %86, %85 ], [ <float 0x7FF8000000000000, float 0x7FF8000000000000, float 0x7FF8000000000000>, %4 ]
  %98 = zext i32 %1 to i64
  %99 = getelementptr inbounds %struct.Obj, %struct.Obj addrspace(1)* %2, i64 %98, i32 0
  %100 = load <4 x float>, <4 x float> addrspace(1)* %99, align 16, !alias.scope !90, !noalias !93
  %101 = getelementptr inbounds %struct.Params, %struct.Params addrspace(2)* %3, i64 0, i32 4
  %102 = load float, float addrspace(2)* %101, align 4, !tbaa !76, !alias.scope !93, !noalias !90
  %103 = fmul float %102, 0x3FD1EB8520000000
  %104 = tail call float @air.sin.f32(float %103) #16
  %105 = fmul float %104, 0x400D9999A0000000
  %106 = insertelement <3 x float> undef, float %105, i64 0
  %107 = fmul float %103, 2.000000e+00
  %108 = tail call float @air.sin.f32(float %107) #16
  %109 = tail call float @llvm.fmuladd.f32(float %108, float 0x3FC99999A0000000, float 0x3FE4CCCCC0000000)
  %110 = insertelement <3 x float> %106, float %109, i64 1
  %111 = tail call float @air.cos.f32(float %103) #16
  %112 = fmul float %111, 0x400D9999A0000000
  %113 = insertelement <3 x float> %110, float %112, i64 2
  %114 = fneg <3 x float> %113
  %115 = bitcast <3 x float> %114 to <3 x i32>
  %116 = and <3 x i32> %115, <i32 2147483647, i32 2147483647, i32 2147483647>
  %117 = icmp eq <3 x i32> %116, <i32 2139095040, i32 2139095040, i32 2139095040>
  %118 = tail call i1 @air.any.v3i1(<3 x i1> %117) #16
  br i1 %118, label %151, label %119

119:                                              ; preds = %96
  %120 = tail call float @air.dot.v3f32(<3 x float> %114, <3 x float> %114) #16
  %121 = bitcast float %120 to i32
  %122 = and i32 %121, 2147483647
  %123 = icmp eq i32 %122, 2139095040
  br i1 %123, label %124, label %138

124:                                              ; preds = %119
  %125 = fmul <3 x float> %113, <float 0xBBD0000000000000, float 0xBBD0000000000000, float 0xBBD0000000000000>
  %126 = tail call float @air.dot.v3f32(<3 x float> %125, <3 x float> %125) #16
  %127 = bitcast float %126 to i32
  %128 = and i32 %127, 2147483647
  %129 = icmp eq i32 %128, 2139095040
  br i1 %129, label %130, label %144

130:                                              ; preds = %124
  %131 = bitcast <3 x float> %125 to <3 x i32>
  %132 = and <3 x i32> %131, <i32 2147483647, i32 2147483647, i32 2147483647>
  %133 = icmp eq <3 x i32> %132, <i32 2139095040, i32 2139095040, i32 2139095040>
  %134 = and <3 x i32> %131, <i32 -2147483648, i32 -2147483648, i32 -2147483648>
  %135 = select <3 x i1> %133, <3 x i32> <i32 1065353216, i32 1065353216, i32 1065353216>, <3 x i32> zeroinitializer
  %136 = or <3 x i32> %135, %134
  %137 = bitcast <3 x i32> %136 to <3 x float>
  br label %151

138:                                              ; preds = %119
  %139 = fcmp olt float %120, 0x3980000000000000
  br i1 %139, label %140, label %144

140:                                              ; preds = %138
  %141 = fmul <3 x float> %113, <float 0xC3F0000000000000, float 0xC3F0000000000000, float 0xC3F0000000000000>
  %142 = tail call float @air.dot.v3f32(<3 x float> %141, <3 x float> %141) #16
  %143 = fcmp oeq float %142, 0.000000e+00
  br i1 %143, label %151, label %144

144:                                              ; preds = %140, %138, %124
  %145 = phi <3 x float> [ %125, %124 ], [ %141, %140 ], [ %114, %138 ]
  %146 = phi float [ %126, %124 ], [ %142, %140 ], [ %120, %138 ]
  %147 = tail call float @air.rsqrt.f32(float %146) #16
  %148 = insertelement <3 x float> poison, float %147, i64 0
  %149 = shufflevector <3 x float> %148, <3 x float> poison, <3 x i32> zeroinitializer
  %150 = fmul <3 x float> %145, %149
  br label %151

151:                                              ; preds = %96, %130, %144, %140
  %152 = phi <3 x float> [ %137, %130 ], [ %150, %144 ], [ %141, %140 ], [ <float 0x7FF8000000000000, float 0x7FF8000000000000, float 0x7FF8000000000000>, %96 ]
  %153 = extractelement <3 x float> %152, i64 1
  %154 = extractelement <3 x float> %152, i64 2
  %155 = fneg float %154
  %156 = tail call float @llvm.fmuladd.f32(float %153, float 0.000000e+00, float %155) #19
  %157 = insertelement <3 x float> undef, float %156, i64 0
  %158 = extractelement <3 x float> %152, i64 0
  %159 = fmul float %158, -0.000000e+00
  %160 = tail call float @llvm.fmuladd.f32(float %154, float 0.000000e+00, float %159) #19
  %161 = insertelement <3 x float> %157, float %160, i64 1
  %162 = fmul float %153, 0.000000e+00
  %163 = fsub float %158, %162
  %164 = insertelement <3 x float> %161, float %163, i64 2
  %165 = bitcast <3 x float> %164 to <3 x i32>
  %166 = and <3 x i32> %165, <i32 2147483647, i32 2147483647, i32 2147483647>
  %167 = icmp eq <3 x i32> %166, <i32 2139095040, i32 2139095040, i32 2139095040>
  %168 = tail call i1 @air.any.v3i1(<3 x i1> %167) #16
  br i1 %168, label %201, label %169

169:                                              ; preds = %151
  %170 = tail call float @air.dot.v3f32(<3 x float> %164, <3 x float> %164) #16
  %171 = bitcast float %170 to i32
  %172 = and i32 %171, 2147483647
  %173 = icmp eq i32 %172, 2139095040
  br i1 %173, label %174, label %188

174:                                              ; preds = %169
  %175 = fmul <3 x float> %164, <float 0x3BD0000000000000, float 0x3BD0000000000000, float 0x3BD0000000000000>
  %176 = tail call float @air.dot.v3f32(<3 x float> %175, <3 x float> %175) #16
  %177 = bitcast float %176 to i32
  %178 = and i32 %177, 2147483647
  %179 = icmp eq i32 %178, 2139095040
  br i1 %179, label %180, label %194

180:                                              ; preds = %174
  %181 = bitcast <3 x float> %175 to <3 x i32>
  %182 = and <3 x i32> %181, <i32 2147483647, i32 2147483647, i32 2147483647>
  %183 = icmp eq <3 x i32> %182, <i32 2139095040, i32 2139095040, i32 2139095040>
  %184 = and <3 x i32> %181, <i32 -2147483648, i32 -2147483648, i32 -2147483648>
  %185 = select <3 x i1> %183, <3 x i32> <i32 1065353216, i32 1065353216, i32 1065353216>, <3 x i32> zeroinitializer
  %186 = or <3 x i32> %185, %184
  %187 = bitcast <3 x i32> %186 to <3 x float>
  br label %201

188:                                              ; preds = %169
  %189 = fcmp olt float %170, 0x3980000000000000
  br i1 %189, label %190, label %194

190:                                              ; preds = %188
  %191 = fmul <3 x float> %164, <float 0x43F0000000000000, float 0x43F0000000000000, float 0x43F0000000000000>
  %192 = tail call float @air.dot.v3f32(<3 x float> %191, <3 x float> %191) #16
  %193 = fcmp oeq float %192, 0.000000e+00
  br i1 %193, label %201, label %194

194:                                              ; preds = %190, %188, %174
  %195 = phi <3 x float> [ %175, %174 ], [ %191, %190 ], [ %164, %188 ]
  %196 = phi float [ %176, %174 ], [ %192, %190 ], [ %170, %188 ]
  %197 = tail call float @air.rsqrt.f32(float %196) #16
  %198 = insertelement <3 x float> poison, float %197, i64 0
  %199 = shufflevector <3 x float> %198, <3 x float> poison, <3 x i32> zeroinitializer
  %200 = fmul <3 x float> %195, %199
  br label %201

201:                                              ; preds = %151, %180, %194, %190
  %202 = phi <3 x float> [ %187, %180 ], [ %200, %194 ], [ %191, %190 ], [ <float 0x7FF8000000000000, float 0x7FF8000000000000, float 0x7FF8000000000000>, %151 ]
  %203 = shufflevector <4 x float> %100, <4 x float> undef, <3 x i32> <i32 3, i32 3, i32 3>
  %204 = shufflevector <4 x float> %100, <4 x float> poison, <3 x i32> <i32 0, i32 1, i32 2>
  %205 = tail call <3 x float> @llvm.fmuladd.v3f32(<3 x float> %59, <3 x float> %203, <3 x float> %204)
  %206 = extractelement <3 x float> %202, i64 1
  %207 = extractelement <3 x float> %202, i64 2
  %208 = fneg float %153
  %209 = fmul float %207, %208
  %210 = tail call float @llvm.fmuladd.f32(float %206, float %154, float %209) #19
  %211 = insertelement <3 x float> undef, float %210, i64 0
  %212 = extractelement <3 x float> %202, i64 0
  %213 = fmul float %212, %155
  %214 = tail call float @llvm.fmuladd.f32(float %207, float %158, float %213) #19
  %215 = insertelement <3 x float> %211, float %214, i64 1
  %216 = fneg float %158
  %217 = fmul float %206, %216
  %218 = tail call float @llvm.fmuladd.f32(float %212, float %153, float %217) #19
  %219 = insertelement <3 x float> %215, float %218, i64 2
  %220 = fsub <3 x float> %205, %113
  %221 = tail call float @air.dot.v3f32(<3 x float> %220, <3 x float> %152) #16
  %222 = tail call float @air.dot.v3f32(<3 x float> %220, <3 x float> %202) #16
  %223 = getelementptr inbounds %struct.Params, %struct.Params addrspace(2)* %3, i64 0, i32 0
  %224 = load i32, i32 addrspace(2)* %223, align 4, !tbaa !66, !alias.scope !93, !noalias !90
  %225 = tail call float @air.convert.f.f32.u.i32(i32 %224) #16
  %226 = fmul float %225, 0x3FE8F5C280000000
  %227 = getelementptr inbounds %struct.Params, %struct.Params addrspace(2)* %3, i64 0, i32 1
  %228 = load i32, i32 addrspace(2)* %227, align 4, !tbaa !75, !alias.scope !93, !noalias !90
  %229 = tail call float @air.convert.f.f32.u.i32(i32 %228) #16
  %230 = fdiv float %226, %229
  %231 = fdiv float %222, %230
  %232 = insertelement <4 x float> undef, float %231, i64 0
  %233 = tail call float @air.dot.v3f32(<3 x float> %220, <3 x float> %219) #16
  %234 = fdiv float %233, 0x3FE8F5C280000000
  %235 = insertelement <4 x float> %232, float %234, i64 1
  %236 = fadd float %221, 0xBFB99999A0000000
  %237 = insertelement <4 x float> %235, float %236, i64 2
  %238 = insertelement <4 x float> %237, float %221, i64 3
  %239 = getelementptr inbounds %struct.Obj, %struct.Obj addrspace(1)* %2, i64 %98, i32 1
  %240 = load <4 x float>, <4 x float> addrspace(1)* %239, align 16, !alias.scope !90, !noalias !93
  %241 = shufflevector <4 x float> %240, <4 x float> poison, <3 x i32> <i32 0, i32 1, i32 2>
  call void @llvm.lifetime.end.p0i8(i64 144, i8* nonnull %16) #19
  call void @llvm.lifetime.end.p0i8(i64 128, i8* nonnull %7) #19
  %242 = insertvalue <{ <4 x float>, <3 x float>, <3 x float> }> undef, <4 x float> %238, 0
  %243 = insertvalue <{ <4 x float>, <3 x float>, <3 x float> }> %242, <3 x float> %97, 1
  %244 = insertvalue <{ <4 x float>, <3 x float>, <3 x float> }> %243, <3 x float> %241, 2
  ret <{ <4 x float>, <3 x float>, <3 x float> }> %244
}

; Function Attrs: mustprogress nofree nosync nounwind readnone willreturn
define <4 x half> @geometryFrag(<4 x float> %0, <3 x float> %1, <3 x float> %2) local_unnamed_addr #9 {
  %4 = bitcast <3 x float> %1 to <3 x i32>
  %5 = and <3 x i32> %4, <i32 2147483647, i32 2147483647, i32 2147483647>
  %6 = icmp eq <3 x i32> %5, <i32 2139095040, i32 2139095040, i32 2139095040>
  %7 = tail call i1 @air.any.v3i1(<3 x i1> %6) #16
  br i1 %7, label %40, label %8

8:                                                ; preds = %3
  %9 = tail call float @air.dot.v3f32(<3 x float> %1, <3 x float> %1) #16
  %10 = bitcast float %9 to i32
  %11 = and i32 %10, 2147483647
  %12 = icmp eq i32 %11, 2139095040
  br i1 %12, label %13, label %27

13:                                               ; preds = %8
  %14 = fmul <3 x float> %1, <float 0x3BD0000000000000, float 0x3BD0000000000000, float 0x3BD0000000000000>
  %15 = tail call float @air.dot.v3f32(<3 x float> %14, <3 x float> %14) #16
  %16 = bitcast float %15 to i32
  %17 = and i32 %16, 2147483647
  %18 = icmp eq i32 %17, 2139095040
  br i1 %18, label %19, label %33

19:                                               ; preds = %13
  %20 = bitcast <3 x float> %14 to <3 x i32>
  %21 = and <3 x i32> %20, <i32 2147483647, i32 2147483647, i32 2147483647>
  %22 = icmp eq <3 x i32> %21, <i32 2139095040, i32 2139095040, i32 2139095040>
  %23 = and <3 x i32> %20, <i32 -2147483648, i32 -2147483648, i32 -2147483648>
  %24 = select <3 x i1> %22, <3 x i32> <i32 1065353216, i32 1065353216, i32 1065353216>, <3 x i32> zeroinitializer
  %25 = or <3 x i32> %24, %23
  %26 = bitcast <3 x i32> %25 to <3 x float>
  br label %40

27:                                               ; preds = %8
  %28 = fcmp olt float %9, 0x3980000000000000
  br i1 %28, label %29, label %33

29:                                               ; preds = %27
  %30 = fmul <3 x float> %1, <float 0x43F0000000000000, float 0x43F0000000000000, float 0x43F0000000000000>
  %31 = tail call float @air.dot.v3f32(<3 x float> %30, <3 x float> %30) #16
  %32 = fcmp oeq float %31, 0.000000e+00
  br i1 %32, label %40, label %33

33:                                               ; preds = %29, %27, %13
  %34 = phi <3 x float> [ %14, %13 ], [ %30, %29 ], [ %1, %27 ]
  %35 = phi float [ %15, %13 ], [ %31, %29 ], [ %9, %27 ]
  %36 = tail call float @air.rsqrt.f32(float %35) #16
  %37 = insertelement <3 x float> poison, float %36, i64 0
  %38 = shufflevector <3 x float> %37, <3 x float> poison, <3 x i32> zeroinitializer
  %39 = fmul <3 x float> %34, %38
  br label %40

40:                                               ; preds = %3, %19, %33, %29
  %41 = phi <3 x float> [ %26, %19 ], [ %39, %33 ], [ %30, %29 ], [ <float 0x7FF8000000000000, float 0x7FF8000000000000, float 0x7FF8000000000000>, %3 ]
  %42 = tail call i1 @air.any.v3i1(<3 x i1> zeroinitializer) #16
  br i1 %42, label %65, label %43

43:                                               ; preds = %40
  %44 = tail call float @air.dot.v3f32(<3 x float> <float -1.000000e+00, float 2.000000e+00, float 1.000000e+00>, <3 x float> <float -1.000000e+00, float 2.000000e+00, float 1.000000e+00>) #16
  %45 = bitcast float %44 to i32
  %46 = and i32 %45, 2147483647
  %47 = icmp eq i32 %46, 2139095040
  br i1 %47, label %48, label %53

48:                                               ; preds = %43
  %49 = tail call float @air.dot.v3f32(<3 x float> <float 0xBBD0000000000000, float 0x3BE0000000000000, float 0x3BD0000000000000>, <3 x float> <float 0xBBD0000000000000, float 0x3BE0000000000000, float 0x3BD0000000000000>) #16
  %50 = bitcast float %49 to i32
  %51 = and i32 %50, 2147483647
  %52 = icmp eq i32 %51, 2139095040
  br i1 %52, label %65, label %58

53:                                               ; preds = %43
  %54 = fcmp olt float %44, 0x3980000000000000
  br i1 %54, label %55, label %58

55:                                               ; preds = %53
  %56 = tail call float @air.dot.v3f32(<3 x float> <float 0xC3F0000000000000, float 0x4400000000000000, float 0x43F0000000000000>, <3 x float> <float 0xC3F0000000000000, float 0x4400000000000000, float 0x43F0000000000000>) #16
  %57 = fcmp oeq float %56, 0.000000e+00
  br i1 %57, label %65, label %58

58:                                               ; preds = %55, %53, %48
  %59 = phi <3 x float> [ <float 0xBBD0000000000000, float 0x3BE0000000000000, float 0x3BD0000000000000>, %48 ], [ <float 0xC3F0000000000000, float 0x4400000000000000, float 0x43F0000000000000>, %55 ], [ <float -1.000000e+00, float 2.000000e+00, float 1.000000e+00>, %53 ]
  %60 = phi float [ %49, %48 ], [ %56, %55 ], [ %44, %53 ]
  %61 = tail call float @air.rsqrt.f32(float %60) #16
  %62 = insertelement <3 x float> poison, float %61, i64 0
  %63 = shufflevector <3 x float> %62, <3 x float> poison, <3 x i32> zeroinitializer
  %64 = fmul <3 x float> %59, %63
  br label %65

65:                                               ; preds = %40, %58, %48, %55
  %66 = phi <3 x float> [ %64, %58 ], [ <float -0.000000e+00, float 0.000000e+00, float 0.000000e+00>, %48 ], [ <float 0xC3F0000000000000, float 0x4400000000000000, float 0x43F0000000000000>, %55 ], [ <float 0x7FF8000000000000, float 0x7FF8000000000000, float 0x7FF8000000000000>, %40 ]
  %67 = tail call float @air.dot.v3f32(<3 x float> %41, <3 x float> %66) #16
  %68 = tail call float @air.fmax.f32(float %67, float 0.000000e+00) #16
  %69 = tail call float @llvm.fmuladd.f32(float %68, float 0x3FFB333340000000, float 2.500000e-01)
  %70 = insertelement <3 x float> poison, float %69, i64 0
  %71 = shufflevector <3 x float> %70, <3 x float> poison, <3 x i32> zeroinitializer
  %72 = fmul <3 x float> %71, %2
  %73 = tail call <3 x half> @air.convert.f.v3f16.f.v3f32(<3 x float> %72) #16
  %74 = shufflevector <3 x half> %73, <3 x half> poison, <4 x i32> <i32 0, i32 1, i32 2, i32 undef>
  %75 = insertelement <4 x half> %74, half 0xH3C00, i64 3
  ret <4 x half> %75
}

; Function Attrs: mustprogress nounwind
define void @bloom(%struct._texture_2d_t addrspace(1)* %0, %struct._texture_2d_t addrspace(1)* %1, <2 x i32> noundef %2) local_unnamed_addr #10 {
  %4 = tail call i32 @air.get_width_texture_2d(%struct._texture_2d_t addrspace(1)* nocapture readonly %1, i32 0) #20, !alias.scope !95
  %5 = insertelement <2 x i32> undef, i32 %4, i64 0
  %6 = tail call i32 @air.get_height_texture_2d(%struct._texture_2d_t addrspace(1)* nocapture readonly %1, i32 0) #20, !alias.scope !95
  %7 = insertelement <2 x i32> %5, i32 %6, i64 1
  %8 = icmp ule <2 x i32> %7, %2
  %9 = tail call i1 @air.any.v2i1(<2 x i1> %8) #16
  br i1 %9, label %43, label %10

10:                                               ; preds = %3
  %11 = shl <2 x i32> %2, <i32 1, i32 1>
  %12 = tail call i32 @air.get_width_texture_2d(%struct._texture_2d_t addrspace(1)* nocapture readonly %0, i32 0) #20, !alias.scope !95
  %13 = add i32 %12, -1
  %14 = insertelement <2 x i32> undef, i32 %13, i64 0
  %15 = tail call i32 @air.get_height_texture_2d(%struct._texture_2d_t addrspace(1)* nocapture readonly %0, i32 0) #20, !alias.scope !95
  %16 = add i32 %15, -1
  %17 = insertelement <2 x i32> %14, i32 %16, i64 1
  %18 = tail call %struct._sampler_t addrspace(2)* @air.get_read_sampler() #21
  br label %19

19:                                               ; preds = %10, %26
  %20 = phi <3 x half> [ zeroinitializer, %10 ], [ %42, %26 ]
  %21 = phi i32 [ 0, %10 ], [ %27, %26 ]
  br label %29

22:                                               ; preds = %26
  %23 = fmul <3 x half> %42, <half 0xH3400, half 0xH3400, half 0xH3400>
  %24 = shufflevector <3 x half> %23, <3 x half> poison, <4 x i32> <i32 0, i32 1, i32 2, i32 undef>
  %25 = insertelement <4 x half> %24, half 0xH3C00, i64 3
  tail call void @air.write_texture_2d.v4f16(%struct._texture_2d_t addrspace(1)* nocapture %1, <2 x i32> %2, <4 x half> %25, i32 0, i32 2) #22, !alias.scope !95
  br label %43

26:                                               ; preds = %29
  %27 = add nuw nsw i32 %21, 1
  %28 = icmp eq i32 %27, 2
  br i1 %28, label %22, label %19, !llvm.loop !98

29:                                               ; preds = %19, %29
  %30 = phi <3 x half> [ %20, %19 ], [ %42, %29 ]
  %31 = phi i1 [ true, %19 ], [ false, %29 ]
  %32 = phi i32 [ 0, %19 ], [ 1, %29 ]
  %33 = insertelement <2 x i32> undef, i32 %32, i64 0
  %34 = insertelement <2 x i32> %33, i32 %21, i64 1
  %35 = add <2 x i32> %34, %11
  %36 = tail call <2 x i32> @air.min.u.v2i32(<2 x i32> %35, <2 x i32> %17) #16
  %37 = tail call { <4 x half>, i8 } @air.read_texture_2d.v4f16(%struct._texture_2d_t addrspace(1)* nocapture readonly %0, %struct._sampler_t addrspace(2)* %18, <2 x i32> %36, <2 x i32> zeroinitializer, i32 0, i32 1) #20
  %38 = extractvalue { <4 x half>, i8 } %37, 0
  %39 = shufflevector <4 x half> %38, <4 x half> poison, <3 x i32> <i32 0, i32 1, i32 2>
  %40 = fadd <3 x half> %39, <half 0xHB933, half 0xHB933, half 0xHB933>
  %41 = tail call <3 x half> @air.fmax.v3f16(<3 x half> %40, <3 x half> zeroinitializer) #16
  %42 = fadd <3 x half> %30, %41
  br i1 %31, label %29, label %26, !llvm.loop !99

43:                                               ; preds = %3, %22
  ret void
}

; Function Attrs: convergent mustprogress nofree nounwind readonly willreturn
define <4 x half> @composite(<4 x float> %0, <2 x float> %1, %struct._texture_2d_t addrspace(1)* %2, %struct._texture_2d_t addrspace(1)* %3, %struct._texture_2d_t addrspace(1)* %4) local_unnamed_addr #11 {
  %6 = extractelement <2 x float> %1, i64 1
  %7 = fsub float 1.000000e+00, %6
  %8 = insertelement <2 x float> %1, float %7, i64 1
  %9 = tail call { <4 x half>, i8 } @air.sample_texture_2d.v4f16(%struct._texture_2d_t addrspace(1)* nocapture readonly %2, %struct._sampler_t addrspace(2)* nocapture readonly bitcast ([2 x i64] addrspace(2)* @__air_sampler_state to %struct._sampler_t addrspace(2)*), <2 x float> %8, i1 true, <2 x i32> zeroinitializer, i1 false, float 0.000000e+00, float 0.000000e+00, i32 0) #23
  %10 = tail call i32 @air.get_width_texture_2d(%struct._texture_2d_t addrspace(1)* nocapture readonly %3, i32 0) #20, !alias.scope !100
  %11 = tail call float @air.convert.f.f32.u.i32(i32 %10) #16
  %12 = insertelement <2 x float> undef, float %11, i64 0
  %13 = tail call i32 @air.get_height_texture_2d(%struct._texture_2d_t addrspace(1)* nocapture readonly %3, i32 0) #20, !alias.scope !100
  %14 = tail call float @air.convert.f.f32.u.i32(i32 %13) #16
  %15 = insertelement <2 x float> %12, float %14, i64 1
  %16 = fdiv <2 x float> <float 1.000000e+00, float 1.000000e+00>, %15
  br label %17

17:                                               ; preds = %5, %40
  %18 = phi <3 x float> [ zeroinitializer, %5 ], [ %55, %40 ]
  %19 = phi i32 [ -2, %5 ], [ %41, %40 ]
  %20 = tail call float @air.convert.f.f32.s.i32(i32 %19) #16
  br label %43

21:                                               ; preds = %40
  %22 = extractvalue { <4 x half>, i8 } %9, 0
  %23 = shufflevector <4 x half> %22, <4 x half> poison, <3 x i32> <i32 0, i32 1, i32 2>
  %24 = tail call <3 x float> @air.convert.f.v3f32.f.v3f16(<3 x half> %23) #16
  %25 = tail call <3 x float> @llvm.fmuladd.v3f32(<3 x float> %55, <3 x float> <float 0x3FA70A3D80000000, float 0x3FA70A3D80000000, float 0x3FA70A3D80000000>, <3 x float> %24)
  %26 = tail call { <4 x half>, i8 } @air.sample_texture_2d.v4f16(%struct._texture_2d_t addrspace(1)* nocapture readonly %4, %struct._sampler_t addrspace(2)* nocapture readonly bitcast ([2 x i64] addrspace(2)* @__air_sampler_state to %struct._sampler_t addrspace(2)*), <2 x float> %8, i1 true, <2 x i32> zeroinitializer, i1 false, float 0.000000e+00, float 0.000000e+00, i32 0) #23
  %27 = extractvalue { <4 x half>, i8 } %26, 0
  %28 = extractelement <4 x half> %27, i64 3
  %29 = fpext half %28 to float
  %30 = insertelement <3 x float> poison, float %29, i64 0
  %31 = shufflevector <3 x float> %30, <3 x float> poison, <3 x i32> zeroinitializer
  %32 = tail call <3 x float> @llvm.fmuladd.v3f32(<3 x float> %31, <3 x float> <float 0x3F889374C0000000, float 0x3F9374BC60000000, float 0x3FA1EB8520000000>, <3 x float> %25)
  %33 = fadd <3 x float> %32, <float 1.000000e+00, float 1.000000e+00, float 1.000000e+00>
  %34 = fdiv <3 x float> %32, %33
  %35 = tail call <3 x float> @air.fmax.v3f32(<3 x float> %34, <3 x float> zeroinitializer) #16
  %36 = tail call <3 x float> @air.pow.v3f32(<3 x float> %35, <3 x float> <float 0x3FDD1745C0000000, float 0x3FDD1745C0000000, float 0x3FDD1745C0000000>) #16
  %37 = tail call <3 x half> @air.convert.f.v3f16.f.v3f32(<3 x float> %36) #16
  %38 = shufflevector <3 x half> %37, <3 x half> poison, <4 x i32> <i32 0, i32 1, i32 2, i32 undef>
  %39 = insertelement <4 x half> %38, half 0xH3C00, i64 3
  ret <4 x half> %39

40:                                               ; preds = %43
  %41 = add nsw i32 %19, 1
  %42 = icmp eq i32 %41, 3
  br i1 %42, label %21, label %17, !llvm.loop !103

43:                                               ; preds = %17, %43
  %44 = phi <3 x float> [ %18, %17 ], [ %55, %43 ]
  %45 = phi i32 [ -2, %17 ], [ %56, %43 ]
  %46 = tail call float @air.convert.f.f32.s.i32(i32 %45) #16
  %47 = insertelement <2 x float> undef, float %46, i64 0
  %48 = insertelement <2 x float> %47, float %20, i64 1
  %49 = fmul <2 x float> %16, %48
  %50 = tail call <2 x float> @llvm.fmuladd.v2f32(<2 x float> %49, <2 x float> <float 1.500000e+00, float 1.500000e+00>, <2 x float> %8)
  %51 = tail call { <4 x half>, i8 } @air.sample_texture_2d.v4f16(%struct._texture_2d_t addrspace(1)* nocapture readonly %3, %struct._sampler_t addrspace(2)* nocapture readonly bitcast ([2 x i64] addrspace(2)* @__air_sampler_state to %struct._sampler_t addrspace(2)*), <2 x float> %50, i1 true, <2 x i32> zeroinitializer, i1 false, float 0.000000e+00, float 0.000000e+00, i32 0) #23
  %52 = extractvalue { <4 x half>, i8 } %51, 0
  %53 = shufflevector <4 x half> %52, <4 x half> poison, <3 x i32> <i32 0, i32 1, i32 2>
  %54 = tail call <3 x float> @air.convert.f.v3f32.f.v3f16(<3 x half> %53) #16
  %55 = fadd <3 x float> %44, %54
  %56 = add nsw i32 %45, 1
  %57 = icmp eq i32 %56, 3
  br i1 %57, label %40, label %43, !llvm.loop !104
}

; Function Attrs: mustprogress nofree nosync nounwind readnone willreturn
declare <3 x float> @air.convert.f.v3f32.f.v3f16(<3 x half>) local_unnamed_addr #2

; Function Attrs: mustprogress nofree nosync nounwind readnone willreturn
declare float @air.sqrt.f32(float) local_unnamed_addr #2

; Function Attrs: mustprogress nofree nosync nounwind readnone willreturn
declare float @air.fmax.f32(float, float) local_unnamed_addr #2

; Function Attrs: mustprogress nofree nosync nounwind readnone willreturn
declare float @air.acos.f32(float) local_unnamed_addr #2

; Function Attrs: mustprogress nofree nosync nounwind readnone willreturn
declare float @air.clamp.f32(float, float, float) local_unnamed_addr #2

; Function Attrs: mustprogress nofree nosync nounwind readnone willreturn
declare float @air.atan2.f32(float, float) local_unnamed_addr #2

; Function Attrs: mustprogress nofree nosync nounwind readnone willreturn
declare float @air.pow.f32(float, float) local_unnamed_addr #2

; Function Attrs: mustprogress nofree nosync nounwind readnone willreturn
declare float @air.sin.f32(float) local_unnamed_addr #2

; Function Attrs: mustprogress nofree nosync nounwind readnone willreturn
declare float @air.cos.f32(float) local_unnamed_addr #2

; Function Attrs: mustprogress nofree nosync nounwind readnone willreturn
declare float @air.log.f32(float) local_unnamed_addr #2

; Function Attrs: mustprogress nofree nosync nounwind readnone willreturn
declare float @air.fmin.f32(float, float) local_unnamed_addr #2

; Function Attrs: mustprogress nofree nosync nounwind readnone willreturn
declare i1 @air.any.v3i1(<3 x i1>) local_unnamed_addr #2

; Function Attrs: mustprogress nofree nosync nounwind readnone willreturn
declare float @air.rsqrt.f32(float) local_unnamed_addr #2

; Function Attrs: mustprogress nofree nosync nounwind readnone willreturn
declare float @air.exp.f32(float) local_unnamed_addr #2

; Function Attrs: mustprogress nofree nosync nounwind readnone willreturn
declare float @air.fabs.f32(float) local_unnamed_addr #2

; Function Attrs: mustprogress nofree nosync nounwind readnone willreturn
declare float @air.dot.v3f32(<3 x float>, <3 x float>) local_unnamed_addr #2

; Function Attrs: mustprogress nofree nosync nounwind readnone willreturn
declare <3 x float> @air.cos.v3f32(<3 x float>) local_unnamed_addr #2

; Function Attrs: mustprogress nofree nosync nounwind readnone willreturn
declare float @air.convert.f.f32.u.i1(i1) local_unnamed_addr #2

; Function Attrs: mustprogress nofree nosync nounwind readnone willreturn
declare float @air.fract.f32(float) local_unnamed_addr #2

; Function Attrs: mustprogress nofree nosync nounwind readnone willreturn
declare <3 x float> @air.mix.v3f32(<3 x float>, <3 x float>, <3 x float>) local_unnamed_addr #2

; Function Attrs: mustprogress nofree nosync nounwind readnone willreturn
declare i1 @air.any.v2i1(<2 x i1>) local_unnamed_addr #2

; Function Attrs: mustprogress nofree nosync nounwind readnone willreturn
declare <3 x half> @air.fmax.v3f16(<3 x half>, <3 x half>) local_unnamed_addr #2

; Function Attrs: mustprogress nofree nosync nounwind readnone willreturn
declare <2 x i32> @air.min.u.v2i32(<2 x i32>, <2 x i32>) local_unnamed_addr #2

; Function Attrs: mustprogress nofree nosync nounwind readnone willreturn
declare <3 x float> @air.pow.v3f32(<3 x float>, <3 x float>) local_unnamed_addr #2

; Function Attrs: mustprogress nofree nosync nounwind readnone willreturn
declare <3 x float> @air.fmax.v3f32(<3 x float>, <3 x float>) local_unnamed_addr #2

; Function Attrs: argmemonly mustprogress nofree nounwind readonly willreturn
declare i32 @air.get_width_texture_2d(%struct._texture_2d_t addrspace(1)* nocapture readonly, i32) local_unnamed_addr #12

; Function Attrs: argmemonly mustprogress nofree nounwind readonly willreturn
declare i32 @air.get_height_texture_2d(%struct._texture_2d_t addrspace(1)* nocapture readonly, i32) local_unnamed_addr #12

; Function Attrs: inaccessiblememonly mustprogress nofree nounwind readonly willreturn
declare %struct._sampler_t addrspace(2)* @air.get_read_sampler() local_unnamed_addr #13

; Function Attrs: argmemonly mustprogress nofree nounwind readonly willreturn
declare { <4 x half>, i8 } @air.read_texture_2d.v4f16(%struct._texture_2d_t addrspace(1)* nocapture readonly, %struct._sampler_t addrspace(2)*, <2 x i32>, <2 x i32>, i32, i32) local_unnamed_addr #12

; Function Attrs: argmemonly mustprogress nounwind willreturn
declare void @air.write_texture_2d.v4f16(%struct._texture_2d_t addrspace(1)* nocapture, <2 x i32>, <4 x half>, i32, i32) local_unnamed_addr #14

; Function Attrs: argmemonly convergent mustprogress nofree nounwind readonly willreturn
declare { <4 x half>, i8 } @air.sample_texture_2d.v4f16(%struct._texture_2d_t addrspace(1)* nocapture readonly, %struct._sampler_t addrspace(2)* nocapture readonly, <2 x float>, i1, <2 x i32>, i1, float, float, i32) local_unnamed_addr #15

attributes #0 = { mustprogress nofree nosync nounwind readnone willreturn "frame-pointer"="all" "min-legal-vector-width"="0" "no-builtins" "no-trapping-math"="true" "stack-protector-buffer-size"="8" }
attributes #1 = { argmemonly mustprogress nocallback nofree nosync nounwind willreturn }
attributes #2 = { mustprogress nofree nosync nounwind readnone willreturn }
attributes #3 = { mustprogress nocallback nofree nosync nounwind readnone speculatable willreturn }
attributes #4 = { mustprogress nofree nosync nounwind readnone willreturn "frame-pointer"="all" "min-legal-vector-width"="96" "no-builtins" "no-trapping-math"="true" "stack-protector-buffer-size"="8" }
attributes #5 = { convergent mustprogress nofree nosync nounwind readnone willreturn "frame-pointer"="all" "min-legal-vector-width"="96" "no-builtins" "no-trapping-math"="true" "stack-protector-buffer-size"="8" }
attributes #6 = { convergent mustprogress nofree nosync nounwind readnone willreturn "frame-pointer"="all" "min-legal-vector-width"="128" "no-builtins" "no-trapping-math"="true" "stack-protector-buffer-size"="8" }
attributes #7 = { argmemonly mustprogress nofree nosync nounwind willreturn writeonly "frame-pointer"="all" "min-legal-vector-width"="96" "no-builtins" "no-trapping-math"="true" "stack-protector-buffer-size"="8" }
attributes #8 = { argmemonly mustprogress nofree nosync nounwind readonly willreturn "frame-pointer"="all" "min-legal-vector-width"="96" "no-builtins" "no-trapping-math"="true" "stack-protector-buffer-size"="8" }
attributes #9 = { mustprogress nofree nosync nounwind readnone willreturn "frame-pointer"="all" "min-legal-vector-width"="128" "no-builtins" "no-trapping-math"="true" "stack-protector-buffer-size"="8" }
attributes #10 = { mustprogress nounwind "frame-pointer"="all" "min-legal-vector-width"="64" "no-builtins" "no-trapping-math"="true" "stack-protector-buffer-size"="8" }
attributes #11 = { convergent mustprogress nofree nounwind readonly willreturn "frame-pointer"="all" "min-legal-vector-width"="128" "no-builtins" "no-trapping-math"="true" "stack-protector-buffer-size"="8" }
attributes #12 = { argmemonly mustprogress nofree nounwind readonly willreturn }
attributes #13 = { inaccessiblememonly mustprogress nofree nounwind readonly willreturn }
attributes #14 = { argmemonly mustprogress nounwind willreturn }
attributes #15 = { argmemonly convergent mustprogress nofree nounwind readonly willreturn }
attributes #16 = { nounwind readnone willreturn }
attributes #17 = { nobuiltin "no-builtins" }
attributes #18 = { nobuiltin nounwind "no-builtins" }
attributes #19 = { nounwind }
attributes #20 = { argmemonly nounwind readonly willreturn }
attributes #21 = { inaccessiblememonly nounwind readonly willreturn }
attributes #22 = { argmemonly nounwind willreturn }
attributes #23 = { argmemonly convergent nounwind readonly willreturn }

!llvm.module.flags = !{!0, !1, !2, !3, !4, !5, !6, !7, !8}
!air.vertex = !{!9, !15}
!air.fragment = !{!26, !34, !40}
!air.kernel = !{!45, !51}
!air.compile_options = !{!56, !57, !58}
!air.sampler_states = !{!59}
!llvm.ident = !{!60}
!air.version = !{!61}
!air.language_version = !{!62}
!air.source_file_name = !{!63}

!0 = !{i32 2, !"SDK Version", [2 x i32] [i32 26, i32 5]}
!1 = !{i32 1, !"wchar_size", i32 4}
!2 = !{i32 7, !"frame-pointer", i32 2}
!3 = !{i32 7, !"air.max_device_buffers", i32 31}
!4 = !{i32 7, !"air.max_constant_buffers", i32 31}
!5 = !{i32 7, !"air.max_threadgroup_buffers", i32 31}
!6 = !{i32 7, !"air.max_textures", i32 128}
!7 = !{i32 7, !"air.max_read_write_textures", i32 8}
!8 = !{i32 7, !"air.max_samplers", i32 16}
!9 = !{<{ <4 x float>, <2 x float> }> (i32)* @fullscreen, !10, !13}
!10 = !{!11, !12}
!11 = !{!"air.position", !"air.arg_type_name", !"float4", !"air.arg_name", !"pos"}
!12 = !{!"air.vertex_output", !"generated(2uvDv2_f)", !"air.arg_type_name", !"float2", !"air.arg_name", !"uv"}
!13 = !{!14}
!14 = !{i32 0, !"air.vertex_id", !"air.arg_type_name", !"uint", !"air.arg_name", !"id"}
!15 = !{<{ <4 x float>, <3 x float>, <3 x float> }> (i32, i32, %struct.Obj addrspace(1)*, %struct.Params addrspace(2)*)* @geometry, !16, !19}
!16 = !{!11, !17, !18}
!17 = !{!"air.vertex_output", !"generated(1nDv3_f)", !"air.arg_type_name", !"float3", !"air.arg_name", !"n"}
!18 = !{!"air.vertex_output", !"generated(4tintDv3_f)", !"air.arg_type_name", !"float3", !"air.arg_name", !"tint"}
!19 = !{!20, !21, !22, !24}
!20 = !{i32 0, !"air.vertex_id", !"air.arg_type_name", !"uint", !"air.arg_name", !"vid"}
!21 = !{i32 1, !"air.instance_id", !"air.arg_type_name", !"uint", !"air.arg_name", !"iid"}
!22 = !{i32 2, !"air.buffer", !"air.location_index", i32 0, i32 1, !"air.read", !"air.address_space", i32 1, !"air.struct_type_info", !23, !"air.arg_type_size", i32 32, !"air.arg_type_align_size", i32 16, !"air.arg_type_name", !"Obj", !"air.arg_name", !"o"}
!23 = !{i32 0, i32 16, i32 0, !"float4", !"center", i32 16, i32 16, i32 0, !"float4", !"tint"}
!24 = !{i32 3, !"air.buffer", !"air.buffer_size", i32 32, !"air.location_index", i32 1, i32 1, !"air.read", !"air.address_space", i32 2, !"air.struct_type_info", !25, !"air.arg_type_size", i32 32, !"air.arg_type_align_size", i32 4, !"air.arg_type_name", !"Params", !"air.arg_name", !"u"}
!25 = !{i32 0, i32 4, i32 0, !"uint", !"width", i32 4, i32 4, i32 0, !"uint", !"height", i32 8, i32 4, i32 0, !"uint", !"steps", i32 12, i32 4, i32 0, !"uint", !"iterations", i32 16, i32 4, i32 0, !"float", !"time", i32 20, i32 4, i32 0, !"uint", !"objects", i32 24, i32 4, i32 0, !"uint", !"pad0", i32 28, i32 4, i32 0, !"uint", !"pad1"}
!26 = !{<{ <4 x half>, <4 x half> }> (<4 x float>, <2 x float>, %struct.Params addrspace(2)*)* @sceneFragment, !27, !30}
!27 = !{!28, !29}
!28 = !{!"air.render_target", i32 0, i32 0, !"air.arg_type_name", !"half4", !"air.arg_name", !"color"}
!29 = !{!"air.render_target", i32 1, i32 0, !"air.arg_type_name", !"half4", !"air.arg_name", !"aux"}
!30 = !{!31, !32, !33}
!31 = !{i32 0, !"air.position", !"air.center", !"air.no_perspective", !"air.arg_type_name", !"float4", !"air.arg_name", !"pos", !"air.arg_unused"}
!32 = !{i32 1, !"air.fragment_input", !"generated(2uvDv2_f)", !"air.center", !"air.perspective", !"air.arg_type_name", !"float2", !"air.arg_name", !"uv"}
!33 = !{i32 2, !"air.buffer", !"air.buffer_size", i32 32, !"air.location_index", i32 0, i32 1, !"air.read", !"air.address_space", i32 2, !"air.struct_type_info", !25, !"air.arg_type_size", i32 32, !"air.arg_type_align_size", i32 4, !"air.arg_type_name", !"Params", !"air.arg_name", !"u"}
!34 = !{<4 x half> (<4 x float>, <3 x float>, <3 x float>)* @geometryFrag, !35, !37}
!35 = !{!36}
!36 = !{!"air.render_target", i32 0, i32 0, !"air.arg_type_name", !"half4"}
!37 = !{!31, !38, !39}
!38 = !{i32 1, !"air.fragment_input", !"generated(1nDv3_f)", !"air.center", !"air.perspective", !"air.arg_type_name", !"float3", !"air.arg_name", !"n"}
!39 = !{i32 2, !"air.fragment_input", !"generated(4tintDv3_f)", !"air.center", !"air.perspective", !"air.arg_type_name", !"float3", !"air.arg_name", !"tint"}
!40 = !{<4 x half> (<4 x float>, <2 x float>, %struct._texture_2d_t addrspace(1)*, %struct._texture_2d_t addrspace(1)*, %struct._texture_2d_t addrspace(1)*)* @composite, !35, !41}
!41 = !{!31, !32, !42, !43, !44}
!42 = !{i32 2, !"air.texture", !"air.location_index", i32 0, i32 1, !"air.sample", !"air.arg_type_name", !"texture2d<half, sample>", !"air.arg_name", !"hdr"}
!43 = !{i32 3, !"air.texture", !"air.location_index", i32 1, i32 1, !"air.sample", !"air.arg_type_name", !"texture2d<half, sample>", !"air.arg_name", !"bright"}
!44 = !{i32 4, !"air.texture", !"air.location_index", i32 2, i32 1, !"air.sample", !"air.arg_type_name", !"texture2d<half, sample>", !"air.arg_name", !"aux"}
!45 = !{void (%struct.Obj addrspace(1)*, %struct.Params addrspace(2)*, i32)* @animate, !46, !47}
!46 = !{}
!47 = !{!48, !49, !50}
!48 = !{i32 0, !"air.buffer", !"air.location_index", i32 0, i32 1, !"air.read_write", !"air.address_space", i32 1, !"air.struct_type_info", !23, !"air.arg_type_size", i32 32, !"air.arg_type_align_size", i32 16, !"air.arg_type_name", !"Obj", !"air.arg_name", !"o"}
!49 = !{i32 1, !"air.buffer", !"air.buffer_size", i32 32, !"air.location_index", i32 1, i32 1, !"air.read", !"air.address_space", i32 2, !"air.struct_type_info", !25, !"air.arg_type_size", i32 32, !"air.arg_type_align_size", i32 4, !"air.arg_type_name", !"Params", !"air.arg_name", !"u"}
!50 = !{i32 2, !"air.thread_position_in_grid", !"air.arg_type_name", !"uint", !"air.arg_name", !"i"}
!51 = !{void (%struct._texture_2d_t addrspace(1)*, %struct._texture_2d_t addrspace(1)*, <2 x i32>)* @bloom, !46, !52}
!52 = !{!53, !54, !55}
!53 = !{i32 0, !"air.texture", !"air.location_index", i32 0, i32 1, !"air.read", !"air.arg_type_name", !"texture2d<half, read>", !"air.arg_name", !"src"}
!54 = !{i32 1, !"air.texture", !"air.location_index", i32 1, i32 1, !"air.write", !"air.arg_type_name", !"texture2d<half, write>", !"air.arg_name", !"dst"}
!55 = !{i32 2, !"air.thread_position_in_grid", !"air.arg_type_name", !"uint2", !"air.arg_name", !"p"}
!56 = !{!"air.compile.denorms_disable"}
!57 = !{!"air.compile.fast_math_disable"}
!58 = !{!"air.compile.framebuffer_fetch_enable"}
!59 = !{!"air.sampler_state", [2 x i64] addrspace(2)* @__air_sampler_state}
!60 = !{!"Apple metal version 32023.883 (metalfe-32023.883)"}
!61 = !{i32 2, i32 8, i32 0}
!62 = !{!"Metal", i32 3, i32 2, i32 0}
!63 = !{!"/Users/ike/Downloads/air-corpus-r3/src/metaltest/scene.metal"}
!64 = distinct !{!64, !65}
!65 = !{!"llvm.loop.mustprogress"}
!66 = !{!67, !68, i64 0}
!67 = !{!"_ZTS6Params", !68, i64 0, !68, i64 4, !68, i64 8, !68, i64 12, !71, i64 16, !68, i64 20, !68, i64 24, !68, i64 28}
!68 = !{!"int", !69, i64 0}
!69 = !{!"omnipotent char", !70, i64 0}
!70 = !{!"Simple C++ TBAA"}
!71 = !{!"float", !69, i64 0}
!72 = !{!73}
!73 = distinct !{!73, !74, !"air-alias-scope-arg(2)"}
!74 = distinct !{!74, !"air-alias-scopes(sceneFragment)"}
!75 = !{!67, !68, i64 4}
!76 = !{!67, !71, i64 16}
!77 = !{!67, !68, i64 8}
!78 = !{!67, !68, i64 12}
!79 = distinct !{!79, !65}
!80 = distinct !{!80, !65}
!81 = distinct !{!81, !65}
!82 = !{!67, !68, i64 20}
!83 = !{!84}
!84 = distinct !{!84, !85, !"air-alias-scope-arg(1)"}
!85 = distinct !{!85, !"air-alias-scopes(animate)"}
!86 = !{!87}
!87 = distinct !{!87, !85, !"air-alias-scope-arg(0)"}
!88 = !{!69, !69, i64 0}
!89 = !{!68, !68, i64 0}
!90 = !{!91}
!91 = distinct !{!91, !92, !"air-alias-scope-arg(2)"}
!92 = distinct !{!92, !"air-alias-scopes(geometry)"}
!93 = !{!94}
!94 = distinct !{!94, !92, !"air-alias-scope-arg(3)"}
!95 = !{!96}
!96 = distinct !{!96, !97, !"air-alias-scope-textures"}
!97 = distinct !{!97, !"air-alias-scopes(bloom)"}
!98 = distinct !{!98, !65}
!99 = distinct !{!99, !65}
!100 = !{!101}
!101 = distinct !{!101, !102, !"air-alias-scope-textures"}
!102 = distinct !{!102, !"air-alias-scopes(composite)"}
!103 = distinct !{!103, !65}
!104 = distinct !{!104, !65}
