; ModuleID = 'k1-results/vissum-20261215/ronda59/handle/cf155c75c7da354d23c5d7ef3afaa03dd3a6bdbc95f67ec056efb389df011f6e-main0.air'
source_filename = "main0"
target datalayout = "e-p:64:64:64-i1:8:8-i8:8:8-i16:16:16-i32:32:32-i64:64:64-f32:32:32-f64:64:64-v16:16:16-v24:32:32-v32:32:32-v48:64:64-v64:64:64-v96:128:128-v128:128:128-v192:256:256-v256:256:256-v512:512:512-v1024:1024:1024-n8:16:32"
target triple = "air64-apple-macosx15.8.0"

%"struct.metal::texture2d" = type { ptr addrspace(1) }
%"struct.metal::sampler" = type { ptr addrspace(2) }
%struct.ANGLE_FragmentIn = type { <2 x float> }
%struct.ANGLEUniformBlock = type { <2 x float>, i32, i32, i32, i32, <2 x i32>, <4 x i32>, i32, i32, <2 x i32> }

@__metal_implicit_fc_pred_0 = internal addrspace(2) global i8 0, align 1
@llvm.global_ctors = appending global [1 x { i32, ptr, ptr }] [{ i32, ptr, ptr } { i32 65535, ptr @_GLOBAL__sub_I_program_source, ptr null }]
@_Z26ANGLEWriteHelperSampleMask.MTL_FC_INIT_5_b = internal unnamed_addr addrspace(2) externally_initialized constant i8 undef, section "air.fc_initializer", align 1
@_ZL27ANGLEEmulateAlphaToCoverage = internal unnamed_addr addrspace(2) global i8 undef, align 1
@_Z27ANGLEEmulateAlphaToCoverage.MTL_FC_INIT_4_b = internal unnamed_addr addrspace(2) externally_initialized constant i8 undef, section "air.fc_initializer", align 1
@_ZL26ANGLEMultisampledRendering = internal unnamed_addr addrspace(2) global i8 undef, align 1
@_Z26ANGLEMultisampledRendering.MTL_FC_INIT_2_b = internal unnamed_addr addrspace(2) externally_initialized constant i8 undef, section "air.fc_initializer", align 1
@llvm.compiler.used = appending global [1 x ptr] [ptr addrspacecast (ptr addrspace(2) @__metal_implicit_fc_pred_0 to ptr)], section "llvm.metadata"

; Function Attrs: mustprogress nofree nosync nounwind willreturn
define internal void @_GLOBAL__sub_I_program_source() #0 section "air.static_init" {
entry:
  %0 = load i8, ptr addrspace(2) @_Z26ANGLEMultisampledRendering.MTL_FC_INIT_2_b, align 1, !tbaa !31, !range !35
  store i8 %0, ptr addrspace(2) @_ZL26ANGLEMultisampledRendering, align 1, !tbaa !31
  %1 = load i8, ptr addrspace(2) @_Z27ANGLEEmulateAlphaToCoverage.MTL_FC_INIT_4_b, align 1, !tbaa !31, !range !35
  store i8 %1, ptr addrspace(2) @_ZL27ANGLEEmulateAlphaToCoverage, align 1, !tbaa !31
  %2 = load i8, ptr addrspace(2) @_Z26ANGLEWriteHelperSampleMask.MTL_FC_INIT_5_b, align 1, !tbaa !31, !range !35
  %tobool.i = icmp ne i8 %0, 0
  %tobool1.i = icmp ne i8 %2, 0
  %3 = select i1 %tobool.i, i1 true, i1 %tobool1.i
  %frombool.i = zext i1 %3 to i8
  %4 = tail call i8 @air.normalize_function_constant_predicate.i8(i8 %frombool.i) #5
  store i8 %4, ptr addrspace(2) @__metal_implicit_fc_pred_0, align 1
  ret void
}

; Function Attrs: mustprogress nofree nosync nounwind willreturn memory(none)
declare i8 @air.normalize_function_constant_predicate.i8(i8) local_unnamed_addr #1

; Function Attrs: convergent mustprogress nofree nounwind willreturn memory(read)
define <{ <4 x float>, i32 }> @main0(<2 x float> %ANGLE_fragmentIn.0, ptr addrspace(2) nocapture noundef readonly align 8 dereferenceable(8) "air-buffer-no-alias" %ANGLE_userUniforms, ptr addrspace(2) nocapture noundef readonly align 16 dereferenceable(64) "air-buffer-no-alias" %ANGLE_angleUniforms, ptr addrspace(1) %ANGLE__3_tDiffuse_texture.coerce, ptr addrspace(2) %ANGLE__4_tDiffuse_sampler.coerce, <4 x float> noundef %gl_FragCoord) local_unnamed_addr #2 {
entry:
  %ANGLE__3_tDiffuse_texture = alloca %"struct.metal::texture2d", align 8
  %ANGLE__4_tDiffuse_sampler = alloca %"struct.metal::sampler", align 8
  %coerce.dive = getelementptr inbounds %"struct.metal::texture2d", ptr %ANGLE__3_tDiffuse_texture, i64 0, i32 0
  store ptr addrspace(1) %ANGLE__3_tDiffuse_texture.coerce, ptr %coerce.dive, align 8
  %coerce.dive1 = getelementptr inbounds %"struct.metal::sampler", ptr %ANGLE__4_tDiffuse_sampler, i64 0, i32 0
  store ptr addrspace(2) %ANGLE__4_tDiffuse_sampler.coerce, ptr %coerce.dive1, align 8
  %_uresolution.i = getelementptr inbounds %struct.ANGLE_FragmentIn, ptr addrspace(2) %ANGLE_userUniforms, i64 0, i32 0
  %0 = load <2 x float>, ptr addrspace(2) %_uresolution.i, align 8, !tbaa !36, !alias.scope !37, !noalias !40
  %call.i = call fast fastcc <4 x float> @_Z17_uFxaaPixelShaderDv2_f16ANGLE_TextureEnvIN5metal9texture2dIfLNS1_6accessE0ELNS1_16memory_coherenceE0EvEEES_ff(<2 x float> noundef %ANGLE_fragmentIn.0, ptr nonnull %ANGLE__3_tDiffuse_texture, ptr nonnull %ANGLE__4_tDiffuse_sampler, <2 x float> noundef %0, float noundef 0x3FC99999A0000000, float noundef 5.000000e+00) #6
  %1 = load i8, ptr addrspace(2) @_ZL26ANGLEMultisampledRendering, align 1, !tbaa !31, !range !35
  %tobool18.not = icmp eq i8 %1, 0
  br i1 %tobool18.not, label %if.end60, label %if.then19

if.then19:                                        ; preds = %entry
  %ANGLE_coverageMask = getelementptr inbounds %struct.ANGLEUniformBlock, ptr addrspace(2) %ANGLE_angleUniforms, i64 0, i32 8
  %2 = load i32, ptr addrspace(2) %ANGLE_coverageMask, align 4, !tbaa !44, !alias.scope !47, !noalias !48
  %3 = load i8, ptr addrspace(2) @_ZL27ANGLEEmulateAlphaToCoverage, align 1, !tbaa !31, !range !35
  %tobool21.not = icmp eq i8 %3, 0
  br i1 %tobool21.not, label %if.end60, label %if.then22

if.then22:                                        ; preds = %if.then19
  %ANGLE_misc = getelementptr inbounds %struct.ANGLEUniformBlock, ptr addrspace(2) %ANGLE_angleUniforms, i64 0, i32 3
  %4 = load i32, ptr addrspace(2) %ANGLE_misc, align 16, !tbaa !49, !alias.scope !47, !noalias !48
  %5 = and i32 %4, 2097152
  %tobool25.not = icmp eq i32 %5, 0
  br i1 %tobool25.not, label %if.end60, label %if.then27

if.then27:                                        ; preds = %if.then22
  %6 = extractelement <4 x float> %gl_FragCoord, i64 0
  %7 = tail call i32 @air.convert.s.i32.f.f32(float %6) #5
  %8 = extractelement <4 x float> %gl_FragCoord, i64 1
  %9 = tail call i32 @air.convert.s.i32.f.f32(float %8) #5
  %shl = shl i32 %7, 1
  %and28 = and i32 %9, 1
  %sub29 = sub nsw i32 %shl, %and28
  %and30 = and i32 %sub29, 3
  %10 = extractelement <4 x float> %call.i, i64 3
  %11 = call fast float @air.fast_saturate.f32(float %10) #5
  %mul32 = fmul fast float %11, 5.100000e+02
  %12 = call i32 @air.convert.s.i32.f.f32(float %mul32) #5
  %13 = call i32 @air.get_num_samples.i32(i32 0) #5
  switch i32 %13, label %sw.epilog [
    i32 2, label %sw.bb
    i32 4, label %sw.bb40
    i32 8, label %sw.bb47
  ]

sw.bb:                                            ; preds = %if.then27
  %shl34.neg = mul nsw i32 %and30, -64
  %add35 = add nsw i32 %12, 225
  %sub36 = add nsw i32 %add35, %shl34.neg
  %shr37 = ashr i32 %sub36, 8
  %mul38 = mul nsw i32 %shr37, 3
  %shr39 = ashr i32 %mul38, 1
  br label %sw.epilog

sw.bb40:                                          ; preds = %if.then27
  %shl41.neg = mul nuw nsw i32 %and30, 992
  %add42 = add nsw i32 %12, 113
  %sub43 = add i32 %add42, %shl41.neg
  %14 = lshr i32 %sub43, 5
  %shr.mask = and i32 %14, 28
  %shr46 = lshr i32 1030416, %shr.mask
  br label %sw.epilog

sw.bb47:                                          ; preds = %if.then27
  %shl48.neg = mul nuw nsw i32 %and30, 2032
  %add49 = add nsw i32 %12, 57
  %sub50 = add i32 %add49, %shl48.neg
  %15 = lshr i32 %sub50, 6
  %shl.mask = and i32 %15, 31
  %shl52 = shl nsw i32 -1, %shl.mask
  %neg = xor i32 %shl52, -1
  br label %sw.epilog

sw.epilog:                                        ; preds = %sw.bb47, %sw.bb40, %sw.bb, %if.then27
  %ANGLE_sc02.0 = phi i32 [ %12, %if.then27 ], [ %neg, %sw.bb47 ], [ %shr46, %sw.bb40 ], [ %shr39, %sw.bb ]
  %and54 = and i32 %ANGLE_sc02.0, %2
  br label %if.end60

if.end60:                                         ; preds = %sw.epilog, %if.then22, %if.then19, %entry
  %retval.sroa.4.1 = phi i32 [ -1, %entry ], [ %2, %if.then19 ], [ %2, %if.then22 ], [ %and54, %sw.epilog ]
  %16 = insertvalue <{ <4 x float>, i32 }> undef, <4 x float> %call.i, 0
  %17 = insertvalue <{ <4 x float>, i32 }> %16, i32 %retval.sroa.4.1, 1
  ret <{ <4 x float>, i32 }> %17
}

; Function Attrs: mustprogress nofree nosync nounwind willreturn memory(none)
declare i32 @air.get_num_samples.i32(i32) local_unnamed_addr #1

; Function Attrs: mustprogress nofree nosync nounwind willreturn memory(none)
declare i32 @air.convert.s.i32.f.f32(float) local_unnamed_addr #1

; Function Attrs: mustprogress nofree nosync nounwind willreturn memory(none)
declare float @air.fast_saturate.f32(float) local_unnamed_addr #1

; Function Attrs: convergent nofree nounwind memory(read)
define internal fastcc <4 x float> @_Z17_uFxaaPixelShaderDv2_f16ANGLE_TextureEnvIN5metal9texture2dIfLNS1_6accessE0ELNS1_16memory_coherenceE0EvEEES_ff(<2 x float> noundef %_uposM, ptr %_utex.coerce0, ptr %_utex.coerce1, <2 x float> noundef %_ufxaaQualityRcpFrame, float noundef %_ufxaaQualityEdgeThreshold, float noundef %_ufxaaQualityinvEdgeThreshold) unnamed_addr #3 {
entry:
  %agg.tmp.sroa.0.0..sroa_idx.i476 = getelementptr inbounds %"struct.metal::sampler", ptr %_utex.coerce1, i64 0, i32 0
  %agg.tmp.sroa.0.0.copyload.i477 = load ptr addrspace(2), ptr %agg.tmp.sroa.0.0..sroa_idx.i476, align 8, !tbaa.struct !50
  %t.i = getelementptr inbounds %"struct.metal::texture2d", ptr %_utex.coerce0, i64 0, i32 0
  %0 = load ptr addrspace(1), ptr %t.i, align 8, !tbaa !53
  %1 = tail call { <4 x float>, i8 } @air.sample_texture_2d.v4f32(ptr addrspace(1) nocapture readonly %0, ptr addrspace(2) nocapture readonly %agg.tmp.sroa.0.0.copyload.i477, <2 x float> %_uposM, i1 true, <2 x i32> zeroinitializer, i1 false, float -1.000000e+02, float 0.000000e+00, i32 0) #7
  %2 = extractvalue { <4 x float>, i8 } %1, 0
  %mul = fmul fast <2 x float> %_ufxaaQualityRcpFrame, <float 0.000000e+00, float 1.000000e+00>
  %add = fadd fast <2 x float> %mul, %_uposM
  %3 = tail call { <4 x float>, i8 } @air.sample_texture_2d.v4f32(ptr addrspace(1) nocapture readonly %0, ptr addrspace(2) nocapture readonly %agg.tmp.sroa.0.0.copyload.i477, <2 x float> %add, i1 true, <2 x i32> zeroinitializer, i1 false, float -1.000000e+02, float 0.000000e+00, i32 0) #7
  %4 = extractvalue { <4 x float>, i8 } %3, 0
  %mul2 = fmul fast <2 x float> %_ufxaaQualityRcpFrame, <float 1.000000e+00, float 0.000000e+00>
  %add3 = fadd fast <2 x float> %mul2, %_uposM
  %5 = tail call { <4 x float>, i8 } @air.sample_texture_2d.v4f32(ptr addrspace(1) nocapture readonly %0, ptr addrspace(2) nocapture readonly %agg.tmp.sroa.0.0.copyload.i477, <2 x float> %add3, i1 true, <2 x i32> zeroinitializer, i1 false, float -1.000000e+02, float 0.000000e+00, i32 0) #7
  %6 = extractvalue { <4 x float>, i8 } %5, 0
  %mul5 = fmul fast <2 x float> %_ufxaaQualityRcpFrame, <float 0.000000e+00, float -1.000000e+00>
  %add6 = fadd fast <2 x float> %mul5, %_uposM
  %7 = tail call { <4 x float>, i8 } @air.sample_texture_2d.v4f32(ptr addrspace(1) nocapture readonly %0, ptr addrspace(2) nocapture readonly %agg.tmp.sroa.0.0.copyload.i477, <2 x float> %add6, i1 true, <2 x i32> zeroinitializer, i1 false, float -1.000000e+02, float 0.000000e+00, i32 0) #7
  %8 = extractvalue { <4 x float>, i8 } %7, 0
  %mul8 = fmul fast <2 x float> %_ufxaaQualityRcpFrame, <float -1.000000e+00, float 0.000000e+00>
  %add9 = fadd fast <2 x float> %mul8, %_uposM
  %9 = tail call { <4 x float>, i8 } @air.sample_texture_2d.v4f32(ptr addrspace(1) nocapture readonly %0, ptr addrspace(2) nocapture readonly %agg.tmp.sroa.0.0.copyload.i477, <2 x float> %add9, i1 true, <2 x i32> zeroinitializer, i1 false, float -1.000000e+02, float 0.000000e+00, i32 0) #7
  %10 = extractvalue { <4 x float>, i8 } %9, 0
  %sub.i = fsub fast <4 x float> %2, %8
  %11 = tail call fast <4 x float> @air.fast_fabs.v4f32(<4 x float> %sub.i) #5
  %12 = extractelement <4 x float> %11, i64 0
  %13 = extractelement <4 x float> %11, i64 1
  %14 = tail call fast float @air.fast_fmax.f32(float %12, float %13) #5
  %15 = extractelement <4 x float> %11, i64 2
  %16 = tail call fast float @air.fast_fmax.f32(float %14, float %15) #5
  %17 = extractelement <4 x float> %11, i64 3
  %18 = tail call fast float @air.fast_fmax.f32(float %16, float %17) #5
  %sub.i496 = fsub fast <4 x float> %2, %4
  %19 = tail call fast <4 x float> @air.fast_fabs.v4f32(<4 x float> %sub.i496) #5
  %20 = extractelement <4 x float> %19, i64 0
  %21 = extractelement <4 x float> %19, i64 1
  %22 = tail call fast float @air.fast_fmax.f32(float %20, float %21) #5
  %23 = extractelement <4 x float> %19, i64 2
  %24 = tail call fast float @air.fast_fmax.f32(float %22, float %23) #5
  %25 = extractelement <4 x float> %19, i64 3
  %26 = tail call fast float @air.fast_fmax.f32(float %24, float %25) #5
  %27 = tail call fast float @air.fast_fmax.f32(float %18, float %26) #5
  %sub.i497 = fsub fast <4 x float> %2, %6
  %28 = tail call fast <4 x float> @air.fast_fabs.v4f32(<4 x float> %sub.i497) #5
  %29 = extractelement <4 x float> %28, i64 0
  %30 = extractelement <4 x float> %28, i64 1
  %31 = tail call fast float @air.fast_fmax.f32(float %29, float %30) #5
  %32 = extractelement <4 x float> %28, i64 2
  %33 = tail call fast float @air.fast_fmax.f32(float %31, float %32) #5
  %34 = extractelement <4 x float> %28, i64 3
  %35 = tail call fast float @air.fast_fmax.f32(float %33, float %34) #5
  %36 = tail call fast float @air.fast_fmax.f32(float %27, float %35) #5
  %sub.i498 = fsub fast <4 x float> %2, %10
  %37 = tail call fast <4 x float> @air.fast_fabs.v4f32(<4 x float> %sub.i498) #5
  %38 = extractelement <4 x float> %37, i64 0
  %39 = extractelement <4 x float> %37, i64 1
  %40 = tail call fast float @air.fast_fmax.f32(float %38, float %39) #5
  %41 = extractelement <4 x float> %37, i64 2
  %42 = tail call fast float @air.fast_fmax.f32(float %40, float %41) #5
  %43 = extractelement <4 x float> %37, i64 3
  %44 = tail call fast float @air.fast_fmax.f32(float %42, float %43) #5
  %45 = tail call fast float @air.fast_fmax.f32(float %36, float %44) #5
  %cmp = fcmp fast olt float %45, %_ufxaaQualityEdgeThreshold
  br i1 %cmp, label %cleanup238, label %if.end

if.end:                                           ; preds = %entry
  %add23.neg = fadd fast float %26, %18
  %46 = fadd fast float %35, %44
  %sub = fsub fast float %add23.neg, %46
  %mul24 = fmul fast float %sub, %_ufxaaQualityinvEdgeThreshold
  %cmp25 = fcmp fast ogt float %mul24, 0.000000e+00
  %47 = tail call fast float @air.fast_fabs.f32(float %mul24) #5
  %cmp28 = fcmp fast olt float %47, 0x3FD3333340000000
  br i1 %cmp28, label %if.then31, label %if.end84

if.then31:                                        ; preds = %if.end
  %cmp32 = fcmp fast ogt float %35, %44
  %. = select i1 %cmp32, float 1.000000e+00, float -1.000000e+00
  %cmp36 = fcmp fast ogt float %26, %18
  %ANGLE_sc3c.0 = select i1 %cmp36, float 1.000000e+00, float -1.000000e+00
  %fneg = fneg fast float %ANGLE_sc3c.0
  %vecinit.i = insertelement <2 x float> undef, float %., i64 0
  %vecinit1.i = insertelement <2 x float> %vecinit.i, float %fneg, i64 1
  %mul41 = fmul fast <2 x float> %vecinit1.i, %_ufxaaQualityRcpFrame
  %add42 = fadd fast <2 x float> %mul41, %_uposM
  %48 = tail call { <4 x float>, i8 } @air.sample_texture_2d.v4f32(ptr addrspace(1) nocapture readonly %0, ptr addrspace(2) nocapture readonly %agg.tmp.sroa.0.0.copyload.i477, <2 x float> %add42, i1 true, <2 x i32> zeroinitializer, i1 false, float -1.000000e+02, float 0.000000e+00, i32 0) #7
  %49 = extractvalue { <4 x float>, i8 } %48, 0
  %sub.i503 = fsub fast <4 x float> %2, %49
  %50 = tail call fast <4 x float> @air.fast_fabs.v4f32(<4 x float> %sub.i503) #5
  %51 = extractelement <4 x float> %50, i64 0
  %52 = extractelement <4 x float> %50, i64 1
  %53 = tail call fast float @air.fast_fmax.f32(float %51, float %52) #5
  %54 = extractelement <4 x float> %50, i64 2
  %55 = tail call fast float @air.fast_fmax.f32(float %53, float %54) #5
  %56 = extractelement <4 x float> %50, i64 3
  %57 = tail call fast float @air.fast_fmax.f32(float %55, float %56) #5
  %fneg45 = fneg fast float %.
  %vecinit.i504 = insertelement <2 x float> undef, float %fneg45, i64 0
  %vecinit1.i505 = insertelement <2 x float> %vecinit.i504, float %ANGLE_sc3c.0, i64 1
  %mul47 = fmul fast <2 x float> %vecinit1.i505, %_ufxaaQualityRcpFrame
  %add48 = fadd fast <2 x float> %mul47, %_uposM
  %58 = tail call { <4 x float>, i8 } @air.sample_texture_2d.v4f32(ptr addrspace(1) nocapture readonly %0, ptr addrspace(2) nocapture readonly %agg.tmp.sroa.0.0.copyload.i477, <2 x float> %add48, i1 true, <2 x i32> zeroinitializer, i1 false, float -1.000000e+02, float 0.000000e+00, i32 0) #7
  %59 = extractvalue { <4 x float>, i8 } %58, 0
  %sub.i506 = fsub fast <4 x float> %2, %59
  %60 = tail call fast <4 x float> @air.fast_fabs.v4f32(<4 x float> %sub.i506) #5
  %61 = extractelement <4 x float> %60, i64 0
  %62 = extractelement <4 x float> %60, i64 1
  %63 = tail call fast float @air.fast_fmax.f32(float %61, float %62) #5
  %64 = extractelement <4 x float> %60, i64 2
  %65 = tail call fast float @air.fast_fmax.f32(float %63, float %64) #5
  %66 = extractelement <4 x float> %60, i64 3
  %67 = tail call fast float @air.fast_fmax.f32(float %65, float %66) #5
  %sub51 = fsub fast float %67, %57
  %mul52 = fmul fast float %sub51, %_ufxaaQualityinvEdgeThreshold
  %68 = tail call fast float @air.fast_fabs.f32(float %mul52) #5
  %cmp54 = fcmp fast olt float %68, 0x3FD3333340000000
  br i1 %cmp54, label %if.then57, label %if.end64

if.then57:                                        ; preds = %if.then31
  %add58 = fadd fast <4 x float> %6, %4
  %add59 = fadd fast <4 x float> %add58, %8
  %add60 = fadd fast <4 x float> %add59, %10
  %mul61 = fmul fast <4 x float> %add60, splat (float 2.500000e-01)
  %69 = tail call fast <4 x float> @air.mix.v4f32(<4 x float> %2, <4 x float> %mul61, <4 x float> splat (float 0x3FD99999A0000000)) #5
  br label %cleanup

if.end64:                                         ; preds = %if.then31
  %cmp65 = fcmp fast ogt float %mul52, 0.000000e+00
  br label %cleanup

cleanup:                                          ; preds = %if.end64, %if.then57
  %_uhorzSpan.0 = phi i1 [ %cmp25, %if.then57 ], [ %cmp65, %if.end64 ]
  %retval.0 = phi <4 x float> [ %69, %if.then57 ], [ undef, %if.end64 ]
  br i1 %cmp54, label %cleanup238, label %if.end84

if.end84:                                         ; preds = %cleanup, %if.end
  %_uhorzSpan.1 = phi i1 [ %_uhorzSpan.0, %cleanup ], [ %cmp25, %if.end ]
  %spec.select = select i1 %_uhorzSpan.1, <4 x float> %8, <4 x float> %10
  %_urgbaS.0 = select i1 %_uhorzSpan.1, <4 x float> %4, <4 x float> %6
  %sub.i507 = fsub fast <4 x float> %2, %spec.select
  %70 = tail call fast <4 x float> @air.fast_fabs.v4f32(<4 x float> %sub.i507) #5
  %71 = extractelement <4 x float> %70, i64 0
  %72 = extractelement <4 x float> %70, i64 1
  %73 = tail call fast float @air.fast_fmax.f32(float %71, float %72) #5
  %74 = extractelement <4 x float> %70, i64 2
  %75 = tail call fast float @air.fast_fmax.f32(float %73, float %74) #5
  %76 = extractelement <4 x float> %70, i64 3
  %77 = tail call fast float @air.fast_fmax.f32(float %75, float %76) #5
  %sub.i508 = fsub fast <4 x float> %2, %_urgbaS.0
  %78 = tail call fast <4 x float> @air.fast_fabs.v4f32(<4 x float> %sub.i508) #5
  %79 = extractelement <4 x float> %78, i64 0
  %80 = extractelement <4 x float> %78, i64 1
  %81 = tail call fast float @air.fast_fmax.f32(float %79, float %80) #5
  %82 = extractelement <4 x float> %78, i64 2
  %83 = tail call fast float @air.fast_fmax.f32(float %81, float %82) #5
  %84 = extractelement <4 x float> %78, i64 3
  %85 = tail call fast float @air.fast_fmax.f32(float %83, float %84) #5
  %cmp100 = fcmp fast ule float %77, %85
  %_urgbaN.1 = select i1 %cmp100, <4 x float> %_urgbaS.0, <4 x float> %spec.select
  %86 = extractelement <2 x float> %_ufxaaQualityRcpFrame, i64 0
  %ANGLE_sc59.0 = select i1 %_uhorzSpan.1, float %86, float 0.000000e+00
  %87 = insertelement <2 x float> poison, float %ANGLE_sc59.0, i64 0
  %88 = extractelement <2 x float> %_ufxaaQualityRcpFrame, i64 1
  %ANGLE_sc5a.0 = select i1 %_uhorzSpan.1, float 0.000000e+00, float %88
  %89 = insertelement <2 x float> %87, float %ANGLE_sc5a.0, i64 1
  br label %while.body

while.body:                                       ; preds = %if.end152, %if.end84
  %_udoneN.0533 = phi i8 [ 0, %if.end84 ], [ %_udoneN.1, %if.end152 ]
  %_udoneP.0532 = phi i8 [ 0, %if.end84 ], [ %_udoneP.1, %if.end152 ]
  %_unDist.0531 = phi float [ 0.000000e+00, %if.end84 ], [ %_unDist.1, %if.end152 ]
  %_upDist.0530 = phi float [ 0.000000e+00, %if.end84 ], [ %_upDist.1, %if.end152 ]
  %_ui.0529 = phi i32 [ 0, %if.end84 ], [ %add120, %if.end152 ]
  %_uiterationsUsedP.0528 = phi i32 [ 0, %if.end84 ], [ %_uiterationsUsedP.1, %if.end152 ]
  %_uiterationsUsedN.0527 = phi i32 [ 0, %if.end84 ], [ %_uiterationsUsedN.1, %if.end152 ]
  %add120 = add nuw nsw i32 %_ui.0529, 1
  %90 = tail call fast float @air.convert.f.f32.s.i32(i32 %add120) #5
  %91 = and i8 %_udoneN.0533, 1
  %tobool121.not = icmp eq i8 %91, 0
  br i1 %tobool121.not, label %if.then125, label %if.end135

if.then125:                                       ; preds = %while.body
  %add126 = fadd fast float %90, %_unDist.0531
  %splat.splatinsert = insertelement <2 x float> poison, float %add126, i64 0
  %splat.splat = shufflevector <2 x float> %splat.splatinsert, <2 x float> poison, <2 x i32> zeroinitializer
  %mul127 = fmul fast <2 x float> %splat.splat, %89
  %add128 = fadd fast <2 x float> %mul127, %_uposM
  %92 = tail call { <4 x float>, i8 } @air.sample_texture_2d.v4f32(ptr addrspace(1) nocapture readonly %0, ptr addrspace(2) nocapture readonly %agg.tmp.sroa.0.0.copyload.i477, <2 x float> %add128, i1 true, <2 x i32> zeroinitializer, i1 false, float -1.000000e+02, float 0.000000e+00, i32 0) #7
  %93 = extractvalue { <4 x float>, i8 } %92, 0
  %sub.i509 = fsub fast <4 x float> %93, %2
  %94 = tail call fast <4 x float> @air.fast_fabs.v4f32(<4 x float> %sub.i509) #5
  %95 = extractelement <4 x float> %94, i64 0
  %96 = extractelement <4 x float> %94, i64 1
  %97 = tail call fast float @air.fast_fmax.f32(float %95, float %96) #5
  %98 = extractelement <4 x float> %94, i64 2
  %99 = tail call fast float @air.fast_fmax.f32(float %97, float %98) #5
  %100 = extractelement <4 x float> %94, i64 3
  %101 = tail call fast float @air.fast_fmax.f32(float %99, float %100) #5
  %sub.i510 = fsub fast <4 x float> %93, %_urgbaN.1
  %102 = tail call fast <4 x float> @air.fast_fabs.v4f32(<4 x float> %sub.i510) #5
  %103 = extractelement <4 x float> %102, i64 0
  %104 = extractelement <4 x float> %102, i64 1
  %105 = tail call fast float @air.fast_fmax.f32(float %103, float %104) #5
  %106 = extractelement <4 x float> %102, i64 2
  %107 = tail call fast float @air.fast_fmax.f32(float %105, float %106) #5
  %108 = extractelement <4 x float> %102, i64 3
  %109 = tail call fast float @air.fast_fmax.f32(float %107, float %108) #5
  %cmp132 = fcmp fast ogt float %101, %109
  %frombool133 = zext i1 %cmp132 to i8
  br label %if.end135

if.end135:                                        ; preds = %if.then125, %while.body
  %_uiterationsUsedN.1 = phi i32 [ %_ui.0529, %if.then125 ], [ %_uiterationsUsedN.0527, %while.body ]
  %_unDist.1 = phi float [ %add126, %if.then125 ], [ %_unDist.0531, %while.body ]
  %_udoneN.1 = phi i8 [ %frombool133, %if.then125 ], [ %_udoneN.0533, %while.body ]
  %110 = and i8 %_udoneP.0532, 1
  %tobool136.not = icmp eq i8 %110, 0
  br i1 %tobool136.not, label %if.then140, label %if.end152

if.then140:                                       ; preds = %if.end135
  %add141 = fadd fast float %90, %_upDist.0530
  %splat.splatinsert142 = insertelement <2 x float> poison, float %add141, i64 0
  %splat.splat143 = shufflevector <2 x float> %splat.splatinsert142, <2 x float> poison, <2 x i32> zeroinitializer
  %mul144 = fmul fast <2 x float> %splat.splat143, %89
  %sub145 = fsub fast <2 x float> %_uposM, %mul144
  %111 = tail call { <4 x float>, i8 } @air.sample_texture_2d.v4f32(ptr addrspace(1) nocapture readonly %0, ptr addrspace(2) nocapture readonly %agg.tmp.sroa.0.0.copyload.i477, <2 x float> %sub145, i1 true, <2 x i32> zeroinitializer, i1 false, float -1.000000e+02, float 0.000000e+00, i32 0) #7
  %112 = extractvalue { <4 x float>, i8 } %111, 0
  %sub.i511 = fsub fast <4 x float> %112, %2
  %113 = tail call fast <4 x float> @air.fast_fabs.v4f32(<4 x float> %sub.i511) #5
  %114 = extractelement <4 x float> %113, i64 0
  %115 = extractelement <4 x float> %113, i64 1
  %116 = tail call fast float @air.fast_fmax.f32(float %114, float %115) #5
  %117 = extractelement <4 x float> %113, i64 2
  %118 = tail call fast float @air.fast_fmax.f32(float %116, float %117) #5
  %119 = extractelement <4 x float> %113, i64 3
  %120 = tail call fast float @air.fast_fmax.f32(float %118, float %119) #5
  %sub.i512 = fsub fast <4 x float> %112, %_urgbaN.1
  %121 = tail call fast <4 x float> @air.fast_fabs.v4f32(<4 x float> %sub.i512) #5
  %122 = extractelement <4 x float> %121, i64 0
  %123 = extractelement <4 x float> %121, i64 1
  %124 = tail call fast float @air.fast_fmax.f32(float %122, float %123) #5
  %125 = extractelement <4 x float> %121, i64 2
  %126 = tail call fast float @air.fast_fmax.f32(float %124, float %125) #5
  %127 = extractelement <4 x float> %121, i64 3
  %128 = tail call fast float @air.fast_fmax.f32(float %126, float %127) #5
  %cmp149 = fcmp fast ogt float %120, %128
  %frombool150 = zext i1 %cmp149 to i8
  br label %if.end152

if.end152:                                        ; preds = %if.then140, %if.end135
  %.pre-phi = phi i8 [ 1, %if.end135 ], [ %frombool150, %if.then140 ]
  %_uiterationsUsedP.1 = phi i32 [ %_uiterationsUsedP.0528, %if.end135 ], [ %_ui.0529, %if.then140 ]
  %_upDist.1 = phi float [ %_upDist.0530, %if.end135 ], [ %add141, %if.then140 ]
  %_udoneP.1 = phi i8 [ %_udoneP.0532, %if.end135 ], [ %frombool150, %if.then140 ]
  %129 = and i8 %_udoneN.1, 1
  %tobool153.not = icmp eq i8 %129, 0
  %spec.select495 = select i1 %tobool153.not, i8 %.pre-phi, i8 %129
  %tobool161.not = icmp eq i8 %spec.select495, 0
  %cmp172 = icmp ult i32 %_ui.0529, 4
  %or.cond = select i1 %tobool161.not, i1 %cmp172, i1 false
  br i1 %or.cond, label %while.body, label %while.end, !llvm.loop !56

while.end:                                        ; preds = %if.end152
  %tobool174 = icmp ne i8 %.pre-phi, 0
  %tobool179 = icmp ne i8 %129, 0
  %ANGLE__2.0.in.in = select i1 %tobool174, i1 true, i1 %tobool179
  br i1 %ANGLE__2.0.in.in, label %if.end187, label %cleanup238

if.end187:                                        ; preds = %while.end
  br i1 %tobool153.not, label %if.end191, label %if.then189

if.then189:                                       ; preds = %if.end187
  %130 = tail call fast float @air.convert.f.f32.s.i32(i32 %_uiterationsUsedN.1) #5
  %div = fmul fast float %130, 2.500000e-01
  br label %if.end191

if.end191:                                        ; preds = %if.then189, %if.end187
  %ANGLE_sc73.0 = phi float [ %div, %if.then189 ], [ 1.000000e+00, %if.end187 ]
  br i1 %tobool174, label %if.then193, label %if.end196

if.then193:                                       ; preds = %if.end191
  %131 = tail call fast float @air.convert.f.f32.s.i32(i32 %_uiterationsUsedP.1) #5
  %div194 = fmul fast float %131, 2.500000e-01
  br label %if.end196

if.end196:                                        ; preds = %if.then193, %if.end191
  %ANGLE_sc76.0 = phi float [ %div194, %if.then193 ], [ 1.000000e+00, %if.end191 ]
  %132 = tail call fast float @air.fast_fmin.f32(float %ANGLE_sc73.0, float %ANGLE_sc76.0) #5
  %133 = tail call fast float @air.fast_powr.f32(float %132, float 5.000000e-01) #5
  %sub199 = fsub fast float 1.000000e+00, %133
  %mul200 = fmul fast float %sub199, 5.000000e-01
  %splat.splatinsert201 = insertelement <4 x float> poison, float %mul200, i64 0
  %splat.splat202 = shufflevector <4 x float> %splat.splatinsert201, <4 x float> poison, <4 x i32> zeroinitializer
  %134 = tail call fast <4 x float> @air.mix.v4f32(<4 x float> %2, <4 x float> %_urgbaN.1, <4 x float> %splat.splat202) #5
  br label %cleanup238

cleanup238:                                       ; preds = %if.end196, %while.end, %cleanup, %entry
  %retval.3 = phi <4 x float> [ %2, %entry ], [ %retval.0, %cleanup ], [ %134, %if.end196 ], [ %2, %while.end ]
  ret <4 x float> %retval.3
}

; Function Attrs: mustprogress nofree nosync nounwind willreturn memory(none)
declare <4 x float> @air.mix.v4f32(<4 x float>, <4 x float>, <4 x float>) local_unnamed_addr #1

; Function Attrs: mustprogress nofree nosync nounwind willreturn memory(none)
declare float @air.fast_powr.f32(float, float) local_unnamed_addr #1

; Function Attrs: mustprogress nofree nosync nounwind willreturn memory(none)
declare float @air.fast_fmin.f32(float, float) local_unnamed_addr #1

; Function Attrs: mustprogress nofree nosync nounwind willreturn memory(none)
declare float @air.convert.f.f32.s.i32(i32) local_unnamed_addr #1

; Function Attrs: mustprogress nofree nosync nounwind willreturn memory(none)
declare float @air.fast_fmax.f32(float, float) local_unnamed_addr #1

; Function Attrs: mustprogress nofree nosync nounwind willreturn memory(none)
declare <4 x float> @air.fast_fabs.v4f32(<4 x float>) local_unnamed_addr #1

; Function Attrs: convergent mustprogress nofree nounwind willreturn memory(argmem: read)
declare { <4 x float>, i8 } @air.sample_texture_2d.v4f32(ptr addrspace(1) nocapture readonly, ptr addrspace(2) nocapture readonly, <2 x float>, i1, <2 x i32>, i1, float, float, i32) local_unnamed_addr #4

; Function Attrs: mustprogress nofree nosync nounwind willreturn memory(none)
declare float @air.fast_fabs.f32(float) local_unnamed_addr #1

attributes #0 = { mustprogress nofree nosync nounwind willreturn "approx-func-fp-math"="true" "frame-pointer"="all" "min-legal-vector-width"="0" "no-builtins" "no-infs-fp-math"="true" "no-nans-fp-math"="true" "no-signed-zeros-fp-math"="true" "no-trapping-math"="true" "stack-protector-buffer-size"="8" "unsafe-fp-math"="true" }
attributes #1 = { mustprogress nofree nosync nounwind willreturn memory(none) }
attributes #2 = { convergent mustprogress nofree nounwind willreturn memory(read) "approx-func-fp-math"="true" "frame-pointer"="all" "min-legal-vector-width"="128" "no-builtins" "no-infs-fp-math"="true" "no-nans-fp-math"="true" "no-signed-zeros-fp-math"="true" "no-trapping-math"="true" "stack-protector-buffer-size"="8" "unsafe-fp-math"="true" }
attributes #3 = { convergent nofree nounwind memory(read) "approx-func-fp-math"="true" "frame-pointer"="all" "min-legal-vector-width"="128" "no-builtins" "no-infs-fp-math"="true" "no-nans-fp-math"="true" "no-signed-zeros-fp-math"="true" "no-trapping-math"="true" "stack-protector-buffer-size"="8" "unsafe-fp-math"="true" }
attributes #4 = { convergent mustprogress nofree nounwind willreturn memory(argmem: read) }
attributes #5 = { nounwind willreturn memory(none) }
attributes #6 = { convergent nobuiltin nounwind "no-builtins" }
attributes #7 = { convergent nounwind willreturn memory(argmem: read) }

!llvm.module.flags = !{!0, !1, !2, !3, !4, !5, !6, !7}
!llvm.ident = !{!8}
!air.version = !{!9}
!air.language_version = !{!10}
!air.compile_options = !{!11, !12, !13}
!air.fragment = !{!14}
!air.function_constants = !{!28, !29, !30}

!0 = !{i32 1, !"wchar_size", i32 4}
!1 = !{i32 7, !"frame-pointer", i32 2}
!2 = !{i32 7, !"air.max_device_buffers", i32 31}
!3 = !{i32 7, !"air.max_constant_buffers", i32 31}
!4 = !{i32 7, !"air.max_threadgroup_buffers", i32 31}
!5 = !{i32 7, !"air.max_textures", i32 128}
!6 = !{i32 7, !"air.max_read_write_textures", i32 8}
!7 = !{i32 7, !"air.max_samplers", i32 16}
!8 = !{!"Apple metal version 32023.622 (metalfe-32023.622)"}
!9 = !{i32 2, i32 7, i32 0}
!10 = !{!"Metal", i32 3, i32 2, i32 0}
!11 = !{!"air.compile.denorms_disable"}
!12 = !{!"air.compile.fast_math_enable"}
!13 = !{!"air.compile.framebuffer_fetch_enable"}
!14 = !{ptr @main0, !15, !19}
!15 = !{!16, !17}
!16 = !{!"air.render_target", i32 0, i32 0, !"air.arg_type_name", !"float4", !"air.arg_name", !"_upc_fragColor"}
!17 = !{!"air.function_constant", !18, !"air.sample_mask", !"air.arg_type_name", !"uint", !"air.arg_name", !"ANGLE_metal_SampleMask"}
!18 = !{ptr addrspace(2) @__metal_implicit_fc_pred_0, !"bool", !"ANGLESampleMaskWriteEnabled"}
!19 = !{!20, !21, !23, !25, !26, !27}
!20 = !{i32 0, !"air.fragment_input", !"generated(5_uvUvDv2_f)", !"air.center", !"air.perspective", !"air.arg_type_name", !"float2", !"air.arg_name", !"_uvUv"}
!21 = !{i32 1, !"air.buffer", !"air.buffer_size", i32 8, !"air.location_index", i32 19, i32 1, !"air.read", !"air.address_space", i32 2, !"air.struct_type_info", !22, !"air.arg_type_size", i32 8, !"air.arg_type_align_size", i32 8, !"air.arg_type_name", !"ANGLE_UserUniforms", !"air.arg_name", !"ANGLE_userUniforms"}
!22 = !{i32 0, i32 8, i32 0, !"float2", !"_uresolution"}
!23 = !{i32 2, !"air.buffer", !"air.buffer_size", i32 64, !"air.location_index", i32 17, i32 1, !"air.read", !"air.address_space", i32 2, !"air.struct_type_info", !24, !"air.arg_type_size", i32 64, !"air.arg_type_align_size", i32 16, !"air.arg_type_name", !"ANGLEUniformBlock", !"air.arg_name", !"ANGLE_angleUniforms"}
!24 = !{i32 0, i32 8, i32 0, !"float2", !"ANGLE_depthRange", i32 8, i32 4, i32 0, !"uint", !"ANGLE_renderArea", i32 12, i32 4, i32 0, !"uint", !"ANGLE_flipXY", i32 16, i32 4, i32 0, !"uint", !"ANGLE_misc", i32 20, i32 4, i32 0, !"int", !"ANGLE_baseInstance", i32 24, i32 8, i32 0, !"uint2", !"ANGLE_acbBufferOffsets", i32 32, i32 16, i32 0, !"int4", !"ANGLE_xfbBufferOffsets", i32 48, i32 4, i32 0, !"int", !"ANGLE_xfbVerticesPerInstance", i32 52, i32 4, i32 0, !"uint", !"ANGLE_coverageMask", i32 56, i32 8, i32 0, !"uint2", !"ANGLE_unused"}
!25 = !{i32 3, !"air.texture", !"air.location_index", i32 0, i32 1, !"air.sample", !"air.arg_type_name", !"texture2d<float, sample>", !"air.arg_name", !"ANGLE__3_tDiffuse_texture"}
!26 = !{i32 4, !"air.sampler", !"air.location_index", i32 0, i32 1, !"air.arg_type_name", !"sampler", !"air.arg_name", !"ANGLE__4_tDiffuse_sampler"}
!27 = !{i32 5, !"air.position", !"air.center", !"air.no_perspective", !"air.arg_type_name", !"float4", !"air.arg_name", !"gl_FragCoord"}
!28 = !{ptr addrspace(2) @_Z26ANGLEMultisampledRendering.MTL_FC_INIT_2_b, !"bool", !"ANGLEMultisampledRendering", i32 2, i1 true}
!29 = !{ptr addrspace(2) @_Z27ANGLEEmulateAlphaToCoverage.MTL_FC_INIT_4_b, !"bool", !"ANGLEEmulateAlphaToCoverage", i32 4, i1 true}
!30 = !{ptr addrspace(2) @_Z26ANGLEWriteHelperSampleMask.MTL_FC_INIT_5_b, !"bool", !"ANGLEWriteHelperSampleMask", i32 5, i1 true}
!31 = !{!32, !32, i64 0}
!32 = !{!"bool", !33, i64 0}
!33 = !{!"omnipotent char", !34, i64 0}
!34 = !{!"Simple C++ TBAA"}
!35 = !{i8 0, i8 2}
!36 = !{!33, !33, i64 0}
!37 = !{!38}
!38 = distinct !{!38, !39, !"air-alias-scope-arg(1)"}
!39 = distinct !{!39, !"air-alias-scopes(main0)"}
!40 = !{!41, !42, !43}
!41 = distinct !{!41, !39, !"air-alias-scope-arg(2)"}
!42 = distinct !{!42, !39, !"air-alias-scope-textures"}
!43 = distinct !{!43, !39, !"air-alias-scope-samplers"}
!44 = !{!45, !46, i64 52}
!45 = !{!"_ZTS17ANGLEUniformBlock", !33, i64 0, !46, i64 8, !46, i64 12, !46, i64 16, !46, i64 20, !33, i64 24, !33, i64 32, !46, i64 48, !46, i64 52, !33, i64 56}
!46 = !{!"int", !33, i64 0}
!47 = !{!41}
!48 = !{!38, !42, !43}
!49 = !{!45, !46, i64 16}
!50 = !{i64 0, i64 8, !51}
!51 = !{!52, !52, i64 0}
!52 = !{!"__metal_sampler_t", !33, i64 0}
!53 = !{!54, !55, i64 0}
!54 = !{!"_ZTSN5metal9texture2dIfLNS_6accessE0ELNS_16memory_coherenceE0EvEE", !55, i64 0}
!55 = !{!"__metal_texture_2d_t", !33, i64 0}
!56 = distinct !{!56, !57}
!57 = !{!"llvm.loop.mustprogress"}
