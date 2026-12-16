; ModuleID = 'k1-results/vissum-20261215/ronda59/handle/5598aeef4cc9501f380ab7d6757db3756408ccc7a3a54e72b788d6ec50c38ac0-main0.air'
source_filename = "main0"
target datalayout = "e-p:64:64:64-i1:8:8-i8:8:8-i16:16:16-i32:32:32-i64:64:64-f32:32:32-f64:64:64-v16:16:16-v24:32:32-v32:32:32-v48:64:64-v64:64:64-v96:128:128-v128:128:128-v192:256:256-v256:256:256-v512:512:512-v1024:1024:1024-n8:16:32"
target triple = "air64-apple-macosx10.13.0"

%struct.ANGLE_FragmentOut = type { <4 x float>, i32, [12 x i8] }
%struct.ANGLE_FragmentIn = type { <4 x float> }
%"struct.metal::texture2d" = type { ptr addrspace(1) }
%"struct.metal::sampler" = type { ptr addrspace(2) }
%struct.ANGLE_TextureEnvs = type { %struct.ANGLE_TextureEnv }
%struct.ANGLE_TextureEnv = type { ptr, ptr }
%struct.ANGLEUniformBlock = type { <2 x i32>, <2 x float>, i32, i32, i32, i32, <4 x i32>, i32, i32, <2 x i32> }
%struct.ANGLE_UserUniforms = type { <2 x float>, %"struct.metal::matrix.0", <4 x float> }
%"struct.metal::matrix.0" = type { [3 x <3 x float>] }

@__metal_implicit_fc_pred_0 = internal addrspace(2) global i8 0, align 1
@llvm.global_ctors = appending global [1 x { i32, ptr, ptr }] [{ i32, ptr, ptr } { i32 65535, ptr @_GLOBAL__sub_I_.angle.Uw7guB.metal, ptr null }]
@_ZL27ANGLEEmulateAlphaToCoverage = internal unnamed_addr addrspace(2) global i8 undef, align 1
@_Z27ANGLEEmulateAlphaToCoverage.MTL_FC_INIT_5_b = internal unnamed_addr addrspace(2) externally_initialized constant i8 undef, align 1
@_ZL26ANGLEMultisampledRendering = internal unnamed_addr addrspace(2) global i8 undef, align 1
@_Z26ANGLEMultisampledRendering.MTL_FC_INIT_3_b = internal unnamed_addr addrspace(2) externally_initialized constant i8 undef, align 1
@llvm.compiler.used = appending global [1 x ptr] [ptr addrspacecast (ptr addrspace(2) @__metal_implicit_fc_pred_0 to ptr)], section "llvm.metadata"

; Function Attrs: norecurse nounwind
define internal void @_GLOBAL__sub_I_.angle.Uw7guB.metal() #0 section "air.static_init" {
  %1 = load i8, ptr addrspace(2) @_Z26ANGLEMultisampledRendering.MTL_FC_INIT_3_b, align 1, !tbaa !24, !range !28
  store i8 %1, ptr addrspace(2) @_ZL26ANGLEMultisampledRendering, align 1, !tbaa !24
  %2 = load i8, ptr addrspace(2) @_Z27ANGLEEmulateAlphaToCoverage.MTL_FC_INIT_5_b, align 1, !tbaa !24, !range !28
  store i8 %2, ptr addrspace(2) @_ZL27ANGLEEmulateAlphaToCoverage, align 1, !tbaa !24
  store i8 %1, ptr addrspace(2) @__metal_implicit_fc_pred_0, align 1
  ret void
}

; Function Attrs: convergent nounwind
define <{ <4 x float>, i32 }> @main0(<4 x float> %0, ptr addrspace(2) nocapture readonly dereferenceable(80) %1, ptr addrspace(2) nocapture readonly dereferenceable(64) %2, ptr addrspace(1) %3, ptr addrspace(2) %4, <4 x float> %5) local_unnamed_addr #1 {
  %7 = alloca %struct.ANGLE_FragmentOut, align 16
  %8 = alloca %struct.ANGLE_FragmentIn, align 16
  %9 = alloca %"struct.metal::texture2d", align 8
  %10 = alloca %"struct.metal::sampler", align 8
  %11 = alloca %struct.ANGLE_FragmentIn, align 16
  %12 = alloca %struct.ANGLE_TextureEnvs, align 8
  %13 = getelementptr inbounds %struct.ANGLE_FragmentIn, ptr %8, i64 0, i32 0
  store <4 x float> %0, ptr %13, align 16, !tbaa !29
  %14 = getelementptr inbounds %"struct.metal::texture2d", ptr %9, i64 0, i32 0
  store ptr addrspace(1) %3, ptr %14, align 8
  %15 = getelementptr inbounds %"struct.metal::sampler", ptr %10, i64 0, i32 0
  store ptr addrspace(2) %4, ptr %15, align 8
  %16 = bitcast ptr %11 to ptr
  %17 = bitcast ptr %12 to ptr
  %18 = getelementptr inbounds %struct.ANGLE_TextureEnvs, ptr %12, i64 0, i32 0, i32 0
  store ptr %9, ptr %18, align 8, !tbaa !30
  %19 = getelementptr inbounds %struct.ANGLE_TextureEnvs, ptr %12, i64 0, i32 0, i32 1
  store ptr %10, ptr %19, align 8, !tbaa !34
  %20 = getelementptr inbounds %struct.ANGLE_FragmentIn, ptr %11, i64 0, i32 0
  %21 = getelementptr inbounds %struct.ANGLEUniformBlock, ptr addrspace(2) %2, i64 0, i32 2
  %22 = load i32, ptr addrspace(2) %21, align 16, !tbaa !35
  %23 = and i32 %22, 65535
  %24 = call fast float @air.convert.f.f32.u.i32(i32 %23) #2
  %25 = lshr i32 %22, 16
  %26 = call fast float @air.convert.f.f32.u.i32(i32 %25) #2
  %27 = insertelement <2 x float> undef, float %24, i32 0
  %28 = insertelement <2 x float> %27, float %26, i32 1
  %29 = fmul fast <2 x float> %28, splat (float 5.000000e-01)
  %30 = shufflevector <4 x float> %5, <4 x float> undef, <2 x i32> <i32 0, i32 1>
  %31 = fsub fast <2 x float> %30, %29
  %32 = getelementptr inbounds %struct.ANGLEUniformBlock, ptr addrspace(2) %2, i64 0, i32 3
  %33 = load i32, ptr addrspace(2) %32, align 4, !tbaa !38
  %34 = call fast <4 x float> @air.unpack.snorm4x8.v4f32(i32 %33) #2
  %35 = shufflevector <4 x float> %34, <4 x float> undef, <2 x i32> <i32 0, i32 1>
  %36 = fmul fast <2 x float> %31, %35
  %37 = fadd fast <2 x float> %36, %29
  %38 = shufflevector <2 x float> %37, <2 x float> undef, <4 x i32> <i32 0, i32 1, i32 poison, i32 poison>
  %39 = shufflevector <4 x float> %5, <4 x float> %38, <4 x i32> <i32 4, i32 5, i32 2, i32 3>
  store <4 x float> %39, ptr %20, align 16
  call fastcc void @_Z12ANGLE_0_mainR17ANGLE_FragmentOutR16ANGLE_FragmentInRU11MTLconstantK18ANGLE_UserUniformsR21ANGLE_NonConstGlobalsR17ANGLE_TextureEnvs(ptr nonnull dereferenceable(32) %7, ptr nonnull dereferenceable(16) %8, ptr addrspace(2) dereferenceable(80) %1, ptr nonnull dereferenceable(16) %11, ptr nonnull dereferenceable(16) %12) #4
  %40 = load i8, ptr addrspace(2) @_ZL26ANGLEMultisampledRendering, align 1, !tbaa !24, !range !28
  %41 = icmp eq i8 %40, 0
  br i1 %41, label %42, label %45

42:                                               ; preds = %6
  %43 = getelementptr inbounds %struct.ANGLE_FragmentOut, ptr %7, i64 0, i32 1
  %44 = load i32, ptr %43, align 16, !tbaa !39
  br label %97

45:                                               ; preds = %6
  %46 = getelementptr inbounds %struct.ANGLEUniformBlock, ptr addrspace(2) %2, i64 0, i32 8
  %47 = load i32, ptr addrspace(2) %46, align 4, !tbaa !41
  %48 = getelementptr inbounds %struct.ANGLE_FragmentOut, ptr %7, i64 0, i32 1
  store i32 %47, ptr %48, align 16, !tbaa !39
  %49 = load i8, ptr addrspace(2) @_ZL27ANGLEEmulateAlphaToCoverage, align 1, !tbaa !24, !range !28
  %50 = icmp eq i8 %49, 0
  br i1 %50, label %97, label %51

51:                                               ; preds = %45
  %52 = getelementptr inbounds %struct.ANGLEUniformBlock, ptr addrspace(2) %2, i64 0, i32 5
  %53 = load i32, ptr addrspace(2) %52, align 4, !tbaa !42
  %54 = and i32 %53, 2097152
  %55 = icmp eq i32 %54, 0
  br i1 %55, label %97, label %56

56:                                               ; preds = %51
  %57 = extractelement <4 x float> %5, i64 0
  %58 = call i32 @air.convert.s.i32.f.f32(float %57) #2
  %59 = extractelement <4 x float> %5, i64 1
  %60 = call i32 @air.convert.s.i32.f.f32(float %59) #2
  %61 = shl i32 %58, 1
  %62 = and i32 %60, 1
  %63 = sub nsw i32 %61, %62
  %64 = and i32 %63, 3
  %65 = getelementptr inbounds %struct.ANGLE_FragmentOut, ptr %7, i64 0, i32 0
  %66 = load <4 x float>, ptr %65, align 16
  %67 = extractelement <4 x float> %66, i64 3
  %68 = call fast float @air.fast_saturate.f32(float %67) #2
  %69 = fmul fast float %68, 5.100000e+02
  %70 = call i32 @air.convert.s.i32.f.f32(float %69) #2
  %71 = tail call i32 @air.get_num_samples.i32() #2
  switch i32 %71, label %94 [
    i32 2, label %72
    i32 4, label %79
    i32 8, label %86
  ]

72:                                               ; preds = %56
  %73 = shl nuw nsw i32 %64, 6
  %74 = add nsw i32 %70, 225
  %75 = sub i32 %74, %73
  %76 = ashr i32 %75, 8
  %77 = mul nsw i32 %76, 3
  %78 = ashr i32 %77, 1
  br label %94

79:                                               ; preds = %56
  %80 = shl nuw nsw i32 %64, 5
  %81 = add nsw i32 %70, 113
  %82 = sub i32 %81, %80
  %83 = lshr i32 %82, 5
  %84 = and i32 %83, 28
  %85 = lshr i32 1030416, %84
  br label %94

86:                                               ; preds = %56
  %87 = shl nuw nsw i32 %64, 4
  %88 = add nsw i32 %70, 57
  %89 = sub i32 %88, %87
  %90 = lshr i32 %89, 6
  %91 = and i32 %90, 31
  %92 = shl i32 -1, %91
  %93 = xor i32 %92, -1
  br label %94

94:                                               ; preds = %86, %79, %72, %56
  %95 = phi i32 [ %70, %56 ], [ %93, %86 ], [ %85, %79 ], [ %78, %72 ]
  %96 = and i32 %95, %47
  store i32 %96, ptr %48, align 16, !tbaa !39
  br label %97

97:                                               ; preds = %94, %51, %45, %42
  %98 = phi i32 [ %44, %42 ], [ %96, %94 ], [ %47, %51 ], [ %47, %45 ]
  %99 = getelementptr inbounds %struct.ANGLE_FragmentOut, ptr %7, i64 0, i32 0
  %100 = load <4 x float>, ptr %99, align 16, !tbaa !29
  %101 = insertvalue <{ <4 x float>, i32 }> undef, <4 x float> %100, 0
  %102 = insertvalue <{ <4 x float>, i32 }> %101, i32 %98, 1
  ret <{ <4 x float>, i32 }> %102
}

; Function Attrs: nounwind memory(none)
declare i32 @air.get_num_samples.i32() local_unnamed_addr #2

; Function Attrs: nounwind memory(none)
declare i32 @air.convert.s.i32.f.f32(float) local_unnamed_addr #2

; Function Attrs: nounwind memory(none)
declare float @air.fast_saturate.f32(float) local_unnamed_addr #2

; Function Attrs: convergent nounwind
define internal fastcc void @_Z12ANGLE_0_mainR17ANGLE_FragmentOutR16ANGLE_FragmentInRU11MTLconstantK18ANGLE_UserUniformsR21ANGLE_NonConstGlobalsR17ANGLE_TextureEnvs(ptr nocapture dereferenceable(32) %0, ptr nocapture readonly dereferenceable(16) %1, ptr addrspace(2) nocapture readonly dereferenceable(80) %2, ptr nocapture readonly dereferenceable(16) %3, ptr nocapture readonly dereferenceable(16) %4) unnamed_addr #1 {
  %6 = getelementptr inbounds %struct.ANGLE_UserUniforms, ptr addrspace(2) %2, i64 0, i32 0
  %7 = load <2 x float>, ptr addrspace(2) %6, align 16
  %8 = extractelement <2 x float> %7, i64 1
  %9 = getelementptr inbounds %struct.ANGLE_FragmentIn, ptr %3, i64 0, i32 0
  %10 = load <4 x float>, ptr %9, align 16
  %11 = extractelement <4 x float> %10, i64 1
  %12 = fmul fast float %11, %8
  %13 = extractelement <2 x float> %7, i64 0
  %14 = fadd fast float %12, %13
  %15 = extractelement <4 x float> %10, i64 0
  %16 = insertelement <4 x float> undef, float %15, i32 0
  %17 = insertelement <4 x float> %16, float %14, i32 1
  %18 = shufflevector <4 x float> %17, <4 x float> %10, <4 x i32> <i32 0, i32 1, i32 6, i32 7>
  %19 = getelementptr inbounds %struct.ANGLE_FragmentIn, ptr %1, i64 0, i32 0
  %20 = load <4 x float>, ptr %19, align 16, !tbaa !29
  %21 = shufflevector <4 x float> %17, <4 x float> undef, <2 x i32> <i32 0, i32 1>
  %22 = getelementptr inbounds %struct.ANGLE_UserUniforms, ptr addrspace(2) %2, i64 0, i32 2
  %23 = load <4 x float>, ptr addrspace(2) %22, align 16
  %24 = fsub fast <4 x float> %23, %18
  %25 = shufflevector <4 x float> %24, <4 x float> undef, <2 x i32> <i32 0, i32 1>
  %26 = shufflevector <4 x float> %23, <4 x float> undef, <2 x i32> <i32 2, i32 3>
  %27 = fsub fast <2 x float> %21, %26
  %28 = tail call fast <2 x float> @air.fast_fmax.v2f32(<2 x float> %25, <2 x float> %27) #2
  %29 = getelementptr inbounds %struct.ANGLE_UserUniforms, ptr addrspace(2) %2, i64 0, i32 1, i32 0, i64 0
  %30 = load <3 x float>, ptr addrspace(2) %29, align 16
  %31 = getelementptr inbounds %struct.ANGLE_UserUniforms, ptr addrspace(2) %2, i64 0, i32 1, i32 0, i64 1
  %32 = load <3 x float>, ptr addrspace(2) %31, align 16
  %33 = getelementptr inbounds %struct.ANGLE_UserUniforms, ptr addrspace(2) %2, i64 0, i32 1, i32 0, i64 2
  %34 = load <3 x float>, ptr addrspace(2) %33, align 16
  %35 = shufflevector <3 x float> %30, <3 x float> undef, <2 x i32> <i32 0, i32 1>
  %36 = shufflevector <3 x float> %32, <3 x float> undef, <2 x i32> <i32 0, i32 1>
  %37 = shufflevector <3 x float> %34, <3 x float> undef, <2 x i32> <i32 0, i32 1>
  %38 = shufflevector <2 x float> %28, <2 x float> undef, <2 x i32> zeroinitializer
  %39 = fmul fast <2 x float> %35, %38
  %40 = fmul fast <2 x float> %36, splat (float 5.000000e-01)
  %41 = fadd fast <2 x float> %40, %39
  %42 = fadd fast <2 x float> %41, %37
  %43 = getelementptr inbounds %struct.ANGLE_TextureEnvs, ptr %4, i64 0, i32 0, i32 0
  %44 = load ptr, ptr %43, align 8, !tbaa !30
  %45 = getelementptr inbounds %struct.ANGLE_TextureEnvs, ptr %4, i64 0, i32 0, i32 1
  %46 = load ptr, ptr %45, align 8, !tbaa !34
  %47 = getelementptr inbounds %"struct.metal::sampler", ptr %46, i64 0, i32 0
  %48 = load ptr addrspace(2), ptr %47, align 8
  %49 = getelementptr inbounds %"struct.metal::texture2d", ptr %44, i64 0, i32 0
  %50 = load ptr addrspace(1), ptr %49, align 8, !tbaa !43
  %51 = tail call fast <4 x float> @air.sample_texture_2d.v4f32(ptr addrspace(1) nocapture readonly %50, ptr addrspace(2) nocapture readonly %48, <2 x float> %42, i1 true, <2 x i32> zeroinitializer, i1 false, float -5.000000e-01, i32 0) #3
  %52 = extractelement <4 x float> %51, i64 0
  %53 = shufflevector <2 x float> %28, <2 x float> undef, <2 x i32> <i32 1, i32 1>
  %54 = fmul fast <2 x float> %35, %53
  %55 = fadd fast <2 x float> %40, %54
  %56 = fadd fast <2 x float> %55, %37
  %57 = tail call fast <4 x float> @air.sample_texture_2d.v4f32(ptr addrspace(1) nocapture readonly %50, ptr addrspace(2) nocapture readonly %48, <2 x float> %56, i1 true, <2 x i32> zeroinitializer, i1 false, float -5.000000e-01, i32 0) #3
  %58 = extractelement <4 x float> %57, i64 0
  %59 = fmul fast float %58, %52
  %60 = insertelement <4 x float> undef, float %59, i32 0
  %61 = shufflevector <4 x float> %60, <4 x float> undef, <4 x i32> zeroinitializer
  %62 = fmul fast <4 x float> %61, %20
  %63 = getelementptr inbounds %struct.ANGLE_FragmentOut, ptr %0, i64 0, i32 0
  store <4 x float> %62, ptr %63, align 16, !tbaa !29
  ret void
}

; Function Attrs: convergent nounwind memory(argmem: read)
declare <4 x float> @air.sample_texture_2d.v4f32(ptr addrspace(1) nocapture readonly, ptr addrspace(2) nocapture readonly, <2 x float>, i1, <2 x i32>, i1, float, i32) local_unnamed_addr #3

; Function Attrs: nounwind memory(none)
declare <2 x float> @air.fast_fmax.v2f32(<2 x float>, <2 x float>) local_unnamed_addr #2

; Function Attrs: nounwind memory(none)
declare <4 x float> @air.unpack.snorm4x8.v4f32(i32) local_unnamed_addr #2

; Function Attrs: nounwind memory(none)
declare float @air.convert.f.f32.u.i32(i32) local_unnamed_addr #2

attributes #0 = { norecurse nounwind "correctly-rounded-divide-sqrt-fp-math"="false" "disable-tail-calls"="false" "frame-pointer"="all" "less-precise-fpmad"="false" "no-infs-fp-math"="true" "no-jump-tables"="false" "no-nans-fp-math"="true" "no-signed-zeros-fp-math"="true" "no-trapping-math"="true" "stack-protector-buffer-size"="8" "unsafe-fp-math"="true" "use-soft-float"="false" }
attributes #1 = { convergent nounwind "correctly-rounded-divide-sqrt-fp-math"="false" "disable-tail-calls"="false" "frame-pointer"="all" "less-precise-fpmad"="false" "no-infs-fp-math"="true" "no-jump-tables"="false" "no-nans-fp-math"="true" "no-signed-zeros-fp-math"="true" "no-trapping-math"="true" "stack-protector-buffer-size"="8" "unsafe-fp-math"="true" "use-soft-float"="false" }
attributes #2 = { nounwind memory(none) }
attributes #3 = { convergent nounwind memory(argmem: read) }
attributes #4 = { convergent }

!llvm.module.flags = !{!0, !1}
!llvm.ident = !{!2}
!air.version = !{!3}
!air.language_version = !{!4}
!air.compile_options = !{!5, !6, !7}
!air.fragment = !{!8}
!air.function_constants = !{!22, !23}

!0 = !{i32 2, !"SDK Version", [2 x i32] [i32 13, i32 1]}
!1 = !{i32 1, !"wchar_size", i32 4}
!2 = !{!"Apple metal version 31001.667 (metalfe-31001.667.2)"}
!3 = !{i32 2, i32 0, i32 0}
!4 = !{!"Metal", i32 2, i32 0, i32 0}
!5 = !{!"air.compile.denorms_disable"}
!6 = !{!"air.compile.fast_math_enable"}
!7 = !{!"air.compile.framebuffer_fetch_disable"}
!8 = !{ptr @main0, !9, !13}
!9 = !{!10, !11}
!10 = !{!"air.render_target", i32 0, i32 0, !"air.arg_type_name", !"float4", !"air.arg_name", !"_usk_FragColor"}
!11 = !{!"air.function_constant", !12, !"air.sample_mask", !"air.arg_type_name", !"uint", !"air.arg_name", !"ANGLE_metal_SampleMask"}
!12 = !{ptr addrspace(2) @__metal_implicit_fc_pred_0, !"bool", !"ANGLEMultisampledRendering"}
!13 = !{!14, !15, !17, !19, !20, !21}
!14 = !{i32 0, !"air.fragment_input", !"generated(11_uvcolor_S0Dv4_f)", !"air.center", !"air.no_perspective", !"air.arg_type_name", !"float4", !"air.arg_name", !"_uvcolor_S0"}
!15 = !{i32 1, !"air.buffer", !"air.buffer_size", i32 80, !"air.location_index", i32 19, i32 1, !"air.read", !"air.struct_type_info", !16, !"air.arg_type_size", i32 80, !"air.arg_type_align_size", i32 16, !"air.arg_type_name", !"ANGLE_UserUniforms", !"air.arg_name", !"ANGLE_userUniforms"}
!16 = !{i32 0, i32 8, i32 0, !"float2", !"_uu_skRTFlip", i32 16, i32 48, i32 0, !"float3x3", !"_uumatrix_S1_c0_c0_c0", i32 64, i32 16, i32 0, !"float4", !"_uurect_S1_c0_c0"}
!17 = !{i32 2, !"air.buffer", !"air.buffer_size", i32 64, !"air.location_index", i32 17, i32 1, !"air.read", !"air.struct_type_info", !18, !"air.arg_type_size", i32 64, !"air.arg_type_align_size", i32 16, !"air.arg_type_name", !"ANGLEUniformBlock", !"air.arg_name", !"ANGLE_angleUniforms"}
!18 = !{i32 0, i32 8, i32 0, !"uint2", !"ANGLE_acbBufferOffsets", i32 8, i32 8, i32 0, !"float2", !"ANGLE_depthRange", i32 16, i32 4, i32 0, !"uint", !"ANGLE_renderArea", i32 20, i32 4, i32 0, !"uint", !"ANGLE_flipXY", i32 24, i32 4, i32 0, !"uint", !"ANGLE_dither", i32 28, i32 4, i32 0, !"uint", !"ANGLE_misc", i32 32, i32 16, i32 0, !"int4", !"ANGLE_xfbBufferOffsets", i32 48, i32 4, i32 0, !"int", !"ANGLE_xfbVerticesPerInstance", i32 52, i32 4, i32 0, !"uint", !"ANGLE_coverageMask", i32 56, i32 8, i32 0, !"uint2", !"ANGLE_unused"}
!19 = !{i32 3, !"air.texture", !"air.location_index", i32 0, i32 1, !"air.sample", !"air.arg_type_name", !"texture2d<float, sample>", !"air.arg_name", !"ANGLE_55_uTextureSampler_0_S1_texture"}
!20 = !{i32 4, !"air.sampler", !"air.location_index", i32 0, i32 1, !"air.arg_type_name", !"sampler", !"air.arg_name", !"ANGLE_56_uTextureSampler_0_S1_sampler"}
!21 = !{i32 5, !"air.position", !"air.center", !"air.no_perspective", !"air.arg_type_name", !"float4", !"air.arg_name", !"gl_FragCoord"}
!22 = !{ptr addrspace(2) @_Z26ANGLEMultisampledRendering.MTL_FC_INIT_3_b, !"bool", !"ANGLEMultisampledRendering", i32 3, i1 true}
!23 = !{ptr addrspace(2) @_Z27ANGLEEmulateAlphaToCoverage.MTL_FC_INIT_5_b, !"bool", !"ANGLEEmulateAlphaToCoverage", i32 5, i1 true}
!24 = !{!25, !25, i64 0}
!25 = !{!"bool", !26, i64 0}
!26 = !{!"omnipotent char", !27, i64 0}
!27 = !{!"Simple C++ TBAA"}
!28 = !{i8 0, i8 2}
!29 = !{!26, !26, i64 0}
!30 = !{!31, !33, i64 0}
!31 = !{!"_ZTS17ANGLE_TextureEnvs", !32, i64 0}
!32 = !{!"_ZTS16ANGLE_TextureEnvIN5metal9texture2dIfLNS0_6accessE0EvEEE", !33, i64 0, !33, i64 8}
!33 = !{!"any pointer", !26, i64 0}
!34 = !{!31, !33, i64 8}
!35 = !{!36, !37, i64 16}
!36 = !{!"_ZTS17ANGLEUniformBlock", !26, i64 0, !26, i64 8, !37, i64 16, !37, i64 20, !37, i64 24, !37, i64 28, !26, i64 32, !37, i64 48, !37, i64 52, !26, i64 56}
!37 = !{!"int", !26, i64 0}
!38 = !{!36, !37, i64 20}
!39 = !{!40, !37, i64 16}
!40 = !{!"_ZTS17ANGLE_FragmentOut", !26, i64 0, !37, i64 16}
!41 = !{!36, !37, i64 52}
!42 = !{!36, !37, i64 28}
!43 = !{!44, !45, i64 0}
!44 = !{!"_ZTSN5metal9texture2dIfLNS_6accessE0EvEE", !45, i64 0}
!45 = !{!"__metal_texture_2d_t", !26, i64 0}
