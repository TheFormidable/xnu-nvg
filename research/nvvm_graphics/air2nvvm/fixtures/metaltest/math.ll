; ModuleID = 'src/metaltest/math.metal'
source_filename = "src/metaltest/math.metal"
target datalayout = "e-p:64:64:64-i1:8:8-i8:8:8-i16:16:16-i32:32:32-i64:64:64-f32:32:32-f64:64:64-v16:16:16-v24:32:32-v32:32:32-v48:64:64-v64:64:64-v96:128:128-v128:128:128-v192:256:256-v256:256:256-v512:512:512-v1024:1024:1024-n8:16:32"
target triple = "air64_v28-apple-macosx26.0.0"

; Function Attrs: argmemonly mustprogress nofree nosync nounwind willreturn
define void @mathOracle(float addrspace(1)* nocapture noundef readonly "air-buffer-no-alias" %0, float addrspace(1)* nocapture noundef writeonly "air-buffer-no-alias" %1, i32 noundef %2) local_unnamed_addr #0 {
  %4 = zext i32 %2 to i64
  %5 = getelementptr inbounds float, float addrspace(1)* %0, i64 %4
  %6 = load float, float addrspace(1)* %5, align 4, !tbaa !31, !alias.scope !35, !noalias !38
  %7 = tail call float @air.fabs.f32(float %6) #4
  %8 = tail call float @llvm.fmuladd.f32(float %7, float 5.000000e-01, float 0x3F847AE140000000)
  %9 = mul i32 %2, 23
  %10 = zext i32 %9 to i64
  %11 = getelementptr inbounds float, float addrspace(1)* %1, i64 %10
  %12 = tail call float @air.sin.f32(float %6) #4
  store float %12, float addrspace(1)* %11, align 4, !tbaa !31, !alias.scope !38, !noalias !35
  %13 = tail call float @air.cos.f32(float %6) #4
  %14 = getelementptr inbounds float, float addrspace(1)* %11, i64 1
  store float %13, float addrspace(1)* %14, align 4, !tbaa !31, !alias.scope !38, !noalias !35
  %15 = fmul float %6, 0x3FC3333340000000
  %16 = tail call float @air.tan.f32(float %15) #4
  %17 = getelementptr inbounds float, float addrspace(1)* %11, i64 2
  store float %16, float addrspace(1)* %17, align 4, !tbaa !31, !alias.scope !38, !noalias !35
  %18 = tail call float @air.exp.f32(float %6) #4
  %19 = getelementptr inbounds float, float addrspace(1)* %11, i64 3
  store float %18, float addrspace(1)* %19, align 4, !tbaa !31, !alias.scope !38, !noalias !35
  %20 = tail call float @air.exp2.f32(float %6) #4
  %21 = getelementptr inbounds float, float addrspace(1)* %11, i64 4
  store float %20, float addrspace(1)* %21, align 4, !tbaa !31, !alias.scope !38, !noalias !35
  %22 = tail call float @air.log.f32(float %8) #4
  %23 = getelementptr inbounds float, float addrspace(1)* %11, i64 5
  store float %22, float addrspace(1)* %23, align 4, !tbaa !31, !alias.scope !38, !noalias !35
  %24 = tail call float @air.log2.f32(float %8) #4
  %25 = getelementptr inbounds float, float addrspace(1)* %11, i64 6
  store float %24, float addrspace(1)* %25, align 4, !tbaa !31, !alias.scope !38, !noalias !35
  %26 = tail call float @air.pow.f32(float %8, float 2.500000e+00) #4
  %27 = getelementptr inbounds float, float addrspace(1)* %11, i64 7
  store float %26, float addrspace(1)* %27, align 4, !tbaa !31, !alias.scope !38, !noalias !35
  %28 = tail call float @air.sqrt.f32(float %8) #4
  %29 = getelementptr inbounds float, float addrspace(1)* %11, i64 8
  store float %28, float addrspace(1)* %29, align 4, !tbaa !31, !alias.scope !38, !noalias !35
  %30 = tail call float @air.rsqrt.f32(float %8) #4
  %31 = getelementptr inbounds float, float addrspace(1)* %11, i64 9
  store float %30, float addrspace(1)* %31, align 4, !tbaa !31, !alias.scope !38, !noalias !35
  %32 = tail call float @air.atan2.f32(float %6, float %8) #4
  %33 = getelementptr inbounds float, float addrspace(1)* %11, i64 10
  store float %32, float addrspace(1)* %33, align 4, !tbaa !31, !alias.scope !38, !noalias !35
  %34 = tail call float @air.fma.f32(float %6, float 1.500000e+00, float -2.500000e-01) #4
  %35 = getelementptr inbounds float, float addrspace(1)* %11, i64 11
  store float %34, float addrspace(1)* %35, align 4, !tbaa !31, !alias.scope !38, !noalias !35
  %36 = tail call float @air.fmod.f32(float %6, float 1.750000e+00) #4
  %37 = getelementptr inbounds float, float addrspace(1)* %11, i64 12
  store float %36, float addrspace(1)* %37, align 4, !tbaa !31, !alias.scope !38, !noalias !35
  %38 = fmul float %6, 0x3FF4CCCCC0000000
  %39 = tail call float @air.floor.f32(float %38) #4
  %40 = getelementptr inbounds float, float addrspace(1)* %11, i64 13
  store float %39, float addrspace(1)* %40, align 4, !tbaa !31, !alias.scope !38, !noalias !35
  %41 = fmul float %6, 0x400A666660000000
  %42 = tail call float @air.round.f32(float %41) #4
  %43 = getelementptr inbounds float, float addrspace(1)* %11, i64 14
  store float %42, float addrspace(1)* %43, align 4, !tbaa !31, !alias.scope !38, !noalias !35
  %44 = fmul float %6, 0x40019999A0000000
  %45 = tail call float @air.trunc.f32(float %44) #4
  %46 = getelementptr inbounds float, float addrspace(1)* %11, i64 15
  store float %45, float addrspace(1)* %46, align 4, !tbaa !31, !alias.scope !38, !noalias !35
  %47 = tail call float @air.fract.f32(float %6) #4
  %48 = getelementptr inbounds float, float addrspace(1)* %11, i64 16
  store float %47, float addrspace(1)* %48, align 4, !tbaa !31, !alias.scope !38, !noalias !35
  %49 = fmul float %6, 0x3FB9581060000000
  %50 = tail call float @air.asin.f32(float %49) #4
  %51 = getelementptr inbounds float, float addrspace(1)* %11, i64 17
  store float %50, float addrspace(1)* %51, align 4, !tbaa !31, !alias.scope !38, !noalias !35
  %52 = fmul float %6, 0x3FD3333340000000
  %53 = tail call float @air.tanh.f32(float %52) #4
  %54 = getelementptr inbounds float, float addrspace(1)* %11, i64 18
  store float %53, float addrspace(1)* %54, align 4, !tbaa !31, !alias.scope !38, !noalias !35
  %55 = fdiv float %6, %8
  %56 = getelementptr inbounds float, float addrspace(1)* %11, i64 19
  store float %55, float addrspace(1)* %56, align 4, !tbaa !31, !alias.scope !38, !noalias !35
  %57 = tail call float @air.fast_sin.f32(float %6) #4
  %58 = getelementptr inbounds float, float addrspace(1)* %11, i64 20
  store float %57, float addrspace(1)* %58, align 4, !tbaa !31, !alias.scope !38, !noalias !35
  %59 = fmul float %6, 5.000000e-01
  %60 = tail call float @air.fast_exp.f32(float %59) #4
  %61 = getelementptr inbounds float, float addrspace(1)* %11, i64 21
  store float %60, float addrspace(1)* %61, align 4, !tbaa !31, !alias.scope !38, !noalias !35
  %62 = tail call float @air.fast_pow.f32(float %8, float 1.500000e+00) #4
  %63 = getelementptr inbounds float, float addrspace(1)* %11, i64 22
  store float %62, float addrspace(1)* %63, align 4, !tbaa !31, !alias.scope !38, !noalias !35
  ret void
}

; Function Attrs: mustprogress nocallback nofree nosync nounwind readnone speculatable willreturn
declare float @llvm.fmuladd.f32(float, float, float) #1

; Function Attrs: argmemonly mustprogress nofree norecurse nosync nounwind willreturn
define void @halfOracle(float addrspace(1)* nocapture noundef readonly "air-buffer-no-alias" %0, float addrspace(1)* nocapture noundef writeonly "air-buffer-no-alias" %1, i32 noundef %2) local_unnamed_addr #2 {
  %4 = zext i32 %2 to i64
  %5 = getelementptr inbounds float, float addrspace(1)* %0, i64 %4
  %6 = load float, float addrspace(1)* %5, align 4, !tbaa !31, !alias.scope !40, !noalias !43
  %7 = fptrunc float %6 to half
  %8 = fmul float %6, 2.500000e-01
  %9 = fptrunc float %8 to half
  %10 = fpext half %7 to float
  %11 = mul i32 %2, 3
  %12 = zext i32 %11 to i64
  %13 = getelementptr inbounds float, float addrspace(1)* %1, i64 %12
  store float %10, float addrspace(1)* %13, align 4, !tbaa !31, !alias.scope !43, !noalias !40
  %14 = fmul half %9, 0xH3E00
  %15 = fpext half %14 to float
  %16 = add i32 %11, 1
  %17 = zext i32 %16 to i64
  %18 = getelementptr inbounds float, float addrspace(1)* %1, i64 %17
  store float %15, float addrspace(1)* %18, align 4, !tbaa !31, !alias.scope !43, !noalias !40
  %19 = fadd half %7, %9
  %20 = fpext half %19 to float
  %21 = add i32 %11, 2
  %22 = zext i32 %21 to i64
  %23 = getelementptr inbounds float, float addrspace(1)* %1, i64 %22
  store float %20, float addrspace(1)* %23, align 4, !tbaa !31, !alias.scope !43, !noalias !40
  ret void
}

; Function Attrs: argmemonly mustprogress nofree nosync nounwind willreturn
define void @int32Oracle(i32 addrspace(1)* nocapture noundef readonly "air-buffer-no-alias" %0, i32 addrspace(1)* nocapture noundef writeonly "air-buffer-no-alias" %1, i32 noundef %2) local_unnamed_addr #0 {
  %4 = zext i32 %2 to i64
  %5 = getelementptr inbounds i32, i32 addrspace(1)* %0, i64 %4
  %6 = load i32, i32 addrspace(1)* %5, align 4, !tbaa !45, !alias.scope !47, !noalias !50
  %7 = mul i32 %2, 7
  %8 = add i32 %7, 3
  %9 = and i32 %8, 4095
  %10 = zext i32 %9 to i64
  %11 = getelementptr inbounds i32, i32 addrspace(1)* %0, i64 %10
  %12 = load i32, i32 addrspace(1)* %11, align 4, !tbaa !45, !alias.scope !47, !noalias !50
  %13 = or i32 %12, 1
  %14 = lshr i32 %12, 8
  %15 = or i32 %14, 2
  %16 = and i32 %12, 2
  %17 = icmp eq i32 %16, 0
  %18 = sub nsw i32 0, %15
  %19 = select i1 %17, i32 %15, i32 %18
  %20 = shl i32 %2, 4
  %21 = zext i32 %20 to i64
  %22 = getelementptr inbounds i32, i32 addrspace(1)* %1, i64 %21
  %23 = tail call i32 @air.mul_hi.u.i32(i32 %6, i32 %13) #4
  store i32 %23, i32 addrspace(1)* %22, align 4, !tbaa !45, !alias.scope !50, !noalias !47
  %24 = tail call i32 @air.mul_hi.s.i32(i32 %6, i32 %19) #4
  %25 = getelementptr inbounds i32, i32 addrspace(1)* %22, i64 1
  store i32 %24, i32 addrspace(1)* %25, align 4, !tbaa !45, !alias.scope !50, !noalias !47
  %26 = udiv i32 %6, %13
  %27 = getelementptr inbounds i32, i32 addrspace(1)* %22, i64 2
  store i32 %26, i32 addrspace(1)* %27, align 4, !tbaa !45, !alias.scope !50, !noalias !47
  %28 = urem i32 %6, %13
  %29 = getelementptr inbounds i32, i32 addrspace(1)* %22, i64 3
  store i32 %28, i32 addrspace(1)* %29, align 4, !tbaa !45, !alias.scope !50, !noalias !47
  %30 = sdiv i32 %6, %19
  %31 = getelementptr inbounds i32, i32 addrspace(1)* %22, i64 4
  store i32 %30, i32 addrspace(1)* %31, align 4, !tbaa !45, !alias.scope !50, !noalias !47
  %32 = srem i32 %6, %19
  %33 = getelementptr inbounds i32, i32 addrspace(1)* %22, i64 5
  store i32 %32, i32 addrspace(1)* %33, align 4, !tbaa !45, !alias.scope !50, !noalias !47
  %34 = tail call i32 @air.popcount.i32(i32 %6) #4
  %35 = getelementptr inbounds i32, i32 addrspace(1)* %22, i64 6
  store i32 %34, i32 addrspace(1)* %35, align 4, !tbaa !45, !alias.scope !50, !noalias !47
  %36 = tail call i32 @air.clz.i32(i32 %6, i1 false) #4
  %37 = getelementptr inbounds i32, i32 addrspace(1)* %22, i64 7
  store i32 %36, i32 addrspace(1)* %37, align 4, !tbaa !45, !alias.scope !50, !noalias !47
  %38 = tail call i32 @air.ctz.i32(i32 %6, i1 false) #4
  %39 = getelementptr inbounds i32, i32 addrspace(1)* %22, i64 8
  store i32 %38, i32 addrspace(1)* %39, align 4, !tbaa !45, !alias.scope !50, !noalias !47
  %40 = tail call i32 @air.reverse_bits.i32(i32 %6) #4
  %41 = getelementptr inbounds i32, i32 addrspace(1)* %22, i64 9
  store i32 %40, i32 addrspace(1)* %41, align 4, !tbaa !45, !alias.scope !50, !noalias !47
  %42 = and i32 %13, 31
  %43 = tail call i32 @air.rotate.i32(i32 %6, i32 %42) #4
  %44 = getelementptr inbounds i32, i32 addrspace(1)* %22, i64 10
  store i32 %43, i32 addrspace(1)* %44, align 4, !tbaa !45, !alias.scope !50, !noalias !47
  %45 = and i32 %13, 15
  %46 = tail call i32 @air.extract_bits.u.i32(i32 %6, i32 %45, i32 9) #4
  %47 = getelementptr inbounds i32, i32 addrspace(1)* %22, i64 11
  store i32 %46, i32 addrspace(1)* %47, align 4, !tbaa !45, !alias.scope !50, !noalias !47
  %48 = lshr i32 %12, 4
  %49 = and i32 %48, 15
  %50 = tail call i32 @air.insert_bits.u.i32(i32 %6, i32 %13, i32 %49, i32 7) #4
  %51 = getelementptr inbounds i32, i32 addrspace(1)* %22, i64 12
  store i32 %50, i32 addrspace(1)* %51, align 4, !tbaa !45, !alias.scope !50, !noalias !47
  %52 = tail call i32 @air.abs_diff.s.i32(i32 %6, i32 %19) #4
  %53 = getelementptr inbounds i32, i32 addrspace(1)* %22, i64 13
  store i32 %52, i32 addrspace(1)* %53, align 4, !tbaa !45, !alias.scope !50, !noalias !47
  %54 = tail call i32 @air.add_sat.u.i32(i32 %6, i32 %13) #4
  %55 = getelementptr inbounds i32, i32 addrspace(1)* %22, i64 14
  store i32 %54, i32 addrspace(1)* %55, align 4, !tbaa !45, !alias.scope !50, !noalias !47
  %56 = tail call i32 @air.add_sat.s.i32(i32 %6, i32 %19) #4
  %57 = getelementptr inbounds i32, i32 addrspace(1)* %22, i64 15
  store i32 %56, i32 addrspace(1)* %57, align 4, !tbaa !45, !alias.scope !50, !noalias !47
  ret void
}

; Function Attrs: argmemonly mustprogress nofree norecurse nosync nounwind willreturn
define void @int64Oracle(i64 addrspace(1)* nocapture noundef readonly "air-buffer-no-alias" %0, i64 addrspace(1)* nocapture noundef writeonly "air-buffer-no-alias" %1, i32 noundef %2) local_unnamed_addr #2 {
  %4 = zext i32 %2 to i64
  %5 = getelementptr inbounds i64, i64 addrspace(1)* %0, i64 %4
  %6 = load i64, i64 addrspace(1)* %5, align 8, !tbaa !52, !alias.scope !54, !noalias !57
  %7 = mul i32 %2, 13
  %8 = add i32 %7, 5
  %9 = and i32 %8, 1023
  %10 = zext i32 %9 to i64
  %11 = getelementptr inbounds i64, i64 addrspace(1)* %0, i64 %10
  %12 = load i64, i64 addrspace(1)* %11, align 8, !tbaa !52, !alias.scope !54, !noalias !57
  %13 = or i64 %12, 1
  %14 = lshr i64 %12, 20
  %15 = or i64 %14, 2
  %16 = and i64 %12, 2
  %17 = icmp eq i64 %16, 0
  %18 = sub nsw i64 0, %15
  %19 = select i1 %17, i64 %15, i64 %18
  %20 = mul i32 %2, 6
  %21 = zext i32 %20 to i64
  %22 = getelementptr inbounds i64, i64 addrspace(1)* %1, i64 %21
  %23 = mul i64 %13, %6
  store i64 %23, i64 addrspace(1)* %22, align 8, !tbaa !52, !alias.scope !57, !noalias !54
  %24 = udiv i64 %6, %13
  %25 = getelementptr inbounds i64, i64 addrspace(1)* %22, i64 1
  store i64 %24, i64 addrspace(1)* %25, align 8, !tbaa !52, !alias.scope !57, !noalias !54
  %26 = urem i64 %6, %13
  %27 = getelementptr inbounds i64, i64 addrspace(1)* %22, i64 2
  store i64 %26, i64 addrspace(1)* %27, align 8, !tbaa !52, !alias.scope !57, !noalias !54
  %28 = sdiv i64 %6, %19
  %29 = getelementptr inbounds i64, i64 addrspace(1)* %22, i64 3
  store i64 %28, i64 addrspace(1)* %29, align 8, !tbaa !52, !alias.scope !57, !noalias !54
  %30 = and i64 %13, 63
  %31 = shl i64 %6, %30
  %32 = lshr i64 %12, 6
  %33 = and i64 %32, 63
  %34 = lshr i64 %6, %33
  %35 = xor i64 %31, %34
  %36 = getelementptr inbounds i64, i64 addrspace(1)* %22, i64 4
  store i64 %35, i64 addrspace(1)* %36, align 8, !tbaa !52, !alias.scope !57, !noalias !54
  %37 = ashr i64 %6, %30
  %38 = getelementptr inbounds i64, i64 addrspace(1)* %22, i64 5
  store i64 %37, i64 addrspace(1)* %38, align 8, !tbaa !52, !alias.scope !57, !noalias !54
  ret void
}

; Function Attrs: mustprogress nofree nosync nounwind readnone willreturn
declare float @air.fabs.f32(float) local_unnamed_addr #3

; Function Attrs: mustprogress nofree nosync nounwind readnone willreturn
declare float @air.sin.f32(float) local_unnamed_addr #3

; Function Attrs: mustprogress nofree nosync nounwind readnone willreturn
declare float @air.cos.f32(float) local_unnamed_addr #3

; Function Attrs: mustprogress nofree nosync nounwind readnone willreturn
declare float @air.tan.f32(float) local_unnamed_addr #3

; Function Attrs: mustprogress nofree nosync nounwind readnone willreturn
declare float @air.exp.f32(float) local_unnamed_addr #3

; Function Attrs: mustprogress nofree nosync nounwind readnone willreturn
declare float @air.exp2.f32(float) local_unnamed_addr #3

; Function Attrs: mustprogress nofree nosync nounwind readnone willreturn
declare float @air.log.f32(float) local_unnamed_addr #3

; Function Attrs: mustprogress nofree nosync nounwind readnone willreturn
declare float @air.log2.f32(float) local_unnamed_addr #3

; Function Attrs: mustprogress nofree nosync nounwind readnone willreturn
declare float @air.pow.f32(float, float) local_unnamed_addr #3

; Function Attrs: mustprogress nofree nosync nounwind readnone willreturn
declare float @air.sqrt.f32(float) local_unnamed_addr #3

; Function Attrs: mustprogress nofree nosync nounwind readnone willreturn
declare float @air.rsqrt.f32(float) local_unnamed_addr #3

; Function Attrs: mustprogress nofree nosync nounwind readnone willreturn
declare float @air.atan2.f32(float, float) local_unnamed_addr #3

; Function Attrs: mustprogress nofree nosync nounwind readnone willreturn
declare float @air.fma.f32(float, float, float) local_unnamed_addr #3

; Function Attrs: mustprogress nofree nosync nounwind readnone willreturn
declare float @air.fmod.f32(float, float) local_unnamed_addr #3

; Function Attrs: mustprogress nofree nosync nounwind readnone willreturn
declare float @air.floor.f32(float) local_unnamed_addr #3

; Function Attrs: mustprogress nofree nosync nounwind readnone willreturn
declare float @air.round.f32(float) local_unnamed_addr #3

; Function Attrs: mustprogress nofree nosync nounwind readnone willreturn
declare float @air.trunc.f32(float) local_unnamed_addr #3

; Function Attrs: mustprogress nofree nosync nounwind readnone willreturn
declare float @air.fract.f32(float) local_unnamed_addr #3

; Function Attrs: mustprogress nofree nosync nounwind readnone willreturn
declare float @air.asin.f32(float) local_unnamed_addr #3

; Function Attrs: mustprogress nofree nosync nounwind readnone willreturn
declare float @air.tanh.f32(float) local_unnamed_addr #3

; Function Attrs: mustprogress nofree nosync nounwind readnone willreturn
declare float @air.fast_sin.f32(float) local_unnamed_addr #3

; Function Attrs: mustprogress nofree nosync nounwind readnone willreturn
declare float @air.fast_exp.f32(float) local_unnamed_addr #3

; Function Attrs: mustprogress nofree nosync nounwind readnone willreturn
declare float @air.fast_pow.f32(float, float) local_unnamed_addr #3

; Function Attrs: mustprogress nofree nosync nounwind readnone willreturn
declare i32 @air.mul_hi.u.i32(i32, i32) local_unnamed_addr #3

; Function Attrs: mustprogress nofree nosync nounwind readnone willreturn
declare i32 @air.mul_hi.s.i32(i32, i32) local_unnamed_addr #3

; Function Attrs: mustprogress nofree nosync nounwind readnone willreturn
declare i32 @air.popcount.i32(i32) local_unnamed_addr #3

; Function Attrs: mustprogress nofree nosync nounwind readnone willreturn
declare i32 @air.clz.i32(i32, i1) local_unnamed_addr #3

; Function Attrs: mustprogress nofree nosync nounwind readnone willreturn
declare i32 @air.ctz.i32(i32, i1) local_unnamed_addr #3

; Function Attrs: mustprogress nofree nosync nounwind readnone willreturn
declare i32 @air.reverse_bits.i32(i32) local_unnamed_addr #3

; Function Attrs: mustprogress nofree nosync nounwind readnone willreturn
declare i32 @air.rotate.i32(i32, i32) local_unnamed_addr #3

; Function Attrs: mustprogress nofree nosync nounwind readnone willreturn
declare i32 @air.extract_bits.u.i32(i32, i32, i32) local_unnamed_addr #3

; Function Attrs: mustprogress nofree nosync nounwind readnone willreturn
declare i32 @air.insert_bits.u.i32(i32, i32, i32, i32) local_unnamed_addr #3

; Function Attrs: mustprogress nofree nosync nounwind readnone willreturn
declare i32 @air.abs_diff.s.i32(i32, i32) local_unnamed_addr #3

; Function Attrs: mustprogress nofree nosync nounwind readnone willreturn
declare i32 @air.add_sat.u.i32(i32, i32) local_unnamed_addr #3

; Function Attrs: mustprogress nofree nosync nounwind readnone willreturn
declare i32 @air.add_sat.s.i32(i32, i32) local_unnamed_addr #3

attributes #0 = { argmemonly mustprogress nofree nosync nounwind willreturn "frame-pointer"="all" "min-legal-vector-width"="0" "no-builtins" "no-trapping-math"="true" "stack-protector-buffer-size"="8" }
attributes #1 = { mustprogress nocallback nofree nosync nounwind readnone speculatable willreturn }
attributes #2 = { argmemonly mustprogress nofree norecurse nosync nounwind willreturn "frame-pointer"="all" "min-legal-vector-width"="0" "no-builtins" "no-trapping-math"="true" "stack-protector-buffer-size"="8" }
attributes #3 = { mustprogress nofree nosync nounwind readnone willreturn }
attributes #4 = { nounwind readnone willreturn }

!llvm.module.flags = !{!0, !1, !2, !3, !4, !5, !6, !7, !8}
!air.kernel = !{!9, !15, !16, !20}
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
!9 = !{void (float addrspace(1)*, float addrspace(1)*, i32)* @mathOracle, !10, !11}
!10 = !{}
!11 = !{!12, !13, !14}
!12 = !{i32 0, !"air.buffer", !"air.location_index", i32 0, i32 1, !"air.read", !"air.address_space", i32 1, !"air.arg_type_size", i32 4, !"air.arg_type_align_size", i32 4, !"air.arg_type_name", !"float", !"air.arg_name", !"in"}
!13 = !{i32 1, !"air.buffer", !"air.location_index", i32 1, i32 1, !"air.read_write", !"air.address_space", i32 1, !"air.arg_type_size", i32 4, !"air.arg_type_align_size", i32 4, !"air.arg_type_name", !"float", !"air.arg_name", !"out"}
!14 = !{i32 2, !"air.thread_position_in_grid", !"air.arg_type_name", !"uint", !"air.arg_name", !"i"}
!15 = !{void (float addrspace(1)*, float addrspace(1)*, i32)* @halfOracle, !10, !11}
!16 = !{void (i32 addrspace(1)*, i32 addrspace(1)*, i32)* @int32Oracle, !10, !17}
!17 = !{!18, !19, !14}
!18 = !{i32 0, !"air.buffer", !"air.location_index", i32 0, i32 1, !"air.read", !"air.address_space", i32 1, !"air.arg_type_size", i32 4, !"air.arg_type_align_size", i32 4, !"air.arg_type_name", !"uint", !"air.arg_name", !"in"}
!19 = !{i32 1, !"air.buffer", !"air.location_index", i32 1, i32 1, !"air.read_write", !"air.address_space", i32 1, !"air.arg_type_size", i32 4, !"air.arg_type_align_size", i32 4, !"air.arg_type_name", !"uint", !"air.arg_name", !"out"}
!20 = !{void (i64 addrspace(1)*, i64 addrspace(1)*, i32)* @int64Oracle, !10, !21}
!21 = !{!22, !23, !14}
!22 = !{i32 0, !"air.buffer", !"air.location_index", i32 0, i32 1, !"air.read", !"air.address_space", i32 1, !"air.arg_type_size", i32 8, !"air.arg_type_align_size", i32 8, !"air.arg_type_name", !"ulong", !"air.arg_name", !"in"}
!23 = !{i32 1, !"air.buffer", !"air.location_index", i32 1, i32 1, !"air.read_write", !"air.address_space", i32 1, !"air.arg_type_size", i32 8, !"air.arg_type_align_size", i32 8, !"air.arg_type_name", !"ulong", !"air.arg_name", !"out"}
!24 = !{!"air.compile.denorms_disable"}
!25 = !{!"air.compile.fast_math_disable"}
!26 = !{!"air.compile.framebuffer_fetch_enable"}
!27 = !{!"Apple metal version 32023.883 (metalfe-32023.883)"}
!28 = !{i32 2, i32 8, i32 0}
!29 = !{!"Metal", i32 3, i32 2, i32 0}
!30 = !{!"/Users/ike/Downloads/air-corpus-r3/src/metaltest/math.metal"}
!31 = !{!32, !32, i64 0}
!32 = !{!"float", !33, i64 0}
!33 = !{!"omnipotent char", !34, i64 0}
!34 = !{!"Simple C++ TBAA"}
!35 = !{!36}
!36 = distinct !{!36, !37, !"air-alias-scope-arg(0)"}
!37 = distinct !{!37, !"air-alias-scopes(mathOracle)"}
!38 = !{!39}
!39 = distinct !{!39, !37, !"air-alias-scope-arg(1)"}
!40 = !{!41}
!41 = distinct !{!41, !42, !"air-alias-scope-arg(0)"}
!42 = distinct !{!42, !"air-alias-scopes(halfOracle)"}
!43 = !{!44}
!44 = distinct !{!44, !42, !"air-alias-scope-arg(1)"}
!45 = !{!46, !46, i64 0}
!46 = !{!"int", !33, i64 0}
!47 = !{!48}
!48 = distinct !{!48, !49, !"air-alias-scope-arg(0)"}
!49 = distinct !{!49, !"air-alias-scopes(int32Oracle)"}
!50 = !{!51}
!51 = distinct !{!51, !49, !"air-alias-scope-arg(1)"}
!52 = !{!53, !53, i64 0}
!53 = !{!"long", !33, i64 0}
!54 = !{!55}
!55 = distinct !{!55, !56, !"air-alias-scope-arg(0)"}
!56 = distinct !{!56, !"air-alias-scopes(int64Oracle)"}
!57 = !{!58}
!58 = distinct !{!58, !56, !"air-alias-scope-arg(1)"}
