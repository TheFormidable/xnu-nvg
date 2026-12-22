; air_rows: one entry per row of docs/COMPORTAMIENTOS-REFERENCIA.md (area AIR) that air2nvvm refused or got wrong,
; written by hand in the Metal toolchain's dialect (opaque pointers, as Apple's compiler 32023 writes them). Signatures
; seen in real AIR (system corpus 24H241: CoreImage's ci_stdlib / CIPortraitBlur) are marked [real]; the others follow
; the public MSL function and the AIR conventions of their family (sample_compare_depth_*, read_texture_*), marked
; [inferred]. Own reproducer; check with tools/check_air_rows.sh.
source_filename = "air_rows.metal"
target datalayout = "e-p:64:64:64-i1:8:8-i8:8:8-i16:16:16-i32:32:32-i64:64:64-f32:32:32-f64:64:64-v16:16:16-v24:32:32-v32:32:32-v48:64:64-v64:64:64-v96:128:128-v128:128:128-v192:256:256-v256:256:256-v512:512:512-v1024:1024:1024-n8:16:32"
target triple = "air64-apple-macosx15.8.0"

; ---- C-113: constexpr samplers in other spellings of __air_sampler_state than [2 x i64] (a lone i64, a struct of
; i64): each must keep its state words [inferred: older toolchains] ----
@__air_sampler_state = internal addrspace(2) constant i64 34901797601028681, align 8
@__air_sampler_state.1 = internal addrspace(2) constant { i64, i64 } { i64 34901797601020489, i64 7 }, align 8
define void @rowConstexprSampler(ptr addrspace(1) %0, ptr addrspace(1) noundef "air-buffer-no-alias" %1, i32 noundef %2) local_unnamed_addr #0 {
  %a = tail call { <4 x float>, i8 } @air.sample_texture_2d.v4f32(ptr addrspace(1) %0, ptr addrspace(2) @__air_sampler_state, <2 x float> <float 5.0e-01, float 5.0e-01>, i1 true, <2 x i32> zeroinitializer, i1 true, float 0.0, float 0.0, i32 0)
  %b = tail call { <4 x float>, i8 } @air.sample_texture_2d.v4f32(ptr addrspace(1) %0, ptr addrspace(2) @__air_sampler_state.1, <2 x float> <float 5.0e-01, float 5.0e-01>, i1 true, <2 x i32> zeroinitializer, i1 true, float 0.0, float 0.0, i32 0)
  %a0 = extractvalue { <4 x float>, i8 } %a, 0
  %b0 = extractvalue { <4 x float>, i8 } %b, 0
  %s = fadd <4 x float> %a0, %b0
  %i = zext i32 %2 to i64
  %p = getelementptr inbounds <4 x float>, ptr addrspace(1) %1, i64 %i
  store <4 x float> %s, ptr addrspace(1) %p, align 16
  ret void
}

; ---- C-158 (the AIR parts): an image atomic in a helper Apple's compiler kept out of line, simd_is_first, and a
; value carried by a loop through the helper ----
define internal fastcc i32 @helperImageAtomic(ptr addrspace(1) %t, <2 x i32> %c, i32 %v) unnamed_addr #1 {
  %r = tail call <4 x i32> @air.atomic_fetch_add_explicit_texture_2d.u.v4i32(ptr addrspace(1) %t, <2 x i32> %c, <4 x i32> splat (i32 1), i32 0, i32 3)
  %r0 = extractelement <4 x i32> %r, i64 0
  %s = add i32 %r0, %v
  ret i32 %s
}
define void @rowEeveeBits(ptr addrspace(1) %0, ptr addrspace(1) noundef "air-buffer-no-alias" %1, i32 noundef %2) local_unnamed_addr #0 {
entry:
  %c = insertelement <2 x i32> zeroinitializer, i32 %2, i64 0
  br label %loop
loop:
  %k = phi i32 [ 0, %entry ], [ %k1, %loop ]
  %acc = phi i32 [ 0, %entry ], [ %acc1, %loop ]
  %acc1 = call fastcc i32 @helperImageAtomic(ptr addrspace(1) %0, <2 x i32> %c, i32 %acc)
  %k1 = add nuw nsw i32 %k, 1
  %more = icmp ult i32 %k1, 4
  br i1 %more, label %loop, label %done
done:
  %first = tail call i1 @air.simd_is_first()
  %f = zext i1 %first to i32
  %r = add i32 %acc1, %f
  %i = zext i32 %2 to i64
  %p = getelementptr inbounds i32, ptr addrspace(1) %1, i64 %i
  store i32 %r, ptr addrspace(1) %p, align 4
  ret void
}

; ---- AIR-008: mad_hi, max3 / min3 / median3 of integers [inferred: air.<fn>.<s|u>.<ty>, as mul_hi] ----
define void @rowIntOps(ptr addrspace(1) noundef "air-buffer-no-alias" %0, i32 noundef %1) local_unnamed_addr #0 {
  %i = zext i32 %1 to i64
  %p = getelementptr inbounds i32, ptr addrspace(1) %0, i64 %i
  %x = load i32, ptr addrspace(1) %p, align 4
  %a = tail call i32 @air.mad_hi.s.i32(i32 %x, i32 %1, i32 7)
  %b = tail call i32 @air.max3.s.i32(i32 %a, i32 %x, i32 %1)
  %c = tail call i32 @air.min3.u.i32(i32 %b, i32 %x, i32 %1)
  %d = tail call i32 @air.median3.s.i32(i32 %c, i32 %x, i32 %1)
  %e = tail call i32 @air.mad_hi.u.i32(i32 %d, i32 %x, i32 %a)
  store i32 %e, ptr addrspace(1) %p, align 4
  ret void
}

; ---- AIR-012: [[quadgroups_per_threadgroup]] = ceil(threads per threadgroup / 4) ----
define void @rowQuadCount(ptr addrspace(1) noundef "air-buffer-no-alias" %0, i32 noundef %1, i32 noundef %2) local_unnamed_addr #0 {
  %i = zext i32 %1 to i64
  %p = getelementptr inbounds i32, ptr addrspace(1) %0, i64 %i
  store i32 %2, ptr addrspace(1) %p, align 4
  ret void
}

; ---- AIR-004 / AIR-005: sinpi, cospi, tanpi, asinh, acosh, atanh (+ fast_, half) [real: sinpi/cospi.f16] ----
define void @rowMath(ptr addrspace(1) noundef "air-buffer-no-alias" %0, i32 noundef %1) local_unnamed_addr #0 {
  %i = zext i32 %1 to i64
  %p = getelementptr inbounds float, ptr addrspace(1) %0, i64 %i
  %x = load float, ptr addrspace(1) %p, align 4
  %a = tail call float @air.sinpi.f32(float %x)
  %b = tail call float @air.cospi.f32(float %a)
  %c = tail call float @air.tanpi.f32(float %b)
  %d = tail call float @air.asinh.f32(float %c)
  %e = tail call float @air.acosh.f32(float %d)
  %f = tail call float @air.atanh.f32(float %e)
  %g = tail call fast float @air.fast_sinpi.f32(float %f)
  %h = tail call fast float @air.fast_atanh.f32(float %g)
  %xh = fptrunc float %h to half
  %j = tail call half @air.cospi.f16(half %xh)
  %k = tail call half @air.asinh.f16(half %j)
  %v = insertelement <2 x float> undef, float %h, i64 0
  %w = shufflevector <2 x float> %v, <2 x float> undef, <2 x i32> zeroinitializer
  %m = tail call <2 x float> @air.acosh.v2f32(<2 x float> %w)
  %m0 = extractelement <2 x float> %m, i64 1
  %kf = fpext half %k to float
  %r = fadd float %kf, %m0
  store float %r, ptr addrspace(1) %p, align 4
  ret void
}

; ---- AIR-006: sincos(x, cosval) -> sin, cos stored through the thread pointer [real: air.fast_sincos.f32] ----
define void @rowSincos(ptr addrspace(1) noundef "air-buffer-no-alias" %0, i32 noundef %1) local_unnamed_addr #0 {
  %c = alloca float, align 4
  %cv = alloca <2 x float>, align 8
  %i = zext i32 %1 to i64
  %p = getelementptr inbounds float, ptr addrspace(1) %0, i64 %i
  %x = load float, ptr addrspace(1) %p, align 4
  %s = tail call float @air.sincos.f32(float %x, ptr nonnull %c)
  %co = load float, ptr %c, align 4
  %s2 = tail call fast float @air.fast_sincos.f32(float %co, ptr nonnull %c)
  %co2 = load float, ptr %c, align 4
  %v = insertelement <2 x float> undef, float %s2, i64 0
  %v2 = insertelement <2 x float> %v, float %co2, i64 1
  %sv = tail call <2 x float> @air.sincos.v2f32(<2 x float> %v2, ptr nonnull %cv)
  %cvv = load <2 x float>, ptr %cv, align 8
  %t = fadd <2 x float> %sv, %cvv
  %t0 = extractelement <2 x float> %t, i64 0
  %t1 = extractelement <2 x float> %t, i64 1
  %r0 = fadd float %s, %t0
  %r = fadd float %r0, %t1
  store float %r, ptr addrspace(1) %p, align 4
  ret void
}

; ---- AIR-007: distance(a, b) = length(a - b) [inferred: air.distance.v<N><ty>(a, b)] ----
define void @rowDistance(ptr addrspace(1) noundef "air-buffer-no-alias" %0, i32 noundef %1) local_unnamed_addr #0 {
  %i = zext i32 %1 to i64
  %p = getelementptr inbounds <4 x float>, ptr addrspace(1) %0, i64 %i
  %v = load <4 x float>, ptr addrspace(1) %p, align 16
  %a = shufflevector <4 x float> %v, <4 x float> undef, <3 x i32> <i32 0, i32 1, i32 2>
  %b = shufflevector <4 x float> %v, <4 x float> undef, <3 x i32> <i32 1, i32 2, i32 3>
  %d = tail call float @air.distance.v3f32(<3 x float> %a, <3 x float> %b)
  %l = fsub <3 x float> %a, %b
  %ll = tail call float @air.length.v3f32(<3 x float> %l)
  %a2 = shufflevector <4 x float> %v, <4 x float> undef, <2 x i32> <i32 0, i32 1>
  %b2 = shufflevector <4 x float> %v, <4 x float> undef, <2 x i32> <i32 2, i32 3>
  %f = tail call fast float @air.fast_distance.v2f32(<2 x float> %a2, <2 x float> %b2)
  %h = fptrunc <4 x float> %v to <4 x half>
  %hz = shufflevector <4 x half> %h, <4 x half> undef, <4 x i32> <i32 3, i32 2, i32 1, i32 0>
  %dh = tail call half @air.distance.v4f16(<4 x half> %h, <4 x half> %hz)
  %dhf = fpext half %dh to float
  %r0 = fsub float %d, %ll
  %r1 = fadd float %r0, %f
  %r = fadd float %r1, %dhf
  %o = getelementptr inbounds float, ptr addrspace(1) %0, i64 %i
  store float %r, ptr addrspace(1) %o, align 4
  ret void
}

; ---- AIR-001 / C-109: rasterization rate map decoding with no rate maps: the coordinate as is [inferred] ----
define void @rowRateMap(ptr addrspace(1) noundef "air-buffer-no-alias" %0, ptr addrspace(2) noundef "air-buffer-no-alias" %1, i32 noundef %2) local_unnamed_addr #0 {
  %i = zext i32 %2 to i64
  %p = getelementptr inbounds <2 x float>, ptr addrspace(1) %0, i64 %i
  %x = load <2 x float>, ptr addrspace(1) %p, align 8
  %y = tail call <2 x float> @air.map_screen_to_physical_coordinates(ptr addrspace(2) %1, <2 x float> %x, i32 0)
  %z = tail call <2 x float> @air.map_physical_to_screen_coordinates(ptr addrspace(2) %1, <2 x float> %y, i32 0)
  store <2 x float> %z, ptr addrspace(1) %p, align 8
  ret void
}

; ---- AIR-002 / C-116: depth2d::gather_compare(s, coord, ref[, offset]) [inferred from sample_compare_depth_2d] ----
define void @rowGatherCompare(ptr addrspace(1) %0, ptr addrspace(2) %1, ptr addrspace(1) noundef "air-buffer-no-alias" %2, i32 noundef %3) local_unnamed_addr #0 {
  %i = zext i32 %3 to i64
  %rp = getelementptr inbounds <4 x float>, ptr addrspace(1) %2, i64 %i
  %rv = load <4 x float>, ptr addrspace(1) %rp, align 16
  %ref = extractelement <4 x float> %rv, i64 0
  %g = tail call { <4 x float>, i8 } @air.gather_compare_depth_2d.v4f32(ptr addrspace(1) %0, ptr addrspace(2) %1, i32 1, <2 x float> <float 5.000000e-01, float 5.000000e-01>, float %ref, <2 x i32> zeroinitializer, i32 0)
  %g0 = extractvalue { <4 x float>, i8 } %g, 0
  %h = tail call { <4 x float>, i8 } @air.gather_compare_depth_2d.v4f32(ptr addrspace(1) %0, ptr addrspace(2) %1, i32 1, <2 x float> <float 2.500000e-01, float 7.500000e-01>, float %ref, <2 x i32> <i32 1, i32 -1>, i32 0)
  %h0 = extractvalue { <4 x float>, i8 } %h, 0
  %s = fadd <4 x float> %g0, %h0
  store <4 x float> %s, ptr addrspace(1) %rp, align 16
  ret void
}

; ---- AIR-003: depth2d::read(coord, lod), depth2d_array::read(coord, layer, lod), depth2d_ms::read(coord, sample) ----
define void @rowReadDepth(ptr addrspace(1) %0, ptr addrspace(1) %1, ptr addrspace(1) %2, ptr addrspace(1) noundef "air-buffer-no-alias" %3, <2 x i32> noundef %4) local_unnamed_addr #0 {
  %a = tail call { float, i8 } @air.read_depth_2d.f32(ptr addrspace(1) %0, <2 x i32> %4, i32 0, i32 1)
  %a0 = extractvalue { float, i8 } %a, 0
  %b = tail call { float, i8 } @air.read_depth_2d_array.f32(ptr addrspace(1) %1, <2 x i32> %4, i32 1, i32 0, i32 1)
  %b0 = extractvalue { float, i8 } %b, 0
  %c = tail call { float, i8 } @air.read_depth_2d_ms.f32(ptr addrspace(1) %2, <2 x i32> %4, i32 2, i32 1)
  %c0 = extractvalue { float, i8 } %c, 0
  %s0 = fadd float %a0, %b0
  %s = fadd float %s0, %c0
  %x = extractelement <2 x i32> %4, i64 0
  %xi = zext i32 %x to i64
  %o = getelementptr inbounds float, ptr addrspace(1) %3, i64 %xi
  store float %s, ptr addrspace(1) %o, align 4
  ret void
}

; ---- C-107: an empty inline asm (ANGLE's optimization barrier), with and without a tied value ----
define void @rowEmptyAsm(ptr addrspace(1) noundef "air-buffer-no-alias" %0, i32 noundef %1) local_unnamed_addr #0 {
  %i = zext i32 %1 to i64
  %p = getelementptr inbounds float, ptr addrspace(1) %0, i64 %i
  %x = load float, ptr addrspace(1) %p, align 4
  call void asm sideeffect "", "~{memory}"()
  %y = call float asm "", "=r,0"(float %x)
  %z = fadd float %y, 1.000000e+00
  store float %z, ptr addrspace(1) %p, align 4
  ret void
}

; ---- C-143: a local struct zeroed with llvm.memset (padding included), then read ----
%struct.L = type { float, i32, <4 x float>, [3 x float] }
define void @rowMemset(ptr addrspace(1) noundef "air-buffer-no-alias" %0, i32 noundef %1) local_unnamed_addr #0 {
  %l = alloca %struct.L, align 16
  call void @llvm.memset.p0.i64(ptr align 16 %l, i8 0, i64 48, i1 false)
  %i = zext i32 %1 to i64
  %f1 = getelementptr inbounds %struct.L, ptr %l, i64 0, i32 1
  store i32 %1, ptr %f1, align 4
  %f3 = getelementptr inbounds %struct.L, ptr %l, i64 0, i32 3, i64 %i
  %v = load float, ptr %f3, align 4
  %a = load float, ptr %l, align 16
  %s = fadd float %v, %a
  %p = getelementptr inbounds float, ptr addrspace(1) %0, i64 %i
  store float %s, ptr addrspace(1) %p, align 4
  ret void
}

; ---- C-125: a device buffer passed to a helper that is not inlined by Apple's compiler ----
define internal fastcc float @helperSum(ptr addrspace(1) nocapture readonly %b, i64 %n) unnamed_addr #1 {
  %p = getelementptr inbounds float, ptr addrspace(1) %b, i64 %n
  %x = load float, ptr addrspace(1) %p, align 4
  %q = getelementptr inbounds float, ptr addrspace(1) %p, i64 1
  %y = load float, ptr addrspace(1) %q, align 4
  %s = fadd float %x, %y
  ret float %s
}
define void @rowHelperBuffer(ptr addrspace(1) noundef "air-buffer-no-alias" %0, ptr addrspace(1) noundef "air-buffer-no-alias" %1, i32 noundef %2) local_unnamed_addr #0 {
  %i = zext i32 %2 to i64
  %s = call fastcc float @helperSum(ptr addrspace(1) %1, i64 %i)
  %t = call fastcc float @helperSum(ptr addrspace(1) %0, i64 %i)
  %r = fadd float %s, %t
  %p = getelementptr inbounds float, ptr addrspace(1) %0, i64 %i
  store float %r, ptr addrspace(1) %p, align 4
  ret void
}

; ---- C-112: array<texture2d<float>, 4> indexed by a constant and by a value [inferred from array<sampler, n>] ----
define void @rowTextureArray(ptr nocapture readonly byval([4 x ptr addrspace(1)]) %0, ptr addrspace(1) noundef "air-buffer-no-alias" %1, i32 noundef %2) local_unnamed_addr #0 {
  %k = and i32 %2, 3
  %ki = zext i32 %k to i64
  %t2p = getelementptr inbounds [4 x ptr addrspace(1)], ptr %0, i64 0, i64 2
  %t2 = load ptr addrspace(1), ptr %t2p, align 8
  %tkp = getelementptr inbounds [4 x ptr addrspace(1)], ptr %0, i64 0, i64 %ki
  %tk = load ptr addrspace(1), ptr %tkp, align 8
  %c = insertelement <2 x i32> zeroinitializer, i32 %2, i64 0
  %a = tail call { <4 x float>, i8 } @air.read_texture_2d.v4f32(ptr addrspace(1) %t2, <2 x i32> %c, i32 0, i32 1)
  %a0 = extractvalue { <4 x float>, i8 } %a, 0
  %b = tail call { <4 x float>, i8 } @air.read_texture_2d.v4f32(ptr addrspace(1) %tk, <2 x i32> %c, i32 0, i32 1)
  %b0 = extractvalue { <4 x float>, i8 } %b, 0
  %s = fadd <4 x float> %a0, %b0
  %i = zext i32 %2 to i64
  %p = getelementptr inbounds <4 x float>, ptr addrspace(1) %1, i64 %i
  store <4 x float> %s, ptr addrspace(1) %p, align 16
  ret void
}

; ---- C-060: a fragment function that samples only in a branch; the texel must reach the output ----
define <4 x float> @rowBranchSample(<4 x float> %pos, <2 x float> %uv, ptr addrspace(1) %t, ptr addrspace(2) %s) local_unnamed_addr #0 {
  %u = extractelement <2 x float> %uv, i64 0
  %c = fcmp ogt float %u, 5.000000e-01
  br i1 %c, label %yes, label %no
yes:
  %r = tail call { <4 x float>, i8 } @air.sample_texture_2d.v4f32(ptr addrspace(1) %t, ptr addrspace(2) %s, <2 x float> %uv, i1 true, <2 x i32> zeroinitializer, i1 false, float 0.000000e+00, float 0.000000e+00, i32 0)
  %r0 = extractvalue { <4 x float>, i8 } %r, 0
  br label %done
no:
  br label %done
done:
  %o = phi <4 x float> [ %r0, %yes ], [ <float 0.0, float 0.0, float 0.0, float 1.0>, %no ]
  ret <4 x float> %o
}

; ---- AIR-009: simd/quad shuffle_rotate_up/down, simd/quad shuffle_and_fill_up/down [real: and_fill_down.v4f16 with
; i16 delta and modulo, QuartzCore tile_simd_blur; the others inferred from it and the public MSL functions] ----
define void @rowSimdRotate(ptr addrspace(1) noundef "air-buffer-no-alias" %0, i32 noundef %1) local_unnamed_addr #0 {
  %i = zext i32 %1 to i64
  %p = getelementptr inbounds float, ptr addrspace(1) %0, i64 %i
  %x = load float, ptr addrspace(1) %p, align 4
  %y = fadd float %x, 1.0
  %a = tail call float @air.simd_shuffle_rotate_down.f32(float %x, i16 3)
  %b = tail call float @air.simd_shuffle_rotate_up.f32(float %a, i16 5)
  %c = tail call float @air.quad_shuffle_rotate_down.f32(float %b, i16 1)
  %d = tail call float @air.quad_shuffle_rotate_up.f32(float %c, i16 3)
  %e = tail call float @air.simd_shuffle_and_fill_down.f32(float %d, float %y, i16 2, i16 32)
  %f = tail call float @air.simd_shuffle_and_fill_up.f32(float %e, float %y, i16 2, i16 8)
  %g = tail call float @air.quad_shuffle_and_fill_down.f32(float %f, float %y, i16 1, i16 4)
  %h = tail call float @air.quad_shuffle_and_fill_up.f32(float %g, float %y, i16 1)
  %v = insertelement <4 x float> poison, float %h, i64 0
  %vh = fptrunc <4 x float> %v to <4 x half>
  %w = tail call <4 x half> @air.simd_shuffle_and_fill_down.v4f16(<4 x half> %vh, <4 x half> %vh, i16 1, i16 16)
  %wu = tail call i32 @air.simd_shuffle_rotate_down.u.i32(i32 %1, i32 7)
  %w0 = extractelement <4 x half> %w, i64 0
  %wf = fpext half %w0 to float
  %wuf = uitofp i32 %wu to float
  %s = fadd float %wf, %wuf
  store float %s, ptr addrspace(1) %p, align 4
  ret void
}

; ---- AIR-017: unpack rgb10a2 / rg11b10f / rgb9e5, pack rgb10a2 [inferred: air.(un)pack.unorm.<format>.<float type>,
; as unorm.rgb565]; checked on the CPU by air_rows_pack.c (cpu_exec.py) over 2^32 / 509 words and the edge words ----
define void @rowPack(ptr addrspace(1) noundef "air-buffer-no-alias" %0, ptr addrspace(1) noundef "air-buffer-no-alias" %1, i32 noundef %2) local_unnamed_addr #0 {
  %i = zext i32 %2 to i64
  %p = getelementptr inbounds i32, ptr addrspace(1) %0, i64 %i
  %w = load i32, ptr addrspace(1) %p, align 4
  %u = tail call <4 x float> @air.unpack.unorm.rgb10a2.v4f32(i32 %w)
  %k = tail call i32 @air.pack.unorm.rgb10a2.v4f32(<4 x float> %u)
  store i32 %k, ptr addrspace(1) %p, align 4
  %f = tail call <3 x float> @air.unpack.unorm.rg11b10f.v3f32(i32 %w)
  %g = tail call <3 x float> @air.unpack.unorm.rgb9e5.v3f32(i32 %w)
  %h = tail call <3 x half> @air.unpack.unorm.rg11b10f.v3f16(i32 %w)
  %o = mul nuw i64 %i, 12
  %q0 = getelementptr inbounds float, ptr addrspace(1) %1, i64 %o
  store <4 x float> %u, ptr addrspace(1) %q0, align 4
  %q1 = getelementptr inbounds float, ptr addrspace(1) %q0, i64 4
  store <3 x float> %f, ptr addrspace(1) %q1, align 4
  %q2 = getelementptr inbounds float, ptr addrspace(1) %q0, i64 7
  store <3 x float> %g, ptr addrspace(1) %q2, align 4
  %h0 = extractelement <3 x half> %h, i64 2
  %hf = fpext half %h0 to float
  %q3 = getelementptr inbounds float, ptr addrspace(1) %q0, i64 10
  store float %hf, ptr addrspace(1) %q3, align 4
  ret void
}

; ---- AIR-018: float/half/int <-> bfloat (MSL 3.1) [inferred: air.convert.<to kind>.bf16.<from kind>.<from ty> and back,
; the bfloat type of LLVM]; checked on the CPU by air_rows_bf16.c (cpu_exec.py) ----
define void @rowBf16(ptr addrspace(1) noundef "air-buffer-no-alias" %0, ptr addrspace(1) noundef "air-buffer-no-alias" %1, i32 noundef %2) local_unnamed_addr #0 {
  %i = zext i32 %2 to i64
  %p = getelementptr inbounds float, ptr addrspace(1) %0, i64 %i
  %x = load float, ptr addrspace(1) %p, align 4
  %xi = bitcast float %x to i32
  %b = tail call bfloat @air.convert.f.bf16.f.f32(float %x)
  %f = tail call float @air.convert.f.f32.f.bf16(bfloat %b)
  %bs = tail call bfloat @air.convert.f.bf16.s.i32(i32 %xi)
  %bu = tail call bfloat @air.convert.f.bf16.u.i32(i32 %xi)
  %si = tail call i32 @air.convert.s.i32.f.bf16(bfloat %b)
  %h = tail call half @air.convert.f.f16.f.bf16(bfloat %b)
  %v = insertelement <2 x float> <float 1.0, float 1.0>, float %x, i64 1
  %bv = tail call <2 x bfloat> @air.convert.f.v2bf16.f.v2f32(<2 x float> %v)
  %bv1 = extractelement <2 x bfloat> %bv, i64 1
  %o = mul nuw i64 %i, 7
  %q = getelementptr inbounds i32, ptr addrspace(1) %1, i64 %o
  %b0 = bitcast bfloat %b to i16
  %w0 = zext i16 %b0 to i32
  store i32 %w0, ptr addrspace(1) %q, align 4
  %w1 = bitcast float %f to i32
  %q1 = getelementptr inbounds i32, ptr addrspace(1) %q, i64 1
  store i32 %w1, ptr addrspace(1) %q1, align 4
  %b2 = bitcast bfloat %bs to i16
  %w2 = zext i16 %b2 to i32
  %q2 = getelementptr inbounds i32, ptr addrspace(1) %q, i64 2
  store i32 %w2, ptr addrspace(1) %q2, align 4
  %b3 = bitcast bfloat %bu to i16
  %w3 = zext i16 %b3 to i32
  %q3 = getelementptr inbounds i32, ptr addrspace(1) %q, i64 3
  store i32 %w3, ptr addrspace(1) %q3, align 4
  %q4 = getelementptr inbounds i32, ptr addrspace(1) %q, i64 4
  store i32 %si, ptr addrspace(1) %q4, align 4
  %b5 = bitcast half %h to i16
  %w5 = zext i16 %b5 to i32
  %q5 = getelementptr inbounds i32, ptr addrspace(1) %q, i64 5
  store i32 %w5, ptr addrspace(1) %q5, align 4
  %b6 = bitcast bfloat %bv1 to i16
  %w6 = zext i16 %b6 to i32
  %q6 = getelementptr inbounds i32, ptr addrspace(1) %q, i64 6
  store i32 %w6, ptr addrspace(1) %q6, align 4
  ret void
}

; ---- AIR-011: simdgroup_event::async_copy 1d / 2d (device -> threadgroup), wait, null events [inferred: the MSL
; header's __metal_simdgroup_async_copy_1d/_2d, __metal_wait_simdgroup_events, events as pointers]; checked on the CPU
; by air_rows_acopy.c (cpu_exec.py) ----
@rowAsyncCopy.tg = internal unnamed_addr addrspace(3) global [64 x float] undef, align 4
define void @rowAsyncCopy(ptr addrspace(1) noundef "air-buffer-no-alias" %0, ptr addrspace(1) noundef "air-buffer-no-alias" %1, i32 noundef %2) local_unnamed_addr #0 {
  %ev = alloca [3 x ptr], align 8
  %t1 = getelementptr inbounds float, ptr addrspace(3) @rowAsyncCopy.tg, i64 16
  %t2 = getelementptr inbounds float, ptr addrspace(3) @rowAsyncCopy.tg, i64 48
  %e1 = tail call ptr @air.simdgroup_async_copy_1d.p3i8.p1i8(i64 4, i64 4, ptr addrspace(3) @rowAsyncCopy.tg, ptr addrspace(1) %1, i64 16)
  %e2 = tail call ptr @air.simdgroup_async_copy_2d.p3i8.p1i8(i64 4, i64 4, ptr addrspace(3) %t1, i64 8, i64 1, <2 x i64> <i64 8, i64 4>, ptr addrspace(1) %1, i64 10, i64 1, <2 x i64> <i64 6, i64 3>, <2 x i64> <i64 1, i64 0>, i32 0)
  %e3 = tail call ptr @air.simdgroup_async_copy_2d.p3i8.p1i8(i64 4, i64 4, ptr addrspace(3) %t2, i64 4, i64 1, <2 x i64> <i64 4, i64 4>, ptr addrspace(1) %1, i64 10, i64 1, <2 x i64> <i64 3, i64 2>, <2 x i64> <i64 0, i64 0>, i32 1)
  store ptr %e1, ptr %ev, align 8
  %ev1 = getelementptr inbounds ptr, ptr %ev, i64 1
  store ptr %e2, ptr %ev1, align 8
  %ev2 = getelementptr inbounds ptr, ptr %ev, i64 2
  store ptr %e3, ptr %ev2, align 8
  call void @air.wait_simdgroup_events(i32 3, ptr %ev)
  %nl = tail call ptr @air.get_null_simdgroup_event()
  %n0 = tail call i1 @air.is_null_simdgroup_event(ptr %nl)
  %n1 = tail call i1 @air.is_null_simdgroup_event(ptr %e1)
  %i = zext i32 %2 to i64
  %src = getelementptr inbounds float, ptr addrspace(3) @rowAsyncCopy.tg, i64 %i
  %v = load float, ptr addrspace(3) %src, align 4
  %dst = getelementptr inbounds float, ptr addrspace(1) %0, i64 %i
  store float %v, ptr addrspace(1) %dst, align 4
  %z0 = uitofp i1 %n0 to float
  %z1 = uitofp i1 %n1 to float
  %f = fadd float %z0, %z1
  %d64 = getelementptr inbounds float, ptr addrspace(1) %0, i64 64
  store float %f, ptr addrspace(1) %d64, align 4
  ret void
}

; ---- C-061: a float3 loaded from struct { float a[8]; } at a[1] (4-byte aligned, as Apple's compiler writes it) ----
%struct.ScalarArr = type { [8 x float] }
define void @rowStructVec(ptr addrspace(1) noundef "air-buffer-no-alias" %0, ptr addrspace(1) noundef "air-buffer-no-alias" %1, i32 noundef %2) local_unnamed_addr #0 {
  %i = zext i32 %2 to i64
  %s = getelementptr inbounds %struct.ScalarArr, ptr addrspace(1) %1, i64 %i
  %a1 = getelementptr inbounds %struct.ScalarArr, ptr addrspace(1) %s, i64 0, i32 0, i64 1
  %v = load <3 x float>, ptr addrspace(1) %a1, align 4
  %x = extractelement <3 x float> %v, i64 0
  %y = extractelement <3 x float> %v, i64 1
  %z = extractelement <3 x float> %v, i64 2
  %t = fadd float %x, %y
  %u = fadd float %t, %z
  %p = getelementptr inbounds float, ptr addrspace(1) %0, i64 %i
  store float %u, ptr addrspace(1) %p, align 4
  ret void
}

; ---- C-064 (AIR parts): threadgroup float4 a[16] indexed as scalars, and a select of two of its pointers compared with
; a third; checked on the CPU by air_rows_tg.c (cpu_exec.py) ----
@rowTgScalar.tg = internal unnamed_addr addrspace(3) global [16 x <4 x float>] undef, align 16
define void @rowTgScalar(ptr addrspace(1) noundef "air-buffer-no-alias" %0, i32 noundef %1) local_unnamed_addr #0 {
  %i = zext i32 %1 to i64
  %p = getelementptr inbounds float, ptr addrspace(1) %0, i64 %i
  %x = load float, ptr addrspace(1) %p, align 4
  %e = getelementptr inbounds float, ptr addrspace(3) @rowTgScalar.tg, i64 %i
  store float %x, ptr addrspace(3) %e, align 4
  tail call void @air.wg.barrier(i32 2, i32 1)
  %j = xor i64 %i, 5
  %f = getelementptr inbounds float, ptr addrspace(3) @rowTgScalar.tg, i64 %j
  %y = load float, ptr addrspace(3) %f, align 4
  %c = icmp ult i64 %i, 8
  %sel = select i1 %c, ptr addrspace(3) %e, ptr addrspace(3) %f
  %eq = icmp eq ptr addrspace(3) %sel, getelementptr inbounds (float, ptr addrspace(3) @rowTgScalar.tg, i64 3)
  %z = select i1 %eq, float -1.0, float %y
  %g = getelementptr inbounds <4 x float>, ptr addrspace(3) @rowTgScalar.tg, i64 2
  %lt = icmp ult ptr addrspace(3) %f, %g
  %w = select i1 %lt, float 100.0, float 0.0
  %r = fadd float %z, %w
  tail call void @air.wg.barrier(i32 2, i32 1)
  store float %r, ptr addrspace(1) %p, align 4
  ret void
}

; ---- C-087: an atomic on a threadgroup atomic_int a[1] with no index (the array's own address) ----
@rowTgAtomicNoIndex.a = internal unnamed_addr addrspace(3) global [1 x i32] undef, align 4
define void @rowTgAtomicNoIndex(ptr addrspace(1) noundef "air-buffer-no-alias" %0, i32 noundef %1) local_unnamed_addr #0 {
  %c = icmp eq i32 %1, 0
  br i1 %c, label %init, label %go
init:
  store i32 0, ptr addrspace(3) @rowTgAtomicNoIndex.a, align 4
  br label %go
go:
  tail call void @air.wg.barrier(i32 2, i32 1)
  %o = tail call i32 @air.atomic.local.add.u.i32(ptr addrspace(3) @rowTgAtomicNoIndex.a, i32 1, i32 0, i32 2, i1 true)
  tail call void @air.wg.barrier(i32 2, i32 1)
  %v = load i32, ptr addrspace(3) @rowTgAtomicNoIndex.a, align 4
  %i = zext i32 %1 to i64
  %p = getelementptr inbounds i32, ptr addrspace(1) %0, i64 %i
  %s = add i32 %v, %o
  store i32 %s, ptr addrspace(1) %p, align 4
  ret void
}

declare float @air.sinpi.f32(float) local_unnamed_addr #2
declare float @air.cospi.f32(float) local_unnamed_addr #2
declare float @air.tanpi.f32(float) local_unnamed_addr #2
declare float @air.asinh.f32(float) local_unnamed_addr #2
declare float @air.acosh.f32(float) local_unnamed_addr #2
declare float @air.atanh.f32(float) local_unnamed_addr #2
declare float @air.fast_sinpi.f32(float) local_unnamed_addr #2
declare float @air.fast_atanh.f32(float) local_unnamed_addr #2
declare half @air.cospi.f16(half) local_unnamed_addr #2
declare half @air.asinh.f16(half) local_unnamed_addr #2
declare <2 x float> @air.acosh.v2f32(<2 x float>) local_unnamed_addr #2
declare float @air.sincos.f32(float, ptr nocapture writeonly) local_unnamed_addr #3
declare float @air.fast_sincos.f32(float, ptr nocapture writeonly) local_unnamed_addr #3
declare <2 x float> @air.sincos.v2f32(<2 x float>, ptr nocapture writeonly) local_unnamed_addr #3
declare float @air.distance.v3f32(<3 x float>, <3 x float>) local_unnamed_addr #2
declare float @air.length.v3f32(<3 x float>) local_unnamed_addr #2
declare float @air.fast_distance.v2f32(<2 x float>, <2 x float>) local_unnamed_addr #2
declare half @air.distance.v4f16(<4 x half>, <4 x half>) local_unnamed_addr #2
declare <2 x float> @air.map_screen_to_physical_coordinates(ptr addrspace(2), <2 x float>, i32) local_unnamed_addr #4
declare <2 x float> @air.map_physical_to_screen_coordinates(ptr addrspace(2), <2 x float>, i32) local_unnamed_addr #4
declare { <4 x float>, i8 } @air.gather_compare_depth_2d.v4f32(ptr addrspace(1), ptr addrspace(2), i32, <2 x float>, float, <2 x i32>, i32) local_unnamed_addr #4
declare { float, i8 } @air.read_depth_2d.f32(ptr addrspace(1), <2 x i32>, i32, i32) local_unnamed_addr #4
declare { float, i8 } @air.read_depth_2d_array.f32(ptr addrspace(1), <2 x i32>, i32, i32, i32) local_unnamed_addr #4
declare { float, i8 } @air.read_depth_2d_ms.f32(ptr addrspace(1), <2 x i32>, i32, i32) local_unnamed_addr #4
declare { <4 x float>, i8 } @air.read_texture_2d.v4f32(ptr addrspace(1), <2 x i32>, i32, i32) local_unnamed_addr #4
declare { <4 x float>, i8 } @air.sample_texture_2d.v4f32(ptr addrspace(1), ptr addrspace(2), <2 x float>, i1, <2 x i32>, i1, float, float, i32) local_unnamed_addr #4
declare <4 x i32> @air.atomic_fetch_add_explicit_texture_2d.u.v4i32(ptr addrspace(1) nocapture, <2 x i32>, <4 x i32>, i32, i32) local_unnamed_addr #4
declare i1 @air.simd_is_first() local_unnamed_addr #4
declare i32 @air.mad_hi.s.i32(i32, i32, i32) local_unnamed_addr #2
declare i32 @air.mad_hi.u.i32(i32, i32, i32) local_unnamed_addr #2
declare i32 @air.max3.s.i32(i32, i32, i32) local_unnamed_addr #2
declare i32 @air.min3.u.i32(i32, i32, i32) local_unnamed_addr #2
declare i32 @air.median3.s.i32(i32, i32, i32) local_unnamed_addr #2
declare float @air.simd_shuffle_rotate_down.f32(float, i16) local_unnamed_addr #4
declare float @air.simd_shuffle_rotate_up.f32(float, i16) local_unnamed_addr #4
declare float @air.quad_shuffle_rotate_down.f32(float, i16) local_unnamed_addr #4
declare float @air.quad_shuffle_rotate_up.f32(float, i16) local_unnamed_addr #4
declare float @air.simd_shuffle_and_fill_down.f32(float, float, i16, i16) local_unnamed_addr #4
declare float @air.simd_shuffle_and_fill_up.f32(float, float, i16, i16) local_unnamed_addr #4
declare float @air.quad_shuffle_and_fill_down.f32(float, float, i16, i16) local_unnamed_addr #4
declare float @air.quad_shuffle_and_fill_up.f32(float, float, i16) local_unnamed_addr #4
declare <4 x half> @air.simd_shuffle_and_fill_down.v4f16(<4 x half>, <4 x half>, i16, i16) local_unnamed_addr #4
declare i32 @air.simd_shuffle_rotate_down.u.i32(i32, i32) local_unnamed_addr #4
declare <4 x float> @air.unpack.unorm.rgb10a2.v4f32(i32) local_unnamed_addr #2
declare i32 @air.pack.unorm.rgb10a2.v4f32(<4 x float>) local_unnamed_addr #2
declare <3 x float> @air.unpack.unorm.rg11b10f.v3f32(i32) local_unnamed_addr #2
declare <3 x float> @air.unpack.unorm.rgb9e5.v3f32(i32) local_unnamed_addr #2
declare <3 x half> @air.unpack.unorm.rg11b10f.v3f16(i32) local_unnamed_addr #2
declare bfloat @air.convert.f.bf16.f.f32(float) local_unnamed_addr #2
declare float @air.convert.f.f32.f.bf16(bfloat) local_unnamed_addr #2
declare bfloat @air.convert.f.bf16.s.i32(i32) local_unnamed_addr #2
declare bfloat @air.convert.f.bf16.u.i32(i32) local_unnamed_addr #2
declare i32 @air.convert.s.i32.f.bf16(bfloat) local_unnamed_addr #2
declare half @air.convert.f.f16.f.bf16(bfloat) local_unnamed_addr #2
declare <2 x bfloat> @air.convert.f.v2bf16.f.v2f32(<2 x float>) local_unnamed_addr #2
declare ptr @air.simdgroup_async_copy_1d.p3i8.p1i8(i64, i64, ptr addrspace(3), ptr addrspace(1), i64) local_unnamed_addr #4
declare ptr @air.simdgroup_async_copy_2d.p3i8.p1i8(i64, i64, ptr addrspace(3), i64, i64, <2 x i64>, ptr addrspace(1), i64, i64, <2 x i64>, <2 x i64>, i32) local_unnamed_addr #4
declare void @air.wait_simdgroup_events(i32, ptr) local_unnamed_addr #4
declare ptr @air.get_null_simdgroup_event() local_unnamed_addr #2
declare i1 @air.is_null_simdgroup_event(ptr) local_unnamed_addr #2
declare void @air.wg.barrier(i32, i32) local_unnamed_addr #4
declare i32 @air.atomic.local.add.u.i32(ptr addrspace(3), i32, i32, i32, i1) local_unnamed_addr #4
declare void @llvm.memset.p0.i64(ptr nocapture writeonly, i8, i64, i1 immarg)

attributes #0 = { convergent mustprogress nounwind }
attributes #1 = { noinline nounwind }
attributes #2 = { mustprogress nofree nounwind readnone willreturn }
attributes #3 = { argmemonly mustprogress nofree nounwind willreturn writeonly }
attributes #4 = { argmemonly convergent mustprogress nofree nounwind readonly willreturn }

!air.kernel = !{!1, !5, !6, !7, !10, !14, !20, !21, !22, !25, !50, !53, !57, !58, !61, !62, !66, !69, !71, !73, !74}
!air.fragment = !{!30}

!1 = !{ptr @rowMath, !2, !3}
!2 = !{}
!3 = !{!4, !9}
!4 = !{i32 0, !"air.buffer", !"air.location_index", i32 0, i32 1, !"air.read_write", !"air.address_space", i32 1, !"air.arg_type_size", i32 4, !"air.arg_type_align_size", i32 4, !"air.arg_type_name", !"float", !"air.arg_name", !"d"}
!9 = !{i32 1, !"air.thread_position_in_grid", !"air.arg_type_name", !"uint", !"air.arg_name", !"gid"}
!5 = !{ptr @rowSincos, !2, !3}
!6 = !{ptr @rowDistance, !2, !3}
!7 = !{ptr @rowRateMap, !2, !8}
!8 = !{!4, !11, !12}
!11 = !{i32 1, !"air.buffer", !"air.location_index", i32 1, i32 1, !"air.read", !"air.address_space", i32 2, !"air.arg_type_size", i32 16, !"air.arg_type_align_size", i32 8, !"air.arg_type_name", !"rasterization_rate_map_data", !"air.arg_name", !"rrm"}
!12 = !{i32 2, !"air.thread_position_in_grid", !"air.arg_type_name", !"uint", !"air.arg_name", !"gid"}
!10 = !{ptr @rowGatherCompare, !2, !13}
!13 = !{!15, !16, !17, !18}
!15 = !{i32 0, !"air.texture", !"air.location_index", i32 0, i32 1, !"air.sample", !"air.arg_type_name", !"depth2d<float, sample>", !"air.arg_name", !"t"}
!16 = !{i32 1, !"air.sampler", !"air.location_index", i32 0, i32 1, !"air.arg_type_name", !"sampler", !"air.arg_name", !"s"}
!17 = !{i32 2, !"air.buffer", !"air.location_index", i32 0, i32 1, !"air.read_write", !"air.address_space", i32 1, !"air.arg_type_size", i32 16, !"air.arg_type_align_size", i32 16, !"air.arg_type_name", !"float4", !"air.arg_name", !"o"}
!18 = !{i32 3, !"air.thread_position_in_grid", !"air.arg_type_name", !"uint", !"air.arg_name", !"gid"}
!14 = !{ptr @rowReadDepth, !2, !19}
!19 = !{!40, !41, !42, !43, !44}
!40 = !{i32 0, !"air.texture", !"air.location_index", i32 0, i32 1, !"air.read", !"air.arg_type_name", !"depth2d<float, read>", !"air.arg_name", !"d"}
!41 = !{i32 1, !"air.texture", !"air.location_index", i32 1, i32 1, !"air.read", !"air.arg_type_name", !"depth2d_array<float, read>", !"air.arg_name", !"da"}
!42 = !{i32 2, !"air.texture", !"air.location_index", i32 2, i32 1, !"air.read", !"air.arg_type_name", !"depth2d_ms<float, read>", !"air.arg_name", !"dm"}
!43 = !{i32 3, !"air.buffer", !"air.location_index", i32 0, i32 1, !"air.read_write", !"air.address_space", i32 1, !"air.arg_type_size", i32 4, !"air.arg_type_align_size", i32 4, !"air.arg_type_name", !"float", !"air.arg_name", !"o"}
!44 = !{i32 4, !"air.thread_position_in_grid", !"air.arg_type_name", !"uint2", !"air.arg_name", !"gid"}
!20 = !{ptr @rowEmptyAsm, !2, !3}
!21 = !{ptr @rowMemset, !2, !3}
!22 = !{ptr @rowHelperBuffer, !2, !23}
!23 = !{!4, !24, !12}
!24 = !{i32 1, !"air.buffer", !"air.location_index", i32 1, i32 1, !"air.read", !"air.address_space", i32 1, !"air.arg_type_size", i32 4, !"air.arg_type_align_size", i32 4, !"air.arg_type_name", !"float", !"air.arg_name", !"b"}
!25 = !{ptr @rowTextureArray, !2, !26}
!26 = !{!27, !28, !12}
!27 = !{i32 0, !"air.texture", !"air.location_index", i32 0, i32 4, !"air.read", !"air.arg_type_name", !"array<texture2d<float, read>, 4>", !"air.arg_name", !"ts"}
!28 = !{i32 1, !"air.buffer", !"air.location_index", i32 0, i32 1, !"air.read_write", !"air.address_space", i32 1, !"air.arg_type_size", i32 16, !"air.arg_type_align_size", i32 16, !"air.arg_type_name", !"float4", !"air.arg_name", !"o"}
!30 = !{ptr @rowBranchSample, !31, !32}
!31 = !{!33}
!33 = !{!"air.render_target", i32 0, i32 0, !"air.arg_type_name", !"float4"}
!32 = !{!34, !35, !36, !37}
!34 = !{i32 0, !"air.position", !"air.center", !"air.no_perspective", !"air.arg_type_name", !"float4", !"air.arg_name", !"pos"}
!35 = !{i32 1, !"air.fragment_input", !"generated(2uvDv2_f)", !"air.center", !"air.perspective", !"air.arg_type_name", !"float2", !"air.arg_name", !"uv"}
!36 = !{i32 2, !"air.texture", !"air.location_index", i32 0, i32 1, !"air.sample", !"air.arg_type_name", !"texture2d<float, sample>", !"air.arg_name", !"t"}
!37 = !{i32 3, !"air.sampler", !"air.location_index", i32 0, i32 1, !"air.arg_type_name", !"sampler", !"air.arg_name", !"s"}
!50 = !{ptr @rowConstexprSampler, !2, !51}
!51 = !{!52, !28, !12}
!52 = !{i32 0, !"air.texture", !"air.location_index", i32 0, i32 1, !"air.sample", !"air.arg_type_name", !"texture2d<float, sample>", !"air.arg_name", !"t"}
!53 = !{ptr @rowEeveeBits, !2, !54}
!54 = !{!55, !56, !12}
!55 = !{i32 0, !"air.texture", !"air.location_index", i32 0, i32 1, !"air.read_write", !"air.arg_type_name", !"texture2d<uint, read_write>", !"air.arg_name", !"t"}
!56 = !{i32 1, !"air.buffer", !"air.location_index", i32 0, i32 1, !"air.read_write", !"air.address_space", i32 1, !"air.arg_type_size", i32 4, !"air.arg_type_align_size", i32 4, !"air.arg_type_name", !"uint", !"air.arg_name", !"o"}
!57 = !{ptr @rowIntOps, !2, !3}
!58 = !{ptr @rowQuadCount, !2, !59}
!59 = !{!4, !9, !60}
!60 = !{i32 2, !"air.quadgroups_per_threadgroup", !"air.arg_type_name", !"uint", !"air.arg_name", !"nq"}
!61 = !{ptr @rowSimdRotate, !2, !3}
!62 = !{ptr @rowPack, !2, !63}
!63 = !{!64, !65, !12}
!64 = !{i32 0, !"air.buffer", !"air.location_index", i32 0, i32 1, !"air.read_write", !"air.address_space", i32 1, !"air.arg_type_size", i32 4, !"air.arg_type_align_size", i32 4, !"air.arg_type_name", !"uint", !"air.arg_name", !"w"}
!65 = !{i32 1, !"air.buffer", !"air.location_index", i32 1, i32 1, !"air.read_write", !"air.address_space", i32 1, !"air.arg_type_size", i32 4, !"air.arg_type_align_size", i32 4, !"air.arg_type_name", !"float", !"air.arg_name", !"o"}
!66 = !{ptr @rowBf16, !2, !67}
!67 = !{!4, !68, !12}
!68 = !{i32 1, !"air.buffer", !"air.location_index", i32 1, i32 1, !"air.read_write", !"air.address_space", i32 1, !"air.arg_type_size", i32 4, !"air.arg_type_align_size", i32 4, !"air.arg_type_name", !"uint", !"air.arg_name", !"o"}
!69 = !{ptr @rowAsyncCopy, !2, !70}
!70 = !{!4, !24, !12}
!71 = !{ptr @rowStructVec, !2, !72}
!72 = !{!4, !75, !12}
!75 = !{i32 1, !"air.buffer", !"air.location_index", i32 1, i32 1, !"air.read", !"air.address_space", i32 1, !"air.arg_type_size", i32 32, !"air.arg_type_align_size", i32 4, !"air.arg_type_name", !"ScalarArr", !"air.arg_name", !"b"}
!73 = !{ptr @rowTgScalar, !2, !3}
!74 = !{ptr @rowTgAtomicNoIndex, !2, !76}
!76 = !{!77, !9}
!77 = !{i32 0, !"air.buffer", !"air.location_index", i32 0, i32 1, !"air.read_write", !"air.address_space", i32 1, !"air.arg_type_size", i32 4, !"air.arg_type_align_size", i32 4, !"air.arg_type_name", !"uint", !"air.arg_name", !"o"}
