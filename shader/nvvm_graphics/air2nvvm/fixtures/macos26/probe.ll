source_filename = "probe.metal"
target datalayout = "e-p:64:64:64-i1:8:8-i8:8:8-i16:16:16-i32:32:32-i64:64:64-f32:32:32-f64:64:64-v16:16:16-v24:32:32-v32:32:32-v48:64:64-v64:64:64-v96:128:128-v128:128:128-v192:256:256-v256:256:256-v512:512:512-v1024:1024:1024-n8:16:32"
target triple = "air64_v28-apple-macosx26.0.0"

@_ZZ6p_simdPU9MTLdeviceKfPU9MTLdevicefPU11MTLconstantKmPU9MTLdeviceKDhPU9MTLdeviceDhE2tg = internal addrspace(3) global [256 x float] undef, align 4

; Function Attrs: convergent mustprogress nounwind willreturn
define void @p_simd(ptr addrspace(1) nocapture noundef readonly "air-buffer-no-alias" %0, ptr addrspace(1) nocapture noundef writeonly "air-buffer-no-alias" %1, ptr addrspace(2) nocapture noundef readonly "air-buffer-no-alias" %2, ptr addrspace(1) nocapture noundef readonly "air-buffer-no-alias" %3, ptr addrspace(1) nocapture noundef writeonly "air-buffer-no-alias" %4) local_unnamed_addr #0 {
  %6 = tail call fast <64 x float> @air.simdgroup_matrix_8x8_load.v64f32.p1f32(ptr addrspace(1) nocapture readonly %0, <2 x i64> <i64 16, i64 8>, <2 x i64> <i64 1, i64 16>, <2 x i64> <i64 2, i64 3>) #6
  tail call void @air.simdgroup_matrix_8x8_store.v64f32.p1f32(<64 x float> %6, ptr addrspace(1) nocapture writeonly %1, <2 x i64> <i64 24, i64 8>, <2 x i64> <i64 1, i64 24>, <2 x i64> <i64 4, i64 5>) #7
  %7 = tail call fast <64 x float> @air.simdgroup_matrix_8x8_load.v64f32.p1f32(ptr addrspace(1) nocapture readonly %0, <2 x i64> <i64 8, i64 32>, <2 x i64> <i64 32, i64 1>, <2 x i64> <i64 7, i64 6>) #6
  tail call void @air.simdgroup_matrix_8x8_store.v64f32.p1f32(<64 x float> %7, ptr addrspace(1) nocapture writeonly %1, <2 x i64> <i64 8, i64 40>, <2 x i64> <i64 40, i64 1>, <2 x i64> <i64 11, i64 9>) #7
  %8 = load i64, ptr addrspace(2) %2, align 8, !tbaa !34, !alias.scope !38, !noalias !41
  %9 = getelementptr inbounds i64, ptr addrspace(2) %2, i64 1
  %10 = load i64, ptr addrspace(2) %9, align 8, !tbaa !34, !alias.scope !38, !noalias !41
  %11 = insertelement <2 x i64> undef, i64 %10, i64 0
  %12 = getelementptr inbounds i64, ptr addrspace(2) %2, i64 2
  %13 = load i64, ptr addrspace(2) %12, align 8, !tbaa !34, !alias.scope !38, !noalias !41
  %14 = insertelement <2 x i64> %11, i64 %13, i64 1
  %15 = getelementptr inbounds i64, ptr addrspace(2) %2, i64 3
  %16 = load i64, ptr addrspace(2) %15, align 8, !tbaa !34, !alias.scope !38, !noalias !41
  %17 = icmp ne i64 %16, 0
  %18 = insertelement <2 x i64> <i64 poison, i64 8>, i64 %8, i64 0
  %19 = insertelement <2 x i64> <i64 8, i64 poison>, i64 %8, i64 1
  %20 = select i1 %17, <2 x i64> %19, <2 x i64> %18
  %21 = insertelement <2 x i64> <i64 1, i64 poison>, i64 %8, i64 1
  %22 = shufflevector <2 x i64> %21, <2 x i64> poison, <2 x i32> <i32 1, i32 0>
  %23 = select i1 %17, <2 x i64> %22, <2 x i64> %21
  %24 = shufflevector <2 x i64> %14, <2 x i64> poison, <2 x i32> <i32 1, i32 0>
  %25 = select i1 %17, <2 x i64> %24, <2 x i64> %14
  %26 = tail call fast <64 x float> @air.simdgroup_matrix_8x8_load.v64f32.p1f32(ptr addrspace(1) nocapture readonly %0, <2 x i64> %20, <2 x i64> %23, <2 x i64> %25) #6
  %27 = getelementptr inbounds i64, ptr addrspace(2) %2, i64 4
  %28 = load i64, ptr addrspace(2) %27, align 8, !tbaa !34, !alias.scope !38, !noalias !41
  %29 = getelementptr inbounds i64, ptr addrspace(2) %2, i64 5
  %30 = load i64, ptr addrspace(2) %29, align 8, !tbaa !34, !alias.scope !38, !noalias !41
  %31 = insertelement <2 x i64> undef, i64 %30, i64 0
  %32 = getelementptr inbounds i64, ptr addrspace(2) %2, i64 6
  %33 = load i64, ptr addrspace(2) %32, align 8, !tbaa !34, !alias.scope !38, !noalias !41
  %34 = insertelement <2 x i64> %31, i64 %33, i64 1
  %35 = getelementptr inbounds i64, ptr addrspace(2) %2, i64 7
  %36 = load i64, ptr addrspace(2) %35, align 8, !tbaa !34, !alias.scope !38, !noalias !41
  %37 = icmp ne i64 %36, 0
  %38 = insertelement <2 x i64> <i64 poison, i64 8>, i64 %28, i64 0
  %39 = insertelement <2 x i64> <i64 8, i64 poison>, i64 %28, i64 1
  %40 = select i1 %37, <2 x i64> %39, <2 x i64> %38
  %41 = insertelement <2 x i64> <i64 1, i64 poison>, i64 %28, i64 1
  %42 = shufflevector <2 x i64> %41, <2 x i64> poison, <2 x i32> <i32 1, i32 0>
  %43 = select i1 %37, <2 x i64> %42, <2 x i64> %41
  %44 = shufflevector <2 x i64> %34, <2 x i64> poison, <2 x i32> <i32 1, i32 0>
  %45 = select i1 %37, <2 x i64> %44, <2 x i64> %34
  tail call void @air.simdgroup_matrix_8x8_store.v64f32.p1f32(<64 x float> %26, ptr addrspace(1) nocapture writeonly %1, <2 x i64> %40, <2 x i64> %43, <2 x i64> %45) #7
  tail call void @air.simdgroup_matrix_8x8_store.v64f32.p3f32(<64 x float> %26, ptr addrspace(3) nocapture writeonly @_ZZ6p_simdPU9MTLdeviceKfPU9MTLdevicefPU11MTLconstantKmPU9MTLdeviceKDhPU9MTLdeviceDhE2tg, <2 x i64> <i64 12, i64 8>, <2 x i64> <i64 1, i64 12>, <2 x i64> <i64 1, i64 0>) #7
  %46 = tail call fast <64 x float> @air.simdgroup_matrix_8x8_load.v64f32.p3f32(ptr addrspace(3) nocapture readonly @_ZZ6p_simdPU9MTLdeviceKfPU9MTLdevicefPU11MTLconstantKmPU9MTLdeviceKDhPU9MTLdeviceDhE2tg, <2 x i64> <i64 12, i64 8>, <2 x i64> <i64 1, i64 12>, <2 x i64> <i64 0, i64 1>) #6
  tail call void @air.simdgroup_matrix_8x8_store.v64f32.p1f32(<64 x float> %46, ptr addrspace(1) nocapture writeonly %1, <2 x i64> splat (i64 8), <2 x i64> <i64 1, i64 8>, <2 x i64> zeroinitializer) #7
  %47 = tail call fast <64 x half> @air.simdgroup_matrix_8x8_load.v64f16.p1f16(ptr addrspace(1) nocapture readonly %3, <2 x i64> splat (i64 8), <2 x i64> <i64 1, i64 8>, <2 x i64> zeroinitializer) #6
  tail call void @air.simdgroup_matrix_8x8_store.v64f16.p1f16(<64 x half> %47, ptr addrspace(1) nocapture writeonly %4, <2 x i64> splat (i64 8), <2 x i64> <i64 1, i64 8>, <2 x i64> zeroinitializer) #7
  ret void
}

; Function Attrs: mustprogress nounwind willreturn
define void @p_tex(ptr addrspace(1) %0, ptr addrspace(1) %1, ptr addrspace(1) %2, ptr addrspace(1) %3, ptr addrspace(1) %4, ptr addrspace(1) %5, ptr addrspace(1) nocapture noundef "air-buffer-no-alias" %6, <3 x i32> noundef %7) local_unnamed_addr #1 {
  %9 = alloca <4 x i32>, align 16
  %10 = bitcast ptr %9 to ptr
  call void @llvm.lifetime.start.p0(i64 16, ptr nonnull %10) #8
  store <4 x i32> splat (i32 9), ptr %9, align 16, !tbaa !46
  %11 = extractelement <3 x i32> %7, i64 0
  %12 = tail call <4 x i32> @air.atomic_fetch_add_explicit_texture_1d.u.v4i32(ptr addrspace(1) nocapture %0, i32 %11, <4 x i32> splat (i32 1), i32 0, i32 3) #9
  %13 = extractelement <4 x i32> %12, i64 0
  %14 = load i32, ptr addrspace(1) %6, align 4, !tbaa !47, !alias.scope !49, !noalias !52
  %15 = add i32 %14, %13
  store i32 %15, ptr addrspace(1) %6, align 4, !tbaa !47, !alias.scope !49, !noalias !52
  %16 = tail call <4 x i32> @air.atomic_load_explicit_texture_1d.u.v4i32(ptr addrspace(1) nocapture %0, i32 %11, i32 0, i32 3) #9
  %17 = extractelement <4 x i32> %16, i64 0
  %18 = getelementptr inbounds i32, ptr addrspace(1) %6, i64 1
  %19 = load i32, ptr addrspace(1) %18, align 4, !tbaa !47, !alias.scope !49, !noalias !52
  %20 = add i32 %19, %17
  store i32 %20, ptr addrspace(1) %18, align 4, !tbaa !47, !alias.scope !49, !noalias !52
  tail call void @air.atomic_store_explicit_texture_1d.u.v4i32(ptr addrspace(1) nocapture %0, <4 x i32> splat (i32 3), i32 %11, i32 0, i32 3) #9
  %21 = tail call <4 x i32> @air.atomic_exchange_explicit_texture_1d.u.v4i32(ptr addrspace(1) nocapture %0, i32 %11, <4 x i32> splat (i32 5), i32 0, i32 3) #9
  %22 = extractelement <4 x i32> %21, i64 0
  %23 = getelementptr inbounds i32, ptr addrspace(1) %6, i64 2
  %24 = load i32, ptr addrspace(1) %23, align 4, !tbaa !47, !alias.scope !49, !noalias !52
  %25 = add i32 %24, %22
  store i32 %25, ptr addrspace(1) %23, align 4, !tbaa !47, !alias.scope !49, !noalias !52
  %26 = call i1 @air.atomic_compare_exchange_weak_explicit_texture_1d.u.v4i32(ptr addrspace(1) nocapture %0, i32 %11, ptr nonnull %9, <4 x i32> splat (i32 11), i32 0, i32 0, i32 3) #9
  %27 = zext i1 %26 to i32
  %28 = getelementptr inbounds i32, ptr addrspace(1) %6, i64 3
  %29 = load i32, ptr addrspace(1) %28, align 4, !tbaa !47, !alias.scope !49, !noalias !52
  %30 = add i32 %29, %27
  store i32 %30, ptr addrspace(1) %28, align 4, !tbaa !47, !alias.scope !49, !noalias !52
  %31 = extractelement <3 x i32> %7, i64 1
  %32 = call <4 x i32> @air.atomic_fetch_add_explicit_texture_1d_array.u.v4i32(ptr addrspace(1) nocapture %1, i32 %11, i32 %31, <4 x i32> splat (i32 1), i32 0, i32 3) #9
  %33 = extractelement <4 x i32> %32, i64 0
  %34 = load i32, ptr addrspace(1) %6, align 4, !tbaa !47, !alias.scope !49, !noalias !52
  %35 = add i32 %34, %33
  store i32 %35, ptr addrspace(1) %6, align 4, !tbaa !47, !alias.scope !49, !noalias !52
  %36 = call <4 x i32> @air.atomic_load_explicit_texture_1d_array.u.v4i32(ptr addrspace(1) nocapture %1, i32 %11, i32 %31, i32 0, i32 3) #9
  %37 = extractelement <4 x i32> %36, i64 0
  %38 = load i32, ptr addrspace(1) %18, align 4, !tbaa !47, !alias.scope !49, !noalias !52
  %39 = add i32 %38, %37
  store i32 %39, ptr addrspace(1) %18, align 4, !tbaa !47, !alias.scope !49, !noalias !52
  call void @air.atomic_store_explicit_texture_1d_array.u.v4i32(ptr addrspace(1) nocapture %1, <4 x i32> splat (i32 3), i32 %11, i32 %31, i32 0, i32 3) #9
  %40 = call <4 x i32> @air.atomic_exchange_explicit_texture_1d_array.u.v4i32(ptr addrspace(1) nocapture %1, i32 %11, i32 %31, <4 x i32> splat (i32 5), i32 0, i32 3) #9
  %41 = extractelement <4 x i32> %40, i64 0
  %42 = load i32, ptr addrspace(1) %23, align 4, !tbaa !47, !alias.scope !49, !noalias !52
  %43 = add i32 %42, %41
  store i32 %43, ptr addrspace(1) %23, align 4, !tbaa !47, !alias.scope !49, !noalias !52
  %44 = call i1 @air.atomic_compare_exchange_weak_explicit_texture_1d_array.u.v4i32(ptr addrspace(1) nocapture %1, i32 %11, i32 %31, ptr nonnull %9, <4 x i32> splat (i32 11), i32 0, i32 0, i32 3) #9
  %45 = zext i1 %44 to i32
  %46 = load i32, ptr addrspace(1) %28, align 4, !tbaa !47, !alias.scope !49, !noalias !52
  %47 = add i32 %46, %45
  store i32 %47, ptr addrspace(1) %28, align 4, !tbaa !47, !alias.scope !49, !noalias !52
  %48 = shufflevector <3 x i32> %7, <3 x i32> poison, <2 x i32> <i32 0, i32 1>
  %49 = call <4 x i32> @air.atomic_fetch_add_explicit_texture_2d.u.v4i32(ptr addrspace(1) nocapture %2, <2 x i32> %48, <2 x i32> zeroinitializer, <4 x i32> splat (i32 1), i32 0, i32 3) #9
  %50 = extractelement <4 x i32> %49, i64 0
  %51 = load i32, ptr addrspace(1) %6, align 4, !tbaa !47, !alias.scope !49, !noalias !52
  %52 = add i32 %51, %50
  store i32 %52, ptr addrspace(1) %6, align 4, !tbaa !47, !alias.scope !49, !noalias !52
  %53 = call <4 x i32> @air.atomic_load_explicit_texture_2d.u.v4i32(ptr addrspace(1) nocapture %2, <2 x i32> %48, <2 x i32> zeroinitializer, i32 0, i32 3) #9
  %54 = extractelement <4 x i32> %53, i64 0
  %55 = load i32, ptr addrspace(1) %18, align 4, !tbaa !47, !alias.scope !49, !noalias !52
  %56 = add i32 %55, %54
  store i32 %56, ptr addrspace(1) %18, align 4, !tbaa !47, !alias.scope !49, !noalias !52
  call void @air.atomic_store_explicit_texture_2d.u.v4i32(ptr addrspace(1) nocapture %2, <4 x i32> splat (i32 3), <2 x i32> %48, <2 x i32> zeroinitializer, i32 0, i32 3) #9
  %57 = call <4 x i32> @air.atomic_exchange_explicit_texture_2d.u.v4i32(ptr addrspace(1) nocapture %2, <2 x i32> %48, <2 x i32> zeroinitializer, <4 x i32> splat (i32 5), i32 0, i32 3) #9
  %58 = extractelement <4 x i32> %57, i64 0
  %59 = load i32, ptr addrspace(1) %23, align 4, !tbaa !47, !alias.scope !49, !noalias !52
  %60 = add i32 %59, %58
  store i32 %60, ptr addrspace(1) %23, align 4, !tbaa !47, !alias.scope !49, !noalias !52
  %61 = call i1 @air.atomic_compare_exchange_weak_explicit_texture_2d.u.v4i32(ptr addrspace(1) nocapture %2, <2 x i32> %48, <2 x i32> zeroinitializer, ptr nonnull %9, <4 x i32> splat (i32 11), i32 0, i32 0, i32 3) #9
  %62 = zext i1 %61 to i32
  %63 = load i32, ptr addrspace(1) %28, align 4, !tbaa !47, !alias.scope !49, !noalias !52
  %64 = add i32 %63, %62
  store i32 %64, ptr addrspace(1) %28, align 4, !tbaa !47, !alias.scope !49, !noalias !52
  %65 = extractelement <3 x i32> %7, i64 2
  %66 = call <4 x i32> @air.atomic_fetch_add_explicit_texture_2d_array.u.v4i32(ptr addrspace(1) nocapture %3, <2 x i32> %48, i32 %65, <2 x i32> zeroinitializer, <4 x i32> splat (i32 1), i32 0, i32 3) #9
  %67 = extractelement <4 x i32> %66, i64 0
  %68 = load i32, ptr addrspace(1) %6, align 4, !tbaa !47, !alias.scope !49, !noalias !52
  %69 = add i32 %68, %67
  store i32 %69, ptr addrspace(1) %6, align 4, !tbaa !47, !alias.scope !49, !noalias !52
  %70 = call <4 x i32> @air.atomic_load_explicit_texture_2d_array.u.v4i32(ptr addrspace(1) nocapture %3, <2 x i32> %48, i32 %65, <2 x i32> zeroinitializer, i32 0, i32 3) #9
  %71 = extractelement <4 x i32> %70, i64 0
  %72 = load i32, ptr addrspace(1) %18, align 4, !tbaa !47, !alias.scope !49, !noalias !52
  %73 = add i32 %72, %71
  store i32 %73, ptr addrspace(1) %18, align 4, !tbaa !47, !alias.scope !49, !noalias !52
  call void @air.atomic_store_explicit_texture_2d_array.u.v4i32(ptr addrspace(1) nocapture %3, <4 x i32> splat (i32 3), <2 x i32> %48, i32 %65, <2 x i32> zeroinitializer, i32 0, i32 3) #9
  %74 = call <4 x i32> @air.atomic_exchange_explicit_texture_2d_array.u.v4i32(ptr addrspace(1) nocapture %3, <2 x i32> %48, i32 %65, <2 x i32> zeroinitializer, <4 x i32> splat (i32 5), i32 0, i32 3) #9
  %75 = extractelement <4 x i32> %74, i64 0
  %76 = load i32, ptr addrspace(1) %23, align 4, !tbaa !47, !alias.scope !49, !noalias !52
  %77 = add i32 %76, %75
  store i32 %77, ptr addrspace(1) %23, align 4, !tbaa !47, !alias.scope !49, !noalias !52
  %78 = call i1 @air.atomic_compare_exchange_weak_explicit_texture_2d_array.u.v4i32(ptr addrspace(1) nocapture %3, <2 x i32> %48, i32 %65, <2 x i32> zeroinitializer, ptr nonnull %9, <4 x i32> splat (i32 11), i32 0, i32 0, i32 3) #9
  %79 = zext i1 %78 to i32
  %80 = load i32, ptr addrspace(1) %28, align 4, !tbaa !47, !alias.scope !49, !noalias !52
  %81 = add i32 %80, %79
  store i32 %81, ptr addrspace(1) %28, align 4, !tbaa !47, !alias.scope !49, !noalias !52
  %82 = call <4 x i32> @air.atomic_fetch_add_explicit_texture_3d.u.v4i32(ptr addrspace(1) nocapture %4, <3 x i32> %7, <3 x i32> zeroinitializer, <4 x i32> splat (i32 1), i32 0, i32 3) #9
  %83 = extractelement <4 x i32> %82, i64 0
  %84 = load i32, ptr addrspace(1) %6, align 4, !tbaa !47, !alias.scope !49, !noalias !52
  %85 = add i32 %84, %83
  store i32 %85, ptr addrspace(1) %6, align 4, !tbaa !47, !alias.scope !49, !noalias !52
  %86 = call <4 x i32> @air.atomic_load_explicit_texture_3d.u.v4i32(ptr addrspace(1) nocapture %4, <3 x i32> %7, <3 x i32> zeroinitializer, i32 0, i32 3) #9
  %87 = extractelement <4 x i32> %86, i64 0
  %88 = load i32, ptr addrspace(1) %18, align 4, !tbaa !47, !alias.scope !49, !noalias !52
  %89 = add i32 %88, %87
  store i32 %89, ptr addrspace(1) %18, align 4, !tbaa !47, !alias.scope !49, !noalias !52
  call void @air.atomic_store_explicit_texture_3d.u.v4i32(ptr addrspace(1) nocapture %4, <4 x i32> splat (i32 3), <3 x i32> %7, <3 x i32> zeroinitializer, i32 0, i32 3) #9
  %90 = call <4 x i32> @air.atomic_exchange_explicit_texture_3d.u.v4i32(ptr addrspace(1) nocapture %4, <3 x i32> %7, <3 x i32> zeroinitializer, <4 x i32> splat (i32 5), i32 0, i32 3) #9
  %91 = extractelement <4 x i32> %90, i64 0
  %92 = load i32, ptr addrspace(1) %23, align 4, !tbaa !47, !alias.scope !49, !noalias !52
  %93 = add i32 %92, %91
  store i32 %93, ptr addrspace(1) %23, align 4, !tbaa !47, !alias.scope !49, !noalias !52
  %94 = call i1 @air.atomic_compare_exchange_weak_explicit_texture_3d.u.v4i32(ptr addrspace(1) nocapture %4, <3 x i32> %7, <3 x i32> zeroinitializer, ptr nonnull %9, <4 x i32> splat (i32 11), i32 0, i32 0, i32 3) #9
  %95 = zext i1 %94 to i32
  %96 = load i32, ptr addrspace(1) %28, align 4, !tbaa !47, !alias.scope !49, !noalias !52
  %97 = add i32 %96, %95
  store i32 %97, ptr addrspace(1) %28, align 4, !tbaa !47, !alias.scope !49, !noalias !52
  %98 = call <4 x i32> @air.atomic_fetch_add_explicit_texture_buffer_1d.u.v4i32(ptr addrspace(1) nocapture %5, i32 %11, <4 x i32> splat (i32 1), i32 0, i32 3) #9
  %99 = extractelement <4 x i32> %98, i64 0
  %100 = load i32, ptr addrspace(1) %6, align 4, !tbaa !47, !alias.scope !49, !noalias !52
  %101 = add i32 %100, %99
  store i32 %101, ptr addrspace(1) %6, align 4, !tbaa !47, !alias.scope !49, !noalias !52
  %102 = call <4 x i32> @air.atomic_load_explicit_texture_buffer_1d.u.v4i32(ptr addrspace(1) nocapture %5, i32 %11, i32 0, i32 3) #9
  %103 = extractelement <4 x i32> %102, i64 0
  %104 = load i32, ptr addrspace(1) %18, align 4, !tbaa !47, !alias.scope !49, !noalias !52
  %105 = add i32 %104, %103
  store i32 %105, ptr addrspace(1) %18, align 4, !tbaa !47, !alias.scope !49, !noalias !52
  call void @air.atomic_store_explicit_texture_buffer_1d.u.v4i32(ptr addrspace(1) nocapture %5, <4 x i32> splat (i32 3), i32 %11, i32 0, i32 3) #9
  %106 = call <4 x i32> @air.atomic_exchange_explicit_texture_buffer_1d.u.v4i32(ptr addrspace(1) nocapture %5, i32 %11, <4 x i32> splat (i32 5), i32 0, i32 3) #9
  %107 = extractelement <4 x i32> %106, i64 0
  %108 = load i32, ptr addrspace(1) %23, align 4, !tbaa !47, !alias.scope !49, !noalias !52
  %109 = add i32 %108, %107
  store i32 %109, ptr addrspace(1) %23, align 4, !tbaa !47, !alias.scope !49, !noalias !52
  %110 = call i1 @air.atomic_compare_exchange_weak_explicit_texture_buffer_1d.u.v4i32(ptr addrspace(1) nocapture %5, i32 %11, ptr nonnull %9, <4 x i32> splat (i32 11), i32 0, i32 0, i32 3) #9
  %111 = zext i1 %110 to i32
  %112 = load i32, ptr addrspace(1) %28, align 4, !tbaa !47, !alias.scope !49, !noalias !52
  %113 = add i32 %112, %111
  store i32 %113, ptr addrspace(1) %28, align 4, !tbaa !47, !alias.scope !49, !noalias !52
  call void @llvm.lifetime.end.p0(i64 16, ptr nonnull %10) #8
  ret void
}

; Function Attrs: convergent mustprogress nofree nounwind willreturn memory(read)
declare <64 x float> @air.simdgroup_matrix_8x8_load.v64f32.p1f32(ptr addrspace(1) nocapture readonly, <2 x i64>, <2 x i64>, <2 x i64>) local_unnamed_addr #2

; Function Attrs: convergent mustprogress nounwind willreturn memory(write)
declare void @air.simdgroup_matrix_8x8_store.v64f32.p1f32(<64 x float>, ptr addrspace(1) nocapture writeonly, <2 x i64>, <2 x i64>, <2 x i64>) local_unnamed_addr #3

; Function Attrs: convergent mustprogress nounwind willreturn memory(write)
declare void @air.simdgroup_matrix_8x8_store.v64f32.p3f32(<64 x float>, ptr addrspace(3) nocapture writeonly, <2 x i64>, <2 x i64>, <2 x i64>) local_unnamed_addr #3

; Function Attrs: convergent mustprogress nofree nounwind willreturn memory(read)
declare <64 x float> @air.simdgroup_matrix_8x8_load.v64f32.p3f32(ptr addrspace(3) nocapture readonly, <2 x i64>, <2 x i64>, <2 x i64>) local_unnamed_addr #2

; Function Attrs: convergent mustprogress nofree nounwind willreturn memory(read)
declare <64 x half> @air.simdgroup_matrix_8x8_load.v64f16.p1f16(ptr addrspace(1) nocapture readonly, <2 x i64>, <2 x i64>, <2 x i64>) local_unnamed_addr #2

; Function Attrs: convergent mustprogress nounwind willreturn memory(write)
declare void @air.simdgroup_matrix_8x8_store.v64f16.p1f16(<64 x half>, ptr addrspace(1) nocapture writeonly, <2 x i64>, <2 x i64>, <2 x i64>) local_unnamed_addr #3

; Function Attrs: mustprogress nounwind willreturn
declare <4 x i32> @air.atomic_fetch_add_explicit_texture_1d.u.v4i32(ptr addrspace(1) nocapture, i32, <4 x i32>, i32, i32) local_unnamed_addr #4

; Function Attrs: mustprogress nounwind willreturn
declare <4 x i32> @air.atomic_load_explicit_texture_1d.u.v4i32(ptr addrspace(1) nocapture, i32, i32, i32) local_unnamed_addr #4

; Function Attrs: mustprogress nounwind willreturn
declare void @air.atomic_store_explicit_texture_1d.u.v4i32(ptr addrspace(1) nocapture, <4 x i32>, i32, i32, i32) local_unnamed_addr #4

; Function Attrs: mustprogress nounwind willreturn
declare <4 x i32> @air.atomic_exchange_explicit_texture_1d.u.v4i32(ptr addrspace(1) nocapture, i32, <4 x i32>, i32, i32) local_unnamed_addr #4

; Function Attrs: mustprogress nounwind willreturn
declare i1 @air.atomic_compare_exchange_weak_explicit_texture_1d.u.v4i32(ptr addrspace(1) nocapture, i32, ptr, <4 x i32>, i32, i32, i32) local_unnamed_addr #4

; Function Attrs: mustprogress nounwind willreturn
declare <4 x i32> @air.atomic_fetch_add_explicit_texture_1d_array.u.v4i32(ptr addrspace(1) nocapture, i32, i32, <4 x i32>, i32, i32) local_unnamed_addr #4

; Function Attrs: mustprogress nounwind willreturn
declare <4 x i32> @air.atomic_load_explicit_texture_1d_array.u.v4i32(ptr addrspace(1) nocapture, i32, i32, i32, i32) local_unnamed_addr #4

; Function Attrs: mustprogress nounwind willreturn
declare void @air.atomic_store_explicit_texture_1d_array.u.v4i32(ptr addrspace(1) nocapture, <4 x i32>, i32, i32, i32, i32) local_unnamed_addr #4

; Function Attrs: mustprogress nounwind willreturn
declare <4 x i32> @air.atomic_exchange_explicit_texture_1d_array.u.v4i32(ptr addrspace(1) nocapture, i32, i32, <4 x i32>, i32, i32) local_unnamed_addr #4

; Function Attrs: mustprogress nounwind willreturn
declare i1 @air.atomic_compare_exchange_weak_explicit_texture_1d_array.u.v4i32(ptr addrspace(1) nocapture, i32, i32, ptr, <4 x i32>, i32, i32, i32) local_unnamed_addr #4

; Function Attrs: mustprogress nounwind willreturn
declare <4 x i32> @air.atomic_fetch_add_explicit_texture_2d.u.v4i32(ptr addrspace(1) nocapture, <2 x i32>, <2 x i32>, <4 x i32>, i32, i32) local_unnamed_addr #4

; Function Attrs: mustprogress nounwind willreturn
declare <4 x i32> @air.atomic_load_explicit_texture_2d.u.v4i32(ptr addrspace(1) nocapture, <2 x i32>, <2 x i32>, i32, i32) local_unnamed_addr #4

; Function Attrs: mustprogress nounwind willreturn
declare void @air.atomic_store_explicit_texture_2d.u.v4i32(ptr addrspace(1) nocapture, <4 x i32>, <2 x i32>, <2 x i32>, i32, i32) local_unnamed_addr #4

; Function Attrs: mustprogress nounwind willreturn
declare <4 x i32> @air.atomic_exchange_explicit_texture_2d.u.v4i32(ptr addrspace(1) nocapture, <2 x i32>, <2 x i32>, <4 x i32>, i32, i32) local_unnamed_addr #4

; Function Attrs: mustprogress nounwind willreturn
declare i1 @air.atomic_compare_exchange_weak_explicit_texture_2d.u.v4i32(ptr addrspace(1) nocapture, <2 x i32>, <2 x i32>, ptr, <4 x i32>, i32, i32, i32) local_unnamed_addr #4

; Function Attrs: mustprogress nounwind willreturn
declare <4 x i32> @air.atomic_fetch_add_explicit_texture_2d_array.u.v4i32(ptr addrspace(1) nocapture, <2 x i32>, i32, <2 x i32>, <4 x i32>, i32, i32) local_unnamed_addr #4

; Function Attrs: mustprogress nounwind willreturn
declare <4 x i32> @air.atomic_load_explicit_texture_2d_array.u.v4i32(ptr addrspace(1) nocapture, <2 x i32>, i32, <2 x i32>, i32, i32) local_unnamed_addr #4

; Function Attrs: mustprogress nounwind willreturn
declare void @air.atomic_store_explicit_texture_2d_array.u.v4i32(ptr addrspace(1) nocapture, <4 x i32>, <2 x i32>, i32, <2 x i32>, i32, i32) local_unnamed_addr #4

; Function Attrs: mustprogress nounwind willreturn
declare <4 x i32> @air.atomic_exchange_explicit_texture_2d_array.u.v4i32(ptr addrspace(1) nocapture, <2 x i32>, i32, <2 x i32>, <4 x i32>, i32, i32) local_unnamed_addr #4

; Function Attrs: mustprogress nounwind willreturn
declare i1 @air.atomic_compare_exchange_weak_explicit_texture_2d_array.u.v4i32(ptr addrspace(1) nocapture, <2 x i32>, i32, <2 x i32>, ptr, <4 x i32>, i32, i32, i32) local_unnamed_addr #4

; Function Attrs: mustprogress nounwind willreturn
declare <4 x i32> @air.atomic_fetch_add_explicit_texture_3d.u.v4i32(ptr addrspace(1) nocapture, <3 x i32>, <3 x i32>, <4 x i32>, i32, i32) local_unnamed_addr #4

; Function Attrs: mustprogress nounwind willreturn
declare <4 x i32> @air.atomic_load_explicit_texture_3d.u.v4i32(ptr addrspace(1) nocapture, <3 x i32>, <3 x i32>, i32, i32) local_unnamed_addr #4

; Function Attrs: mustprogress nounwind willreturn
declare void @air.atomic_store_explicit_texture_3d.u.v4i32(ptr addrspace(1) nocapture, <4 x i32>, <3 x i32>, <3 x i32>, i32, i32) local_unnamed_addr #4

; Function Attrs: mustprogress nounwind willreturn
declare <4 x i32> @air.atomic_exchange_explicit_texture_3d.u.v4i32(ptr addrspace(1) nocapture, <3 x i32>, <3 x i32>, <4 x i32>, i32, i32) local_unnamed_addr #4

; Function Attrs: mustprogress nounwind willreturn
declare i1 @air.atomic_compare_exchange_weak_explicit_texture_3d.u.v4i32(ptr addrspace(1) nocapture, <3 x i32>, <3 x i32>, ptr, <4 x i32>, i32, i32, i32) local_unnamed_addr #4

; Function Attrs: mustprogress nounwind willreturn
declare <4 x i32> @air.atomic_fetch_add_explicit_texture_buffer_1d.u.v4i32(ptr addrspace(1) nocapture, i32, <4 x i32>, i32, i32) local_unnamed_addr #4

; Function Attrs: mustprogress nounwind willreturn
declare <4 x i32> @air.atomic_load_explicit_texture_buffer_1d.u.v4i32(ptr addrspace(1) nocapture, i32, i32, i32) local_unnamed_addr #4

; Function Attrs: mustprogress nounwind willreturn
declare void @air.atomic_store_explicit_texture_buffer_1d.u.v4i32(ptr addrspace(1) nocapture, <4 x i32>, i32, i32, i32) local_unnamed_addr #4

; Function Attrs: mustprogress nounwind willreturn
declare <4 x i32> @air.atomic_exchange_explicit_texture_buffer_1d.u.v4i32(ptr addrspace(1) nocapture, i32, <4 x i32>, i32, i32) local_unnamed_addr #4

; Function Attrs: mustprogress nounwind willreturn
declare i1 @air.atomic_compare_exchange_weak_explicit_texture_buffer_1d.u.v4i32(ptr addrspace(1) nocapture, i32, ptr, <4 x i32>, i32, i32, i32) local_unnamed_addr #4

; Function Attrs: nocallback nofree nosync nounwind willreturn memory(argmem: readwrite)
declare void @llvm.lifetime.start.p0(i64 immarg, ptr nocapture) #5

; Function Attrs: nocallback nofree nosync nounwind willreturn memory(argmem: readwrite)
declare void @llvm.lifetime.end.p0(i64 immarg, ptr nocapture) #5

attributes #0 = { convergent mustprogress nounwind willreturn "approx-func-fp-math"="true" "frame-pointer"="all" "min-legal-vector-width"="2048" "no-builtins" "no-infs-fp-math"="true" "no-nans-fp-math"="true" "no-signed-zeros-fp-math"="true" "no-trapping-math"="true" "stack-protector-buffer-size"="8" "unsafe-fp-math"="true" }
attributes #1 = { mustprogress nounwind willreturn "approx-func-fp-math"="true" "frame-pointer"="all" "min-legal-vector-width"="128" "no-builtins" "no-infs-fp-math"="true" "no-nans-fp-math"="true" "no-signed-zeros-fp-math"="true" "no-trapping-math"="true" "stack-protector-buffer-size"="8" "unsafe-fp-math"="true" }
attributes #2 = { convergent mustprogress nofree nounwind willreturn memory(read) }
attributes #3 = { convergent mustprogress nounwind willreturn memory(write) }
attributes #4 = { mustprogress nounwind willreturn }
attributes #5 = { nocallback nofree nosync nounwind willreturn memory(argmem: readwrite) }
attributes #6 = { convergent nounwind willreturn memory(read) }
attributes #7 = { convergent nounwind willreturn memory(write) }
attributes #8 = { nounwind }
attributes #9 = { nounwind willreturn }

!llvm.module.flags = !{!0, !1, !2, !3, !4, !5, !6, !7, !8}
!air.kernel = !{!9, !17}
!air.compile_options = !{!27, !28, !29}
!llvm.ident = !{!30}
!air.version = !{!31}
!air.language_version = !{!32}
!air.source_file_name = !{!33}

!0 = !{i32 2, !"SDK Version", [2 x i32] [i32 26, i32 2]}
!1 = !{i32 1, !"wchar_size", i32 4}
!2 = !{i32 7, !"frame-pointer", i32 2}
!3 = !{i32 7, !"air.max_device_buffers", i32 31}
!4 = !{i32 7, !"air.max_constant_buffers", i32 31}
!5 = !{i32 7, !"air.max_threadgroup_buffers", i32 31}
!6 = !{i32 7, !"air.max_textures", i32 128}
!7 = !{i32 7, !"air.max_read_write_textures", i32 8}
!8 = !{i32 7, !"air.max_samplers", i32 16}
!9 = !{ptr @p_simd, !10, !11}
!10 = !{}
!11 = !{!12, !13, !14, !15, !16}
!12 = !{i32 0, !"air.buffer", !"air.location_index", i32 0, i32 1, !"air.read", !"air.address_space", i32 1, !"air.arg_type_size", i32 4, !"air.arg_type_align_size", i32 4, !"air.arg_type_name", !"float", !"air.arg_name", !"A"}
!13 = !{i32 1, !"air.buffer", !"air.location_index", i32 1, i32 1, !"air.read_write", !"air.address_space", i32 1, !"air.arg_type_size", i32 4, !"air.arg_type_align_size", i32 4, !"air.arg_type_name", !"float", !"air.arg_name", !"C"}
!14 = !{i32 2, !"air.buffer", !"air.location_index", i32 2, i32 1, !"air.read", !"air.address_space", i32 2, !"air.arg_type_size", i32 8, !"air.arg_type_align_size", i32 8, !"air.arg_type_name", !"ulong", !"air.arg_name", !"k"}
!15 = !{i32 3, !"air.buffer", !"air.location_index", i32 3, i32 1, !"air.read", !"air.address_space", i32 1, !"air.arg_type_size", i32 2, !"air.arg_type_align_size", i32 2, !"air.arg_type_name", !"half", !"air.arg_name", !"Ah"}
!16 = !{i32 4, !"air.buffer", !"air.location_index", i32 4, i32 1, !"air.read_write", !"air.address_space", i32 1, !"air.arg_type_size", i32 2, !"air.arg_type_align_size", i32 2, !"air.arg_type_name", !"half", !"air.arg_name", !"Ch"}
!17 = !{ptr @p_tex, !10, !18}
!18 = !{!19, !20, !21, !22, !23, !24, !25, !26}
!19 = !{i32 0, !"air.texture", !"air.location_index", i32 0, i32 1, !"air.read_write", !"air.arg_type_name", !"texture1d<uint, read_write>", !"air.arg_name", !"a"}
!20 = !{i32 1, !"air.texture", !"air.location_index", i32 1, i32 1, !"air.read_write", !"air.arg_type_name", !"texture1d_array<uint, read_write>", !"air.arg_name", !"aa"}
!21 = !{i32 2, !"air.texture", !"air.location_index", i32 2, i32 1, !"air.read_write", !"air.arg_type_name", !"texture2d<uint, read_write>", !"air.arg_name", !"b"}
!22 = !{i32 3, !"air.texture", !"air.location_index", i32 3, i32 1, !"air.read_write", !"air.arg_type_name", !"texture2d_array<uint, read_write>", !"air.arg_name", !"ba"}
!23 = !{i32 4, !"air.texture", !"air.location_index", i32 4, i32 1, !"air.read_write", !"air.arg_type_name", !"texture3d<uint, read_write>", !"air.arg_name", !"c"}
!24 = !{i32 5, !"air.texture", !"air.location_index", i32 5, i32 1, !"air.read_write", !"air.arg_type_name", !"texture_buffer<uint, read_write>", !"air.arg_name", !"u"}
!25 = !{i32 6, !"air.buffer", !"air.location_index", i32 0, i32 1, !"air.read_write", !"air.address_space", i32 1, !"air.arg_type_size", i32 4, !"air.arg_type_align_size", i32 4, !"air.arg_type_name", !"uint", !"air.arg_name", !"o"}
!26 = !{i32 7, !"air.thread_position_in_grid", !"air.arg_type_name", !"uint3", !"air.arg_name", !"g"}
!27 = !{!"air.compile.denorms_disable"}
!28 = !{!"air.compile.fast_math_enable"}
!29 = !{!"air.compile.framebuffer_fetch_enable"}
!30 = !{!"Apple metal version 32023.864 (metalfe-32023.864)"}
!31 = !{i32 2, i32 8, i32 0}
!32 = !{!"Metal", i32 3, i32 1, i32 0}
!33 = !{!"probe.metal"}
!34 = !{!35, !35, i64 0}
!35 = !{!"long", !36, i64 0}
!36 = !{!"omnipotent char", !37, i64 0}
!37 = !{!"Simple C++ TBAA"}
!38 = !{!39}
!39 = distinct !{!39, !40, !"air-alias-scope-arg(2)"}
!40 = distinct !{!40, !"air-alias-scopes(p_simd)"}
!41 = !{!42, !43, !44, !45}
!42 = distinct !{!42, !40, !"air-alias-scope-arg(0)"}
!43 = distinct !{!43, !40, !"air-alias-scope-arg(1)"}
!44 = distinct !{!44, !40, !"air-alias-scope-arg(3)"}
!45 = distinct !{!45, !40, !"air-alias-scope-arg(4)"}
!46 = !{!36, !36, i64 0}
!47 = !{!48, !48, i64 0}
!48 = !{!"int", !36, i64 0}
!49 = !{!50}
!50 = distinct !{!50, !51, !"air-alias-scope-arg(6)"}
!51 = distinct !{!51, !"air-alias-scopes(p_tex)"}
!52 = !{!53}
!53 = distinct !{!53, !51, !"air-alias-scope-textures"}
