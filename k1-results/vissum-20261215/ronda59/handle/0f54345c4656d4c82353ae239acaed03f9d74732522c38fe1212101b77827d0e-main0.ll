; ModuleID = 'k1-results/vissum-20261215/ronda59/handle/0f54345c4656d4c82353ae239acaed03f9d74732522c38fe1212101b77827d0e-main0.air'
source_filename = "main0"
target datalayout = "e-p:64:64:64-i1:8:8-i8:8:8-i16:16:16-i32:32:32-i64:64:64-f32:32:32-f64:64:64-v16:16:16-v24:32:32-v32:32:32-v48:64:64-v64:64:64-v96:128:128-v128:128:128-v192:256:256-v256:256:256-v512:512:512-v1024:1024:1024-n8:16:32"
target triple = "air64-apple-macosx10.13.0"

%struct.ANGLE_FragmentOut = type { <4 x float>, i32, [12 x i8] }
%struct.ANGLE_FragmentIn = type { <2 x float> }
%"struct.metal::texture2d" = type { ptr addrspace(1) }
%"struct.metal::sampler" = type { ptr addrspace(2) }
%struct.ANGLE_TextureEnvs = type { %struct.ANGLE_TextureEnv }
%struct.ANGLE_TextureEnv = type { ptr, ptr }
%struct.ANGLEUniformBlock = type { <2 x i32>, <2 x float>, i32, i32, i32, i32, <4 x i32>, i32, i32, <2 x i32> }
%struct.ANGLE_UserUniforms = type <{ %"struct.metal::matrix.0", %"struct.metal::array", <2 x float>, [8 x i8] }>
%"struct.metal::matrix.0" = type { [3 x <3 x float>] }
%"struct.metal::array" = type { [14 x <4 x float>] }

@__metal_implicit_fc_pred_0 = internal addrspace(2) global i8 0, align 1
@llvm.global_ctors = appending global [1 x { i32, ptr, ptr }] [{ i32, ptr, ptr } { i32 65535, ptr @_GLOBAL__sub_I_.angle.lIMTuT.metal, ptr null }]
@_ZL27ANGLEEmulateAlphaToCoverage = internal unnamed_addr addrspace(2) global i8 undef, align 1
@_Z27ANGLEEmulateAlphaToCoverage.MTL_FC_INIT_5_b = internal unnamed_addr addrspace(2) externally_initialized constant i8 undef, align 1
@_ZL26ANGLEMultisampledRendering = internal unnamed_addr addrspace(2) global i8 undef, align 1
@_Z26ANGLEMultisampledRendering.MTL_FC_INIT_3_b = internal unnamed_addr addrspace(2) externally_initialized constant i8 undef, align 1
@llvm.compiler.used = appending global [1 x ptr] [ptr addrspacecast (ptr addrspace(2) @__metal_implicit_fc_pred_0 to ptr)], section "llvm.metadata"

; Function Attrs: norecurse nounwind
define internal void @_GLOBAL__sub_I_.angle.lIMTuT.metal() #0 section "air.static_init" {
  %1 = load i8, ptr addrspace(2) @_Z26ANGLEMultisampledRendering.MTL_FC_INIT_3_b, align 1, !tbaa !25, !range !29
  store i8 %1, ptr addrspace(2) @_ZL26ANGLEMultisampledRendering, align 1, !tbaa !25
  %2 = load i8, ptr addrspace(2) @_Z27ANGLEEmulateAlphaToCoverage.MTL_FC_INIT_5_b, align 1, !tbaa !25, !range !29
  store i8 %2, ptr addrspace(2) @_ZL27ANGLEEmulateAlphaToCoverage, align 1, !tbaa !25
  store i8 %1, ptr addrspace(2) @__metal_implicit_fc_pred_0, align 1
  ret void
}

; Function Attrs: convergent nounwind
define <{ <4 x float>, i32 }> @main0(<2 x float> %0, ptr addrspace(2) nocapture readonly dereferenceable(288) %1, ptr addrspace(2) nocapture readonly dereferenceable(64) %2, ptr addrspace(1) %3, ptr addrspace(2) %4, <4 x float> %5) local_unnamed_addr #1 {
  %7 = alloca %struct.ANGLE_FragmentOut, align 16
  %8 = alloca %struct.ANGLE_FragmentIn, align 8
  %9 = alloca %"struct.metal::texture2d", align 8
  %10 = alloca %"struct.metal::sampler", align 8
  %11 = alloca %struct.ANGLE_TextureEnvs, align 8
  %12 = getelementptr inbounds %struct.ANGLE_FragmentIn, ptr %8, i64 0, i32 0
  store <2 x float> %0, ptr %12, align 8, !tbaa !30
  %13 = getelementptr inbounds %"struct.metal::texture2d", ptr %9, i64 0, i32 0
  store ptr addrspace(1) %3, ptr %13, align 8
  %14 = getelementptr inbounds %"struct.metal::sampler", ptr %10, i64 0, i32 0
  store ptr addrspace(2) %4, ptr %14, align 8
  %15 = bitcast ptr %11 to ptr
  %16 = getelementptr inbounds %struct.ANGLE_TextureEnvs, ptr %11, i64 0, i32 0, i32 0
  store ptr %9, ptr %16, align 8, !tbaa !31
  %17 = getelementptr inbounds %struct.ANGLE_TextureEnvs, ptr %11, i64 0, i32 0, i32 1
  store ptr %10, ptr %17, align 8, !tbaa !35
  call fastcc void @_Z12ANGLE_0_mainR17ANGLE_FragmentOutR16ANGLE_FragmentInRU11MTLconstantK18ANGLE_UserUniformsR17ANGLE_TextureEnvs(ptr nonnull dereferenceable(32) %7, ptr nonnull dereferenceable(8) %8, ptr addrspace(2) dereferenceable(288) %1, ptr nonnull dereferenceable(16) %11) #4
  %18 = load i8, ptr addrspace(2) @_ZL26ANGLEMultisampledRendering, align 1, !tbaa !25, !range !29
  %19 = icmp eq i8 %18, 0
  br i1 %19, label %20, label %23

20:                                               ; preds = %6
  %21 = getelementptr inbounds %struct.ANGLE_FragmentOut, ptr %7, i64 0, i32 1
  %22 = load i32, ptr %21, align 16, !tbaa !36
  br label %75

23:                                               ; preds = %6
  %24 = getelementptr inbounds %struct.ANGLEUniformBlock, ptr addrspace(2) %2, i64 0, i32 8
  %25 = load i32, ptr addrspace(2) %24, align 4, !tbaa !39
  %26 = getelementptr inbounds %struct.ANGLE_FragmentOut, ptr %7, i64 0, i32 1
  store i32 %25, ptr %26, align 16, !tbaa !36
  %27 = load i8, ptr addrspace(2) @_ZL27ANGLEEmulateAlphaToCoverage, align 1, !tbaa !25, !range !29
  %28 = icmp eq i8 %27, 0
  br i1 %28, label %75, label %29

29:                                               ; preds = %23
  %30 = getelementptr inbounds %struct.ANGLEUniformBlock, ptr addrspace(2) %2, i64 0, i32 5
  %31 = load i32, ptr addrspace(2) %30, align 4, !tbaa !41
  %32 = and i32 %31, 2097152
  %33 = icmp eq i32 %32, 0
  br i1 %33, label %75, label %34

34:                                               ; preds = %29
  %35 = extractelement <4 x float> %5, i64 0
  %36 = call i32 @air.convert.s.i32.f.f32(float %35) #2
  %37 = extractelement <4 x float> %5, i64 1
  %38 = call i32 @air.convert.s.i32.f.f32(float %37) #2
  %39 = shl i32 %36, 1
  %40 = and i32 %38, 1
  %41 = sub nsw i32 %39, %40
  %42 = and i32 %41, 3
  %43 = getelementptr inbounds %struct.ANGLE_FragmentOut, ptr %7, i64 0, i32 0
  %44 = load <4 x float>, ptr %43, align 16
  %45 = extractelement <4 x float> %44, i64 3
  %46 = call fast float @air.fast_saturate.f32(float %45) #2
  %47 = fmul fast float %46, 5.100000e+02
  %48 = call i32 @air.convert.s.i32.f.f32(float %47) #2
  %49 = tail call i32 @air.get_num_samples.i32() #2
  switch i32 %49, label %72 [
    i32 2, label %50
    i32 4, label %57
    i32 8, label %64
  ]

50:                                               ; preds = %34
  %51 = shl nuw nsw i32 %42, 6
  %52 = add nsw i32 %48, 225
  %53 = sub i32 %52, %51
  %54 = ashr i32 %53, 8
  %55 = mul nsw i32 %54, 3
  %56 = ashr i32 %55, 1
  br label %72

57:                                               ; preds = %34
  %58 = shl nuw nsw i32 %42, 5
  %59 = add nsw i32 %48, 113
  %60 = sub i32 %59, %58
  %61 = lshr i32 %60, 5
  %62 = and i32 %61, 28
  %63 = lshr i32 1030416, %62
  br label %72

64:                                               ; preds = %34
  %65 = shl nuw nsw i32 %42, 4
  %66 = add nsw i32 %48, 57
  %67 = sub i32 %66, %65
  %68 = lshr i32 %67, 6
  %69 = and i32 %68, 31
  %70 = shl i32 -1, %69
  %71 = xor i32 %70, -1
  br label %72

72:                                               ; preds = %64, %57, %50, %34
  %73 = phi i32 [ %48, %34 ], [ %71, %64 ], [ %63, %57 ], [ %56, %50 ]
  %74 = and i32 %73, %25
  store i32 %74, ptr %26, align 16, !tbaa !36
  br label %75

75:                                               ; preds = %72, %29, %23, %20
  %76 = phi i32 [ %22, %20 ], [ %74, %72 ], [ %25, %29 ], [ %25, %23 ]
  %77 = getelementptr inbounds %struct.ANGLE_FragmentOut, ptr %7, i64 0, i32 0
  %78 = load <4 x float>, ptr %77, align 16, !tbaa !30
  %79 = insertvalue <{ <4 x float>, i32 }> undef, <4 x float> %78, 0
  %80 = insertvalue <{ <4 x float>, i32 }> %79, i32 %76, 1
  ret <{ <4 x float>, i32 }> %80
}

; Function Attrs: nounwind memory(none)
declare i32 @air.get_num_samples.i32() local_unnamed_addr #2

; Function Attrs: nounwind memory(none)
declare i32 @air.convert.s.i32.f.f32(float) local_unnamed_addr #2

; Function Attrs: nounwind memory(none)
declare float @air.fast_saturate.f32(float) local_unnamed_addr #2

; Function Attrs: convergent nounwind
define internal fastcc void @_Z12ANGLE_0_mainR17ANGLE_FragmentOutR16ANGLE_FragmentInRU11MTLconstantK18ANGLE_UserUniformsR17ANGLE_TextureEnvs(ptr nocapture dereferenceable(32) %0, ptr nocapture readonly dereferenceable(8) %1, ptr addrspace(2) nocapture readonly dereferenceable(288) %2, ptr nocapture readonly dereferenceable(16) %3) unnamed_addr #1 {
  %5 = getelementptr inbounds %struct.ANGLE_FragmentIn, ptr %1, i64 0, i32 0
  %6 = load <2 x float>, ptr %5, align 8, !tbaa !30
  %7 = getelementptr inbounds %struct.ANGLE_UserUniforms, ptr addrspace(2) %2, i64 0, i32 0, i32 0, i64 0
  %8 = load <3 x float>, ptr addrspace(2) %7, align 16
  %9 = getelementptr inbounds %struct.ANGLE_UserUniforms, ptr addrspace(2) %2, i64 0, i32 0, i32 0, i64 1
  %10 = load <3 x float>, ptr addrspace(2) %9, align 16
  %11 = getelementptr inbounds %struct.ANGLE_UserUniforms, ptr addrspace(2) %2, i64 0, i32 0, i32 0, i64 2
  %12 = load <3 x float>, ptr addrspace(2) %11, align 16
  %13 = shufflevector <3 x float> %8, <3 x float> undef, <2 x i32> <i32 0, i32 1>
  %14 = shufflevector <3 x float> %10, <3 x float> undef, <2 x i32> <i32 0, i32 1>
  %15 = shufflevector <3 x float> %12, <3 x float> undef, <2 x i32> <i32 0, i32 1>
  %16 = getelementptr inbounds %struct.ANGLE_UserUniforms, ptr addrspace(2) %2, i64 0, i32 2
  %17 = load <2 x float>, ptr addrspace(2) %16, align 16, !tbaa !30
  %18 = getelementptr inbounds %struct.ANGLE_TextureEnvs, ptr %3, i64 0, i32 0, i32 0
  %19 = load ptr, ptr %18, align 8, !tbaa !31
  %20 = getelementptr inbounds %struct.ANGLE_TextureEnvs, ptr %3, i64 0, i32 0, i32 1
  %21 = load ptr, ptr %20, align 8, !tbaa !35
  %22 = getelementptr inbounds %"struct.metal::sampler", ptr %21, i64 0, i32 0
  %23 = load ptr addrspace(2), ptr %22, align 8
  %24 = getelementptr inbounds %"struct.metal::texture2d", ptr %19, i64 0, i32 0
  %25 = load ptr addrspace(1), ptr %24, align 8, !tbaa !42
  br label %26

26:                                               ; preds = %26, %4
  %27 = phi <4 x float> [ zeroinitializer, %4 ], [ %67, %26 ]
  %28 = phi i32 [ 0, %4 ], [ %68, %26 ]
  %29 = zext i32 %28 to i64
  %30 = getelementptr inbounds %struct.ANGLE_UserUniforms, ptr addrspace(2) %2, i64 0, i32 1, i32 0, i64 %29
  %31 = load <4 x float>, ptr addrspace(2) %30, align 16, !tbaa !30
  %32 = shufflevector <4 x float> %31, <4 x float> undef, <2 x i32> zeroinitializer
  %33 = fmul fast <2 x float> %32, %17
  %34 = fadd fast <2 x float> %33, %6
  %35 = shufflevector <2 x float> %34, <2 x float> undef, <3 x i32> <i32 0, i32 1, i32 poison>
  %36 = insertelement <3 x float> %35, float 1.000000e+00, i32 2
  %37 = shufflevector <3 x float> %36, <3 x float> undef, <2 x i32> zeroinitializer
  %38 = fmul fast <2 x float> %37, %13
  %39 = shufflevector <2 x float> %34, <2 x float> undef, <2 x i32> <i32 1, i32 1>
  %40 = fmul fast <2 x float> %39, %14
  %41 = fadd fast <2 x float> %38, %40
  %42 = shufflevector <3 x float> %36, <3 x float> undef, <2 x i32> <i32 2, i32 2>
  %43 = fmul fast <2 x float> %42, %15
  %44 = fadd fast <2 x float> %41, %43
  %45 = tail call fast <4 x float> @air.sample_texture_2d.v4f32(ptr addrspace(1) nocapture readonly %25, ptr addrspace(2) nocapture readonly %23, <2 x float> %44, i1 true, <2 x i32> zeroinitializer, i1 false, float -5.000000e-01, i32 0) #3
  %46 = shufflevector <4 x float> <float 0.000000e+00, float 0.000000e+00, float 0.000000e+00, float undef>, <4 x float> %45, <4 x i32> <i32 0, i32 1, i32 2, i32 4>
  %47 = shufflevector <4 x float> %31, <4 x float> undef, <4 x i32> <i32 1, i32 1, i32 1, i32 1>
  %48 = fmul fast <4 x float> %46, %47
  %49 = fadd fast <4 x float> %48, %27
  %50 = shufflevector <4 x float> %31, <4 x float> undef, <2 x i32> <i32 2, i32 2>
  %51 = fmul fast <2 x float> %50, %17
  %52 = fadd fast <2 x float> %51, %6
  %53 = shufflevector <2 x float> %52, <2 x float> undef, <3 x i32> <i32 0, i32 1, i32 poison>
  %54 = insertelement <3 x float> %53, float 1.000000e+00, i32 2
  %55 = shufflevector <3 x float> %54, <3 x float> undef, <2 x i32> zeroinitializer
  %56 = fmul fast <2 x float> %55, %13
  %57 = shufflevector <2 x float> %52, <2 x float> undef, <2 x i32> <i32 1, i32 1>
  %58 = fmul fast <2 x float> %57, %14
  %59 = fadd fast <2 x float> %56, %58
  %60 = shufflevector <3 x float> %54, <3 x float> undef, <2 x i32> <i32 2, i32 2>
  %61 = fmul fast <2 x float> %60, %15
  %62 = fadd fast <2 x float> %59, %61
  %63 = tail call fast <4 x float> @air.sample_texture_2d.v4f32(ptr addrspace(1) nocapture readonly %25, ptr addrspace(2) nocapture readonly %23, <2 x float> %62, i1 true, <2 x i32> zeroinitializer, i1 false, float -5.000000e-01, i32 0) #3
  %64 = shufflevector <4 x float> <float 0.000000e+00, float 0.000000e+00, float 0.000000e+00, float undef>, <4 x float> %63, <4 x i32> <i32 0, i32 1, i32 2, i32 4>
  %65 = shufflevector <4 x float> %31, <4 x float> undef, <4 x i32> <i32 3, i32 3, i32 3, i32 3>
  %66 = fmul fast <4 x float> %64, %65
  %67 = fadd fast <4 x float> %49, %66
  %68 = add nuw nsw i32 %28, 1
  %69 = icmp eq i32 %68, 4
  br i1 %69, label %70, label %26

70:                                               ; preds = %26
  %71 = getelementptr inbounds %struct.ANGLE_FragmentOut, ptr %0, i64 0, i32 0
  %72 = shufflevector <4 x float> <float undef, float 0.000000e+00, float 0.000000e+00, float 0.000000e+00>, <4 x float> %67, <4 x i32> <i32 7, i32 1, i32 2, i32 3>
  store <4 x float> %72, ptr %71, align 16, !tbaa !30
  ret void
}

; Function Attrs: convergent nounwind memory(argmem: read)
declare <4 x float> @air.sample_texture_2d.v4f32(ptr addrspace(1) nocapture readonly, ptr addrspace(2) nocapture readonly, <2 x float>, i1, <2 x i32>, i1, float, i32) local_unnamed_addr #3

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
!air.function_constants = !{!23, !24}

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
!13 = !{!14, !15, !18, !20, !21, !22}
!14 = !{i32 0, !"air.fragment_input", !"generated(25_uvTransformedCoords_2_S0Dv2_f)", !"air.center", !"air.no_perspective", !"air.arg_type_name", !"float2", !"air.arg_name", !"_uvTransformedCoords_2_S0"}
!15 = !{i32 1, !"air.buffer", !"air.buffer_size", i32 288, !"air.location_index", i32 19, i32 1, !"air.read", !"air.struct_type_info", !16, !"air.arg_type_size", i32 288, !"air.arg_type_align_size", i32 16, !"air.arg_type_name", !"ANGLE_UserUniforms", !"air.arg_name", !"ANGLE_userUniforms"}
!16 = !{i32 0, i32 48, i32 0, !"float3x3", !"_uumatrix_S1_c0_c0", !"air.struct_type_info", !17, i32 48, i32 224, i32 0, !"metal::array", !"_uuoffsetsAndKernel_S1_c0", i32 272, i32 8, i32 0, !"float2", !"_uudir_S1_c0"}
!17 = !{i32 0, i32 16, i32 14, !"float4", !"__elems"}
!18 = !{i32 2, !"air.buffer", !"air.buffer_size", i32 64, !"air.location_index", i32 17, i32 1, !"air.read", !"air.struct_type_info", !19, !"air.arg_type_size", i32 64, !"air.arg_type_align_size", i32 16, !"air.arg_type_name", !"ANGLEUniformBlock", !"air.arg_name", !"ANGLE_angleUniforms"}
!19 = !{i32 0, i32 8, i32 0, !"uint2", !"ANGLE_acbBufferOffsets", i32 8, i32 8, i32 0, !"float2", !"ANGLE_depthRange", i32 16, i32 4, i32 0, !"uint", !"ANGLE_renderArea", i32 20, i32 4, i32 0, !"uint", !"ANGLE_flipXY", i32 24, i32 4, i32 0, !"uint", !"ANGLE_dither", i32 28, i32 4, i32 0, !"uint", !"ANGLE_misc", i32 32, i32 16, i32 0, !"int4", !"ANGLE_xfbBufferOffsets", i32 48, i32 4, i32 0, !"int", !"ANGLE_xfbVerticesPerInstance", i32 52, i32 4, i32 0, !"uint", !"ANGLE_coverageMask", i32 56, i32 8, i32 0, !"uint2", !"ANGLE_unused"}
!20 = !{i32 3, !"air.texture", !"air.location_index", i32 0, i32 1, !"air.sample", !"air.arg_type_name", !"texture2d<float, sample>", !"air.arg_name", !"ANGLE_54_uTextureSampler_0_S1_texture"}
!21 = !{i32 4, !"air.sampler", !"air.location_index", i32 0, i32 1, !"air.arg_type_name", !"sampler", !"air.arg_name", !"ANGLE_55_uTextureSampler_0_S1_sampler"}
!22 = !{i32 5, !"air.position", !"air.center", !"air.no_perspective", !"air.arg_type_name", !"float4", !"air.arg_name", !"gl_FragCoord"}
!23 = !{ptr addrspace(2) @_Z26ANGLEMultisampledRendering.MTL_FC_INIT_3_b, !"bool", !"ANGLEMultisampledRendering", i32 3, i1 true}
!24 = !{ptr addrspace(2) @_Z27ANGLEEmulateAlphaToCoverage.MTL_FC_INIT_5_b, !"bool", !"ANGLEEmulateAlphaToCoverage", i32 5, i1 true}
!25 = !{!26, !26, i64 0}
!26 = !{!"bool", !27, i64 0}
!27 = !{!"omnipotent char", !28, i64 0}
!28 = !{!"Simple C++ TBAA"}
!29 = !{i8 0, i8 2}
!30 = !{!27, !27, i64 0}
!31 = !{!32, !34, i64 0}
!32 = !{!"_ZTS17ANGLE_TextureEnvs", !33, i64 0}
!33 = !{!"_ZTS16ANGLE_TextureEnvIN5metal9texture2dIfLNS0_6accessE0EvEEE", !34, i64 0, !34, i64 8}
!34 = !{!"any pointer", !27, i64 0}
!35 = !{!32, !34, i64 8}
!36 = !{!37, !38, i64 16}
!37 = !{!"_ZTS17ANGLE_FragmentOut", !27, i64 0, !38, i64 16}
!38 = !{!"int", !27, i64 0}
!39 = !{!40, !38, i64 52}
!40 = !{!"_ZTS17ANGLEUniformBlock", !27, i64 0, !27, i64 8, !38, i64 16, !38, i64 20, !38, i64 24, !38, i64 28, !27, i64 32, !38, i64 48, !38, i64 52, !27, i64 56}
!41 = !{!40, !38, i64 28}
!42 = !{!43, !44, i64 0}
!43 = !{!"_ZTSN5metal9texture2dIfLNS_6accessE0EvEE", !44, i64 0}
!44 = !{!"__metal_texture_2d_t", !27, i64 0}
