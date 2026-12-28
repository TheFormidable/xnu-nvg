; ModuleID = '/var/folders/ft/c0d6vz3j5r38j9ht3zzq7sjw0000gn/T/tmp.LMv1pxPlpI/au.air'
source_filename = "audit.metal"
target datalayout = "e-p:64:64:64-i1:8:8-i8:8:8-i16:16:16-i32:32:32-i64:64:64-f32:32:32-f64:64:64-v16:16:16-v24:32:32-v32:32:32-v48:64:64-v64:64:64-v96:128:128-v128:128:128-v192:256:256-v256:256:256-v512:512:512-v1024:1024:1024-n8:16:32"
target triple = "air64_v28-apple-macosx26.0.0"

%"struct.metal::_atomic.46" = type { i32 }
%"struct.metal::_atomic" = type { float }
%"struct.metal::_atomic.45" = type { i64 }
%"struct.metal::_imageblock_base" = type { ptr addrspace(4) }

@_ZZ9a_atomicsPU9MTLdeviceN5metal7_atomicIfvEEPU9MTLdeviceNS0_ImvEEPU9MTLdevicejjE2tu = internal addrspace(3) global %"struct.metal::_atomic.46" zeroinitializer, align 4

; Function Attrs: convergent mustprogress nofree nounwind willreturn memory(argmem: read)
define <4 x float> @a_lod(<4 x float> %0, <2 x float> %1, <4 x float> %2, ptr addrspace(1) nocapture readonly %3, ptr addrspace(2) nocapture readonly %4) local_unnamed_addr #0 {
  %6 = tail call fast float @air.calculate_clamped_lod_texture_2d(ptr addrspace(1) nocapture readonly %3, ptr addrspace(2) nocapture readonly %4, <2 x float> %1, i32 0) #19, !alias.scope !74
  %7 = tail call fast float @air.calculate_unclamped_lod_texture_2d(ptr addrspace(1) nocapture readonly %3, ptr addrspace(2) nocapture readonly %4, <2 x float> %1, i32 0) #19, !alias.scope !74
  %8 = insertelement <4 x float> <float poison, float poison, float 0.000000e+00, float 1.000000e+00>, float %6, i64 0
  %9 = insertelement <4 x float> %8, float %7, i64 1
  ret <4 x float> %9
}

; Function Attrs: mustprogress nofree nounwind willreturn memory(read)
define <4 x float> @a_interp(<4 x float> %0, ptr addrspace(1) %1, ptr addrspace(1) %2, i32 noundef %3) local_unnamed_addr #1 {
  %5 = tail call fast <4 x float> @air.interpolate_center_perspective.v4f32(ptr addrspace(1) nocapture readonly %1) #20, !alias.scope !78, !noalias !81
  %6 = tail call fast <4 x float> @air.interpolate_centroid_perspective.v4f32(ptr addrspace(1) nocapture readonly %1) #20, !alias.scope !78, !noalias !81
  %7 = fadd fast <4 x float> %6, %5
  %8 = tail call fast <4 x float> @air.interpolate_sample_perspective.v4f32(ptr addrspace(1) nocapture readonly %1, i32 %3) #20, !alias.scope !78, !noalias !81
  %9 = fadd fast <4 x float> %7, %8
  %10 = tail call fast <4 x float> @air.interpolate_offset_perspective.v4f32(ptr addrspace(1) nocapture readonly %1, <2 x float> <float 2.500000e-01, float 7.500000e-01>) #20, !alias.scope !78, !noalias !81
  %11 = fadd fast <4 x float> %9, %10
  %12 = tail call fast <2 x float> @air.interpolate_center_no_perspective.v2f32(ptr addrspace(1) nocapture readonly %2) #20, !alias.scope !81, !noalias !78
  %13 = shufflevector <2 x float> %12, <2 x float> poison, <4 x i32> <i32 0, i32 1, i32 poison, i32 poison>
  %14 = shufflevector <4 x float> %13, <4 x float> <float poison, float poison, float 0.000000e+00, float 0.000000e+00>, <4 x i32> <i32 0, i32 1, i32 6, i32 7>
  %15 = fadd fast <4 x float> %11, %14
  ret <4 x float> %15
}

; Function Attrs: mustprogress nofree nosync nounwind willreturn memory(none)
define <{ <4 x float>, i32 }> @a_stencil(<4 x float> %0, <2 x float> %1, <4 x float> %2) local_unnamed_addr #2 {
  %4 = extractelement <2 x float> %1, i64 0
  %5 = fmul fast float %4, 2.550000e+02
  %6 = tail call i32 @air.convert.u.i32.f.f32(float %5) #21
  %7 = insertvalue <{ <4 x float>, i32 }> undef, <4 x float> %2, 0
  %8 = insertvalue <{ <4 x float>, i32 }> %7, i32 %6, 1
  ret <{ <4 x float>, i32 }> %8
}

; Function Attrs: mustprogress nofree nosync nounwind willreturn memory(none)
declare i32 @air.convert.u.i32.f.f32(float) local_unnamed_addr #3

; Function Attrs: convergent mustprogress nounwind willreturn
define void @a_simdmat(ptr addrspace(1) nocapture noundef readonly "air-buffer-no-alias" %0, ptr addrspace(1) nocapture noundef readonly "air-buffer-no-alias" %1, ptr addrspace(1) nocapture noundef writeonly "air-buffer-no-alias" %2, ptr addrspace(1) nocapture noundef readonly "air-buffer-no-alias" %3, ptr addrspace(1) nocapture noundef writeonly "air-buffer-no-alias" %4) local_unnamed_addr #4 {
  %6 = tail call fast <64 x float> @air.simdgroup_matrix_8x8_init_filled.v64f32.f32(float 0.000000e+00) #22
  %7 = tail call fast <64 x float> @air.simdgroup_matrix_8x8_load.v64f32.p1f32(ptr addrspace(1) nocapture readonly %0, <2 x i64> splat (i64 8), <2 x i64> <i64 1, i64 8>, <2 x i64> zeroinitializer) #23
  %8 = tail call fast <64 x float> @air.simdgroup_matrix_8x8_load.v64f32.p1f32(ptr addrspace(1) nocapture readonly %1, <2 x i64> splat (i64 8), <2 x i64> <i64 1, i64 8>, <2 x i64> zeroinitializer) #23
  %9 = tail call fast <64 x float> @air.simdgroup_matrix_8x8_multiply_accumulate.v64f32.v64f32.v64f32.v64f32(<64 x float> %7, <64 x float> %8, <64 x float> %6) #22
  tail call void @air.simdgroup_matrix_8x8_store.v64f32.p1f32(<64 x float> %9, ptr addrspace(1) nocapture writeonly %2, <2 x i64> splat (i64 8), <2 x i64> <i64 1, i64 8>, <2 x i64> zeroinitializer) #24
  %10 = tail call fast <64 x half> @air.simdgroup_matrix_8x8_load.v64f16.p1f16(ptr addrspace(1) nocapture readonly %3, <2 x i64> splat (i64 8), <2 x i64> <i64 1, i64 8>, <2 x i64> zeroinitializer) #23
  %11 = tail call fast <64 x half> @air.simdgroup_matrix_8x8_multiply_accumulate.v64f16.v64f16.v64f16.v64f16(<64 x half> %10, <64 x half> %10, <64 x half> zeroinitializer) #22
  tail call void @air.simdgroup_matrix_8x8_store.v64f16.p1f16(<64 x half> %11, ptr addrspace(1) nocapture writeonly %4, <2 x i64> splat (i64 8), <2 x i64> <i64 1, i64 8>, <2 x i64> zeroinitializer) #24
  ret void
}

; Function Attrs: mustprogress nounwind willreturn
define void @a_texatomic(ptr addrspace(1) %0, ptr addrspace(1) %1, ptr addrspace(1) %2, ptr addrspace(1) nocapture noundef writeonly "air-buffer-no-alias" %3, <2 x i32> noundef %4) local_unnamed_addr #5 {
  %6 = alloca <4 x i32>, align 16
  %7 = tail call <4 x i32> @air.atomic_fetch_add_explicit_texture_2d.u.v4i32(ptr addrspace(1) nocapture %0, <2 x i32> %4, <2 x i32> zeroinitializer, <4 x i32> splat (i32 1), i32 0, i32 3) #25
  %8 = tail call <4 x i32> @air.atomic_fetch_max_explicit_texture_2d.u.v4i32(ptr addrspace(1) nocapture %0, <2 x i32> %4, <2 x i32> zeroinitializer, <4 x i32> splat (i32 7), i32 0, i32 3) #25
  %9 = tail call <4 x i32> @air.atomic_fetch_min_explicit_texture_2d.s.v4i32(ptr addrspace(1) nocapture %1, <2 x i32> %4, <2 x i32> zeroinitializer, <4 x i32> splat (i32 -3), i32 0, i32 3) #25
  %10 = tail call <4 x i32> @air.atomic_exchange_explicit_texture_2d.u.v4i32(ptr addrspace(1) nocapture %0, <2 x i32> %4, <2 x i32> zeroinitializer, <4 x i32> splat (i32 5), i32 0, i32 3) #25
  %11 = bitcast ptr %6 to ptr
  call void @llvm.lifetime.start.p0(i64 16, ptr nonnull %11) #26
  store <4 x i32> splat (i32 9), ptr %6, align 16, !tbaa !83
  %12 = call i1 @air.atomic_compare_exchange_weak_explicit_texture_2d.u.v4i32(ptr addrspace(1) nocapture %0, <2 x i32> %4, <2 x i32> zeroinitializer, ptr nonnull %6, <4 x i32> splat (i32 11), i32 0, i32 0, i32 3) #25
  call void @air.atomic_store_explicit_texture_2d.u.v4i32(ptr addrspace(1) nocapture %0, <4 x i32> splat (i32 3), <2 x i32> %4, <2 x i32> zeroinitializer, i32 0, i32 3) #25
  %13 = call <4 x i32> @air.atomic_load_explicit_texture_2d.u.v4i32(ptr addrspace(1) nocapture %0, <2 x i32> %4, <2 x i32> zeroinitializer, i32 0, i32 3) #25
  call void @air.write_texture_2d.v4f32(ptr addrspace(1) nocapture %2, <2 x i32> %4, <4 x float> splat (float 1.000000e+00), i32 0, i32 3) #27, !alias.scope !86, !noalias !89
  call void @air.fence_texture_2d(ptr addrspace(1) nocapture %2) #25
  %14 = call ptr addrspace(2) @air.get_read_sampler() #28
  %15 = call { <4 x float>, i8 } @air.read_texture_2d.v4f32(ptr addrspace(1) nocapture readonly %2, ptr addrspace(2) %14, <2 x i32> %4, <2 x i32> zeroinitializer, i32 0, i32 3) #20
  %16 = extractvalue { <4 x float>, i8 } %15, 0
  %17 = extractelement <4 x i32> %7, i64 0
  %18 = extractelement <4 x i32> %8, i64 0
  %19 = add i32 %18, %17
  %20 = extractelement <4 x i32> %9, i64 0
  %21 = add i32 %19, %20
  %22 = extractelement <4 x i32> %10, i64 0
  %23 = add i32 %21, %22
  %24 = zext i1 %12 to i32
  %25 = add i32 %23, %24
  %26 = extractelement <4 x i32> %13, i64 0
  %27 = add i32 %25, %26
  %28 = extractelement <4 x float> %16, i64 0
  %29 = call i32 @air.convert.u.i32.f.f32(float %28) #21
  %30 = add i32 %27, %29
  %31 = extractelement <2 x i32> %4, i64 0
  %32 = zext i32 %31 to i64
  %33 = getelementptr inbounds i32, ptr addrspace(1) %3, i64 %32
  store i32 %30, ptr addrspace(1) %33, align 4, !tbaa !91, !alias.scope !89, !noalias !86
  call void @llvm.lifetime.end.p0(i64 16, ptr nonnull %11) #26
  ret void
}

; Function Attrs: mustprogress nounwind willreturn
define void @a_rog(<4 x float> %0, <2 x float> %1, <4 x float> %2, ptr addrspace(1) %3) local_unnamed_addr #5 {
  %5 = shufflevector <4 x float> %0, <4 x float> poison, <2 x i32> <i32 0, i32 1>
  %6 = tail call <2 x i32> @air.convert.u.v2i32.f.v2f32(<2 x float> %5) #21
  %7 = tail call ptr addrspace(2) @air.get_read_sampler() #28
  %8 = tail call { <4 x float>, i8 } @air.read_texture_2d.v4f32(ptr addrspace(1) nocapture readonly %3, ptr addrspace(2) %7, <2 x i32> %6, <2 x i32> zeroinitializer, i32 0, i32 3) #20
  %9 = extractvalue { <4 x float>, i8 } %8, 0
  %10 = fadd fast <4 x float> %9, %2
  tail call void @air.write_texture_2d.v4f32(ptr addrspace(1) nocapture %3, <2 x i32> %6, <4 x float> %10, i32 0, i32 3) #27, !alias.scope !93
  ret void
}

; Function Attrs: mustprogress nofree nosync nounwind willreturn memory(none)
declare <2 x i32> @air.convert.u.v2i32.f.v2f32(<2 x float>) local_unnamed_addr #3

; Function Attrs: mustprogress nofree norecurse nosync nounwind willreturn memory(none)
define <4 x float> @a_bary(<4 x float> %0, <2 x float> %1, <4 x float> %2, <3 x float> noundef %3) local_unnamed_addr #6 {
  %5 = shufflevector <3 x float> %3, <3 x float> poison, <4 x i32> <i32 0, i32 1, i32 2, i32 poison>
  %6 = insertelement <4 x float> %5, float 1.000000e+00, i64 3
  ret <4 x float> %6
}

; Function Attrs: mustprogress nofree nosync nounwind willreturn memory(none)
define <4 x float> @a_samplepos(<4 x float> %0, <2 x float> %1, <4 x float> %2, i32 noundef %3) local_unnamed_addr #2 {
  %5 = tail call fast <2 x float> @air.get_sample_position.v2f32(i32 %3, i32 0) #21
  %6 = shufflevector <2 x float> %5, <2 x float> poison, <4 x i32> <i32 0, i32 1, i32 poison, i32 poison>
  %7 = shufflevector <4 x float> %6, <4 x float> <float poison, float poison, float 0.000000e+00, float 1.000000e+00>, <4 x i32> <i32 0, i32 1, i32 6, i32 7>
  ret <4 x float> %7
}

; Function Attrs: convergent mustprogress nounwind willreturn
define void @a_atomics(ptr addrspace(1) nocapture noundef "air-buffer-no-alias" %0, ptr addrspace(1) nocapture noundef "air-buffer-no-alias" %1, ptr addrspace(1) nocapture noundef writeonly "air-buffer-no-alias" %2, i32 noundef %3) local_unnamed_addr #7 {
  %5 = icmp eq i32 %3, 0
  br i1 %5, label %6, label %7

6:                                                ; preds = %4
  tail call void @air.atomic.local.store.i32(ptr addrspace(3) nocapture @_ZZ9a_atomicsPU9MTLdeviceN5metal7_atomicIfvEEPU9MTLdeviceNS0_ImvEEPU9MTLdevicejjE2tu, i32 0, i32 0, i32 1, i1 true) #25
  br label %7

7:                                                ; preds = %6, %4
  tail call void @air.wg.barrier(i32 2, i32 1) #22
  %8 = tail call i32 @air.atomic.local.add.u.i32(ptr addrspace(3) nocapture @_ZZ9a_atomicsPU9MTLdeviceN5metal7_atomicIfvEEPU9MTLdeviceNS0_ImvEEPU9MTLdevicejjE2tu, i32 1, i32 0, i32 1, i1 true) #25
  %9 = getelementptr inbounds %"struct.metal::_atomic", ptr addrspace(1) %0, i64 0, i32 0
  %10 = tail call fast float @air.atomic.global.add.f32(ptr addrspace(1) nocapture %9, float 5.000000e-01, i32 0, i32 2, i1 true) #25
  %11 = zext i32 %3 to i64
  %12 = shl i64 %11, 33
  %13 = getelementptr inbounds %"struct.metal::_atomic.45", ptr addrspace(1) %1, i64 0, i32 0
  tail call void @air.atomic.global.max.u.i64(ptr addrspace(1) nocapture %13, i64 %12, i32 0, i32 2, i1 true) #25
  tail call void @air.wg.barrier(i32 2, i32 1) #22
  br i1 %5, label %14, label %16

14:                                               ; preds = %7
  %15 = tail call i32 @air.atomic.local.load.i32(ptr addrspace(3) nocapture @_ZZ9a_atomicsPU9MTLdeviceN5metal7_atomicIfvEEPU9MTLdeviceNS0_ImvEEPU9MTLdevicejjE2tu, i32 0, i32 1, i1 true) #25
  store i32 %15, ptr addrspace(1) %2, align 4, !tbaa !91, !alias.scope !96, !noalias !99
  br label %16

16:                                               ; preds = %14, %7
  ret void
}

; Function Attrs: mustprogress nounwind willreturn
define void @a_tile(%"struct.metal::_imageblock_base" %0, <2 x i16> noundef %1) local_unnamed_addr #5 {
  %3 = tail call fast <4 x float> @air.load.implicit_imageblock.v4f32(i32 0, <2 x i16> %1, i32 0, i16 0) #29
  %4 = fmul fast <4 x float> %3, splat (float 5.000000e-01)
  tail call void @air.store.implicit_imageblock.v4f32(<4 x float> %4, i32 0, <2 x i16> %1, i32 0, i16 0) #30
  ret void
}

; Function Attrs: mustprogress nofree nosync nounwind willreturn memory(none)
declare <2 x float> @air.get_sample_position.v2f32(i32, i32) local_unnamed_addr #3

; Function Attrs: convergent mustprogress nounwind willreturn
declare void @air.wg.barrier(i32, i32) local_unnamed_addr #8

; Function Attrs: convergent mustprogress nofree nounwind willreturn memory(argmem: read)
declare float @air.calculate_clamped_lod_texture_2d(ptr addrspace(1) nocapture readonly, ptr addrspace(2) nocapture readonly, <2 x float>, i32) local_unnamed_addr #9

; Function Attrs: convergent mustprogress nofree nounwind willreturn memory(argmem: read)
declare float @air.calculate_unclamped_lod_texture_2d(ptr addrspace(1) nocapture readonly, ptr addrspace(2) nocapture readonly, <2 x float>, i32) local_unnamed_addr #9

; Function Attrs: mustprogress nofree nounwind willreturn memory(argmem: read)
declare <4 x float> @air.interpolate_center_perspective.v4f32(ptr addrspace(1) nocapture readonly) local_unnamed_addr #10

; Function Attrs: mustprogress nofree nounwind willreturn memory(argmem: read)
declare <4 x float> @air.interpolate_centroid_perspective.v4f32(ptr addrspace(1) nocapture readonly) local_unnamed_addr #10

; Function Attrs: mustprogress nofree nounwind willreturn memory(argmem: read)
declare <4 x float> @air.interpolate_sample_perspective.v4f32(ptr addrspace(1) nocapture readonly, i32) local_unnamed_addr #10

; Function Attrs: mustprogress nofree nounwind willreturn memory(argmem: read)
declare <4 x float> @air.interpolate_offset_perspective.v4f32(ptr addrspace(1) nocapture readonly, <2 x float>) local_unnamed_addr #10

; Function Attrs: mustprogress nofree nounwind willreturn memory(argmem: read)
declare <2 x float> @air.interpolate_center_no_perspective.v2f32(ptr addrspace(1) nocapture readonly) local_unnamed_addr #10

; Function Attrs: convergent mustprogress nounwind willreturn
declare <64 x float> @air.simdgroup_matrix_8x8_init_filled.v64f32.f32(float) local_unnamed_addr #8

; Function Attrs: convergent mustprogress nofree nounwind willreturn memory(read)
declare <64 x float> @air.simdgroup_matrix_8x8_load.v64f32.p1f32(ptr addrspace(1) nocapture readonly, <2 x i64>, <2 x i64>, <2 x i64>) local_unnamed_addr #11

; Function Attrs: convergent mustprogress nounwind willreturn
declare <64 x float> @air.simdgroup_matrix_8x8_multiply_accumulate.v64f32.v64f32.v64f32.v64f32(<64 x float>, <64 x float>, <64 x float>) local_unnamed_addr #8

; Function Attrs: convergent mustprogress nounwind willreturn memory(write)
declare void @air.simdgroup_matrix_8x8_store.v64f32.p1f32(<64 x float>, ptr addrspace(1) nocapture writeonly, <2 x i64>, <2 x i64>, <2 x i64>) local_unnamed_addr #12

; Function Attrs: convergent mustprogress nofree nounwind willreturn memory(read)
declare <64 x half> @air.simdgroup_matrix_8x8_load.v64f16.p1f16(ptr addrspace(1) nocapture readonly, <2 x i64>, <2 x i64>, <2 x i64>) local_unnamed_addr #11

; Function Attrs: convergent mustprogress nounwind willreturn
declare <64 x half> @air.simdgroup_matrix_8x8_multiply_accumulate.v64f16.v64f16.v64f16.v64f16(<64 x half>, <64 x half>, <64 x half>) local_unnamed_addr #8

; Function Attrs: convergent mustprogress nounwind willreturn memory(write)
declare void @air.simdgroup_matrix_8x8_store.v64f16.p1f16(<64 x half>, ptr addrspace(1) nocapture writeonly, <2 x i64>, <2 x i64>, <2 x i64>) local_unnamed_addr #12

; Function Attrs: mustprogress nounwind willreturn
declare <4 x i32> @air.atomic_fetch_add_explicit_texture_2d.u.v4i32(ptr addrspace(1) nocapture, <2 x i32>, <2 x i32>, <4 x i32>, i32, i32) local_unnamed_addr #13

; Function Attrs: mustprogress nounwind willreturn
declare <4 x i32> @air.atomic_fetch_max_explicit_texture_2d.u.v4i32(ptr addrspace(1) nocapture, <2 x i32>, <2 x i32>, <4 x i32>, i32, i32) local_unnamed_addr #13

; Function Attrs: mustprogress nounwind willreturn
declare <4 x i32> @air.atomic_fetch_min_explicit_texture_2d.s.v4i32(ptr addrspace(1) nocapture, <2 x i32>, <2 x i32>, <4 x i32>, i32, i32) local_unnamed_addr #13

; Function Attrs: mustprogress nounwind willreturn
declare <4 x i32> @air.atomic_exchange_explicit_texture_2d.u.v4i32(ptr addrspace(1) nocapture, <2 x i32>, <2 x i32>, <4 x i32>, i32, i32) local_unnamed_addr #13

; Function Attrs: mustprogress nounwind willreturn
declare i1 @air.atomic_compare_exchange_weak_explicit_texture_2d.u.v4i32(ptr addrspace(1) nocapture, <2 x i32>, <2 x i32>, ptr, <4 x i32>, i32, i32, i32) local_unnamed_addr #13

; Function Attrs: mustprogress nounwind willreturn
declare void @air.atomic_store_explicit_texture_2d.u.v4i32(ptr addrspace(1) nocapture, <4 x i32>, <2 x i32>, <2 x i32>, i32, i32) local_unnamed_addr #13

; Function Attrs: mustprogress nounwind willreturn
declare <4 x i32> @air.atomic_load_explicit_texture_2d.u.v4i32(ptr addrspace(1) nocapture, <2 x i32>, <2 x i32>, i32, i32) local_unnamed_addr #13

; Function Attrs: mustprogress nounwind willreturn memory(argmem: readwrite)
declare void @air.write_texture_2d.v4f32(ptr addrspace(1) nocapture, <2 x i32>, <4 x float>, i32, i32) local_unnamed_addr #14

; Function Attrs: mustprogress nounwind willreturn
declare void @air.fence_texture_2d(ptr addrspace(1) nocapture) local_unnamed_addr #13

; Function Attrs: mustprogress nofree nounwind willreturn memory(inaccessiblemem: read)
declare ptr addrspace(2) @air.get_read_sampler() local_unnamed_addr #15

; Function Attrs: mustprogress nofree nounwind willreturn memory(argmem: read)
declare { <4 x float>, i8 } @air.read_texture_2d.v4f32(ptr addrspace(1) nocapture readonly, ptr addrspace(2), <2 x i32>, <2 x i32>, i32, i32) local_unnamed_addr #10

; Function Attrs: mustprogress nounwind willreturn
declare void @air.atomic.local.store.i32(ptr addrspace(3) nocapture, i32, i32, i32, i1) local_unnamed_addr #13

; Function Attrs: mustprogress nounwind willreturn
declare i32 @air.atomic.local.add.u.i32(ptr addrspace(3) nocapture, i32, i32, i32, i1) local_unnamed_addr #13

; Function Attrs: mustprogress nounwind willreturn
declare float @air.atomic.global.add.f32(ptr addrspace(1) nocapture, float, i32, i32, i1) local_unnamed_addr #13

; Function Attrs: mustprogress nounwind willreturn
declare void @air.atomic.global.max.u.i64(ptr addrspace(1) nocapture, i64, i32, i32, i1) local_unnamed_addr #13

; Function Attrs: mustprogress nounwind willreturn
declare i32 @air.atomic.local.load.i32(ptr addrspace(3) nocapture, i32, i32, i1) local_unnamed_addr #13

; Function Attrs: mustprogress nofree nounwind willreturn memory(read)
declare <4 x float> @air.load.implicit_imageblock.v4f32(i32, <2 x i16>, i32, i16) local_unnamed_addr #16

; Function Attrs: mustprogress nounwind willreturn memory(write)
declare void @air.store.implicit_imageblock.v4f32(<4 x float>, i32, <2 x i16>, i32, i16) local_unnamed_addr #17

; Function Attrs: nocallback nofree nosync nounwind willreturn memory(argmem: readwrite)
declare void @llvm.lifetime.start.p0(i64 immarg, ptr nocapture) #18

; Function Attrs: nocallback nofree nosync nounwind willreturn memory(argmem: readwrite)
declare void @llvm.lifetime.end.p0(i64 immarg, ptr nocapture) #18

attributes #0 = { convergent mustprogress nofree nounwind willreturn memory(argmem: read) "approx-func-fp-math"="true" "frame-pointer"="all" "min-legal-vector-width"="128" "no-builtins" "no-infs-fp-math"="true" "no-nans-fp-math"="true" "no-signed-zeros-fp-math"="true" "no-trapping-math"="true" "stack-protector-buffer-size"="8" "unsafe-fp-math"="true" }
attributes #1 = { mustprogress nofree nounwind willreturn memory(read) "approx-func-fp-math"="true" "frame-pointer"="all" "min-legal-vector-width"="128" "no-builtins" "no-infs-fp-math"="true" "no-nans-fp-math"="true" "no-signed-zeros-fp-math"="true" "no-trapping-math"="true" "stack-protector-buffer-size"="8" "unsafe-fp-math"="true" }
attributes #2 = { mustprogress nofree nosync nounwind willreturn memory(none) "approx-func-fp-math"="true" "frame-pointer"="all" "min-legal-vector-width"="128" "no-builtins" "no-infs-fp-math"="true" "no-nans-fp-math"="true" "no-signed-zeros-fp-math"="true" "no-trapping-math"="true" "stack-protector-buffer-size"="8" "unsafe-fp-math"="true" }
attributes #3 = { mustprogress nofree nosync nounwind willreturn memory(none) }
attributes #4 = { convergent mustprogress nounwind willreturn "approx-func-fp-math"="true" "frame-pointer"="all" "min-legal-vector-width"="2048" "no-builtins" "no-infs-fp-math"="true" "no-nans-fp-math"="true" "no-signed-zeros-fp-math"="true" "no-trapping-math"="true" "stack-protector-buffer-size"="8" "unsafe-fp-math"="true" }
attributes #5 = { mustprogress nounwind willreturn "approx-func-fp-math"="true" "frame-pointer"="all" "min-legal-vector-width"="128" "no-builtins" "no-infs-fp-math"="true" "no-nans-fp-math"="true" "no-signed-zeros-fp-math"="true" "no-trapping-math"="true" "stack-protector-buffer-size"="8" "unsafe-fp-math"="true" }
attributes #6 = { mustprogress nofree norecurse nosync nounwind willreturn memory(none) "approx-func-fp-math"="true" "frame-pointer"="all" "min-legal-vector-width"="128" "no-builtins" "no-infs-fp-math"="true" "no-nans-fp-math"="true" "no-signed-zeros-fp-math"="true" "no-trapping-math"="true" "stack-protector-buffer-size"="8" "unsafe-fp-math"="true" }
attributes #7 = { convergent mustprogress nounwind willreturn "approx-func-fp-math"="true" "frame-pointer"="all" "min-legal-vector-width"="0" "no-builtins" "no-infs-fp-math"="true" "no-nans-fp-math"="true" "no-signed-zeros-fp-math"="true" "no-trapping-math"="true" "stack-protector-buffer-size"="8" "unsafe-fp-math"="true" }
attributes #8 = { convergent mustprogress nounwind willreturn }
attributes #9 = { convergent mustprogress nofree nounwind willreturn memory(argmem: read) }
attributes #10 = { mustprogress nofree nounwind willreturn memory(argmem: read) }
attributes #11 = { convergent mustprogress nofree nounwind willreturn memory(read) }
attributes #12 = { convergent mustprogress nounwind willreturn memory(write) }
attributes #13 = { mustprogress nounwind willreturn }
attributes #14 = { mustprogress nounwind willreturn memory(argmem: readwrite) }
attributes #15 = { mustprogress nofree nounwind willreturn memory(inaccessiblemem: read) }
attributes #16 = { mustprogress nofree nounwind willreturn memory(read) }
attributes #17 = { mustprogress nounwind willreturn memory(write) }
attributes #18 = { nocallback nofree nosync nounwind willreturn memory(argmem: readwrite) }
attributes #19 = { convergent nounwind willreturn memory(argmem: read) }
attributes #20 = { nounwind willreturn memory(argmem: read) }
attributes #21 = { nounwind willreturn memory(none) }
attributes #22 = { convergent nounwind willreturn }
attributes #23 = { convergent nounwind willreturn memory(read) }
attributes #24 = { convergent nounwind willreturn memory(write) }
attributes #25 = { nounwind willreturn }
attributes #26 = { nounwind }
attributes #27 = { nounwind willreturn memory(argmem: readwrite) }
attributes #28 = { nounwind willreturn memory(inaccessiblemem: read) }
attributes #29 = { nounwind willreturn memory(read) }
attributes #30 = { nounwind willreturn memory(write) }

!llvm.module.flags = !{!0, !1, !2, !3, !4, !5, !6, !7, !8}
!air.fragment = !{!9, !18, !23, !29, !35, !38}
!air.kernel = !{!40, !47, !54, !62}
!air.compile_options = !{!67, !68, !69}
!llvm.ident = !{!70}
!air.version = !{!71}
!air.language_version = !{!72}
!air.source_file_name = !{!73}

!0 = !{i32 2, !"SDK Version", [2 x i32] [i32 26, i32 2]}
!1 = !{i32 1, !"wchar_size", i32 4}
!2 = !{i32 7, !"frame-pointer", i32 2}
!3 = !{i32 7, !"air.max_device_buffers", i32 31}
!4 = !{i32 7, !"air.max_constant_buffers", i32 31}
!5 = !{i32 7, !"air.max_threadgroup_buffers", i32 31}
!6 = !{i32 7, !"air.max_textures", i32 128}
!7 = !{i32 7, !"air.max_read_write_textures", i32 8}
!8 = !{i32 7, !"air.max_samplers", i32 16}
!9 = !{ptr @a_lod, !10, !12}
!10 = !{!11}
!11 = !{!"air.render_target", i32 0, i32 0, !"air.arg_type_name", !"float4"}
!12 = !{!13, !14, !15, !16, !17}
!13 = !{i32 0, !"air.position", !"air.center", !"air.no_perspective", !"air.arg_type_name", !"float4", !"air.arg_name", !"p", !"air.arg_unused"}
!14 = !{i32 1, !"air.fragment_input", !"generated(2uvDv2_f)", !"air.center", !"air.perspective", !"air.arg_type_name", !"float2", !"air.arg_name", !"uv"}
!15 = !{i32 2, !"air.fragment_input", !"generated(1cDv4_f)", !"air.center", !"air.perspective", !"air.arg_type_name", !"float4", !"air.arg_name", !"c", !"air.arg_unused"}
!16 = !{i32 3, !"air.texture", !"air.location_index", i32 0, i32 1, !"air.sample", !"air.arg_type_name", !"texture2d<float, sample>", !"air.arg_name", !"t"}
!17 = !{i32 4, !"air.sampler", !"air.location_index", i32 0, i32 1, !"air.arg_type_name", !"sampler", !"air.arg_name", !"s"}
!18 = !{ptr @a_interp, !10, !19}
!19 = !{!13, !20, !21, !22}
!20 = !{i32 1, !"air.fragment_input", !"generated(1cDv4_f)", !"air.interpolation_function", !"air.perspective", !"air.arg_type_name", !"float4", !"air.arg_name", !"c"}
!21 = !{i32 2, !"air.fragment_input", !"generated(2uvDv2_f)", !"air.interpolation_function", !"air.no_perspective", !"air.arg_type_name", !"float2", !"air.arg_name", !"uv"}
!22 = !{i32 3, !"air.sample_id", !"air.arg_type_name", !"uint", !"air.arg_name", !"sid"}
!23 = !{ptr @a_stencil, !24, !27}
!24 = !{!25, !26}
!25 = !{!"air.render_target", i32 0, i32 0, !"air.arg_type_name", !"float4", !"air.arg_name", !"c"}
!26 = !{!"air.stencil", !"air.arg_type_name", !"uint", !"air.arg_name", !"s"}
!27 = !{!13, !14, !28}
!28 = !{i32 2, !"air.fragment_input", !"generated(1cDv4_f)", !"air.center", !"air.perspective", !"air.arg_type_name", !"float4", !"air.arg_name", !"c"}
!29 = !{ptr @a_rog, !30, !31}
!30 = !{}
!31 = !{!32, !33, !28, !34}
!32 = !{i32 0, !"air.position", !"air.center", !"air.no_perspective", !"air.arg_type_name", !"float4", !"air.arg_name", !"p"}
!33 = !{i32 1, !"air.fragment_input", !"generated(2uvDv2_f)", !"air.center", !"air.perspective", !"air.arg_type_name", !"float2", !"air.arg_name", !"uv", !"air.arg_unused"}
!34 = !{i32 3, !"air.texture", !"air.location_index", i32 0, i32 1, !"air.read_write", !"air.raster_order_group", i32 0, !"air.arg_type_name", !"texture2d<float, read_write>", !"air.arg_name", !"t"}
!35 = !{ptr @a_bary, !10, !36}
!36 = !{!13, !33, !15, !37}
!37 = !{i32 3, !"air.barycentric_coord", !"air.center", !"air.perspective", !"air.arg_type_name", !"float3", !"air.arg_name", !"b"}
!38 = !{ptr @a_samplepos, !10, !39}
!39 = !{!13, !33, !15, !22}
!40 = !{ptr @a_simdmat, !30, !41}
!41 = !{!42, !43, !44, !45, !46}
!42 = !{i32 0, !"air.buffer", !"air.location_index", i32 0, i32 1, !"air.read", !"air.address_space", i32 1, !"air.arg_type_size", i32 4, !"air.arg_type_align_size", i32 4, !"air.arg_type_name", !"float", !"air.arg_name", !"A"}
!43 = !{i32 1, !"air.buffer", !"air.location_index", i32 1, i32 1, !"air.read", !"air.address_space", i32 1, !"air.arg_type_size", i32 4, !"air.arg_type_align_size", i32 4, !"air.arg_type_name", !"float", !"air.arg_name", !"B"}
!44 = !{i32 2, !"air.buffer", !"air.location_index", i32 2, i32 1, !"air.read_write", !"air.address_space", i32 1, !"air.arg_type_size", i32 4, !"air.arg_type_align_size", i32 4, !"air.arg_type_name", !"float", !"air.arg_name", !"C"}
!45 = !{i32 3, !"air.buffer", !"air.location_index", i32 3, i32 1, !"air.read", !"air.address_space", i32 1, !"air.arg_type_size", i32 2, !"air.arg_type_align_size", i32 2, !"air.arg_type_name", !"half", !"air.arg_name", !"Ah"}
!46 = !{i32 4, !"air.buffer", !"air.location_index", i32 4, i32 1, !"air.read_write", !"air.address_space", i32 1, !"air.arg_type_size", i32 2, !"air.arg_type_align_size", i32 2, !"air.arg_type_name", !"half", !"air.arg_name", !"Ch"}
!47 = !{ptr @a_texatomic, !30, !48}
!48 = !{!49, !50, !51, !52, !53}
!49 = !{i32 0, !"air.texture", !"air.location_index", i32 0, i32 1, !"air.read_write", !"air.arg_type_name", !"texture2d<uint, read_write>", !"air.arg_name", !"t"}
!50 = !{i32 1, !"air.texture", !"air.location_index", i32 1, i32 1, !"air.read_write", !"air.arg_type_name", !"texture2d<int, read_write>", !"air.arg_name", !"ti"}
!51 = !{i32 2, !"air.texture", !"air.location_index", i32 2, i32 1, !"air.read_write", !"air.arg_type_name", !"texture2d<float, read_write>", !"air.arg_name", !"tf"}
!52 = !{i32 3, !"air.buffer", !"air.location_index", i32 0, i32 1, !"air.read_write", !"air.address_space", i32 1, !"air.arg_type_size", i32 4, !"air.arg_type_align_size", i32 4, !"air.arg_type_name", !"uint", !"air.arg_name", !"o"}
!53 = !{i32 4, !"air.thread_position_in_grid", !"air.arg_type_name", !"uint2", !"air.arg_name", !"g"}
!54 = !{ptr @a_atomics, !30, !55}
!55 = !{!56, !58, !60, !61}
!56 = !{i32 0, !"air.buffer", !"air.location_index", i32 0, i32 1, !"air.read_write", !"air.address_space", i32 1, !"air.struct_type_info", !57, !"air.arg_type_size", i32 4, !"air.arg_type_align_size", i32 4, !"air.arg_type_name", !"metal::_atomic", !"air.arg_name", !"f"}
!57 = !{i32 0, i32 4, i32 0, !"float", !"__s"}
!58 = !{i32 1, !"air.buffer", !"air.location_index", i32 1, i32 1, !"air.read_write", !"air.address_space", i32 1, !"air.struct_type_info", !59, !"air.arg_type_size", i32 8, !"air.arg_type_align_size", i32 8, !"air.arg_type_name", !"metal::_atomic", !"air.arg_name", !"u64"}
!59 = !{i32 0, i32 8, i32 0, !"ulong", !"__s"}
!60 = !{i32 2, !"air.buffer", !"air.location_index", i32 2, i32 1, !"air.read_write", !"air.address_space", i32 1, !"air.arg_type_size", i32 4, !"air.arg_type_align_size", i32 4, !"air.arg_type_name", !"uint", !"air.arg_name", !"o"}
!61 = !{i32 3, !"air.thread_index_in_threadgroup", !"air.arg_type_name", !"uint", !"air.arg_name", !"i"}
!62 = !{ptr @a_tile, !30, !63}
!63 = !{!64, !66}
!64 = !{i32 0, !"air.imageblock", !"implicit", !"air.struct_type_info", !65, !"air.arg_type_align_size", i32 16, !"air.arg_type_name", !"imageblock<ib, layout_implicit>", !"air.arg_name", !"b"}
!65 = !{i32 0, i32 16, i32 0, !"float4", !"c", !"air.render_target", i32 0}
!66 = !{i32 1, !"air.thread_position_in_threadgroup", !"air.arg_type_name", !"ushort2", !"air.arg_name", !"lid"}
!67 = !{!"air.compile.denorms_disable"}
!68 = !{!"air.compile.fast_math_enable"}
!69 = !{!"air.compile.framebuffer_fetch_enable"}
!70 = !{!"Apple metal version 32023.864 (metalfe-32023.864)"}
!71 = !{i32 2, i32 8, i32 0}
!72 = !{!"Metal", i32 3, i32 1, i32 0}
!73 = !{!"audit.metal"}
!74 = !{!75, !77}
!75 = distinct !{!75, !76, !"air-alias-scope-textures"}
!76 = distinct !{!76, !"air-alias-scopes(a_lod)"}
!77 = distinct !{!77, !76, !"air-alias-scope-samplers"}
!78 = !{!79}
!79 = distinct !{!79, !80, !"air-alias-scope-arg(1)"}
!80 = distinct !{!80, !"air-alias-scopes(a_interp)"}
!81 = !{!82}
!82 = distinct !{!82, !80, !"air-alias-scope-arg(2)"}
!83 = !{!84, !84, i64 0}
!84 = !{!"omnipotent char", !85, i64 0}
!85 = !{!"Simple C++ TBAA"}
!86 = !{!87}
!87 = distinct !{!87, !88, !"air-alias-scope-textures"}
!88 = distinct !{!88, !"air-alias-scopes(a_texatomic)"}
!89 = !{!90}
!90 = distinct !{!90, !88, !"air-alias-scope-arg(3)"}
!91 = !{!92, !92, i64 0}
!92 = !{!"int", !84, i64 0}
!93 = !{!94}
!94 = distinct !{!94, !95, !"air-alias-scope-textures"}
!95 = distinct !{!95, !"air-alias-scopes(a_rog)"}
!96 = !{!97}
!97 = distinct !{!97, !98, !"air-alias-scope-arg(2)"}
!98 = distinct !{!98, !"air-alias-scopes(a_atomics)"}
!99 = !{!100, !101}
!100 = distinct !{!100, !98, !"air-alias-scope-arg(0)"}
!101 = distinct !{!101, !98, !"air-alias-scope-arg(1)"}
