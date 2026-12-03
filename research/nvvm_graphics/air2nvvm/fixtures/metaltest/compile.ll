; ModuleID = 'src/metaltest/compile.metal'
source_filename = "src/metaltest/compile.metal"
target datalayout = "e-p:64:64:64-i1:8:8-i8:8:8-i16:16:16-i32:32:32-i64:64:64-f32:32:32-f64:64:64-v16:16:16-v24:32:32-v32:32:32-v48:64:64-v64:64:64-v96:128:128-v128:128:128-v192:256:256-v256:256:256-v512:512:512-v1024:1024:1024-n8:16:32"
target triple = "air64_v28-apple-macosx26.0.0"

@_ZL4salt = internal unnamed_addr addrspace(2) global i32 undef, align 4
@_Z4salt.MTL_FC_INIT_0_j = linkonce_odr hidden local_unnamed_addr addrspace(2) externally_initialized constant i32 undef, section "air.fc_initializer", align 4
@llvm.global_ctors = appending global [1 x { i32, void ()*, i8* }] [{ i32, void ()*, i8* } { i32 65535, void ()* @_GLOBAL__sub_I_compile.metal, i8* null }]

; Function Attrs: mustprogress nofree nosync nounwind
define void @compileKernel(i32 addrspace(1)* nocapture noundef readonly "air-buffer-no-alias" %0, i32 addrspace(1)* nocapture noundef writeonly "air-buffer-no-alias" %1, i32 noundef %2) local_unnamed_addr #0 {
  %4 = zext i32 %2 to i64
  %5 = getelementptr inbounds i32, i32 addrspace(1)* %0, i64 %4
  %6 = load i32, i32 addrspace(1)* %5, align 4, !tbaa !35, !alias.scope !39, !noalias !42
  %7 = load i32, i32 addrspace(2)* @_ZL4salt, align 4, !tbaa !35
  %8 = xor i32 %7, %6
  %9 = mul i32 %8, -1640531535
  %10 = add i32 %8, %7
  %11 = add i32 %7, 1013904223
  br label %15

12:                                               ; preds = %34
  %13 = xor i32 %43, %35
  %14 = getelementptr inbounds i32, i32 addrspace(1)* %1, i64 %4
  store i32 %13, i32 addrspace(1)* %14, align 4, !tbaa !35, !alias.scope !42, !noalias !39
  ret void

15:                                               ; preds = %3, %34
  %16 = phi i32 [ 0, %3 ], [ %44, %34 ]
  %17 = phi i32 [ %10, %3 ], [ %43, %34 ]
  %18 = phi i32 [ %9, %3 ], [ %35, %34 ]
  %19 = shl nuw nsw i32 1, %16
  %20 = and i32 %18, %19
  %21 = icmp eq i32 %20, 0
  br i1 %21, label %29, label %22

22:                                               ; preds = %15
  %23 = tail call i32 @llvm.fshl.i32(i32 %18, i32 %18, i32 3)
  %24 = mul i32 %16, %7
  %25 = add i32 %17, %24
  %26 = xor i32 %23, %25
  %27 = lshr i32 %26, 5
  %28 = add i32 %27, %17
  br label %34

29:                                               ; preds = %15
  %30 = mul i32 %18, 1664525
  %31 = add i32 %11, %30
  %32 = shl i32 %31, 7
  %33 = xor i32 %32, %17
  br label %34

34:                                               ; preds = %29, %22
  %35 = phi i32 [ %26, %22 ], [ %31, %29 ]
  %36 = phi i32 [ %28, %22 ], [ %33, %29 ]
  %37 = and i32 %16, 7
  %38 = shl nuw nsw i32 1, %37
  %39 = and i32 %38, %7
  %40 = icmp eq i32 %39, 0
  %41 = mul i32 %36, 3
  %42 = add i32 %41, %16
  %43 = select i1 %40, i32 %36, i32 %42
  %44 = add nuw nsw i32 %16, 1
  %45 = icmp eq i32 %44, 24
  br i1 %45, label %12, label %15, !llvm.loop !44
}

; Function Attrs: mustprogress nofree nosync nounwind readnone willreturn
define <{ <4 x float>, <2 x float> }> @compileVert(i32 noundef %0) local_unnamed_addr #1 {
  %2 = shl i32 %0, 1
  %3 = and i32 %2, 2
  %4 = tail call float @air.convert.f.f32.u.i32(i32 %3) #7
  %5 = insertelement <2 x float> undef, float %4, i64 0
  %6 = and i32 %0, 2
  %7 = tail call float @air.convert.f.f32.u.i32(i32 %6) #7
  %8 = insertelement <2 x float> %5, float %7, i64 1
  %9 = tail call <2 x float> @llvm.fmuladd.v2f32(<2 x float> %8, <2 x float> <float 2.000000e+00, float 2.000000e+00>, <2 x float> <float -1.000000e+00, float -1.000000e+00>)
  %10 = shufflevector <2 x float> %9, <2 x float> poison, <4 x i32> <i32 0, i32 1, i32 undef, i32 undef>
  %11 = shufflevector <4 x float> %10, <4 x float> <float poison, float poison, float 0.000000e+00, float 1.000000e+00>, <4 x i32> <i32 0, i32 1, i32 6, i32 7>
  %12 = insertvalue <{ <4 x float>, <2 x float> }> undef, <4 x float> %11, 0
  %13 = insertvalue <{ <4 x float>, <2 x float> }> %12, <2 x float> %8, 1
  ret <{ <4 x float>, <2 x float> }> %13
}

; Function Attrs: mustprogress nofree nosync nounwind readnone willreturn
declare float @air.convert.f.f32.u.i32(i32) local_unnamed_addr #2

; Function Attrs: mustprogress nocallback nofree nosync nounwind readnone speculatable willreturn
declare <2 x float> @llvm.fmuladd.v2f32(<2 x float>, <2 x float>, <2 x float>) #3

; Function Attrs: mustprogress nofree nosync nounwind readonly willreturn
define <4 x float> @compileFrag(<4 x float> %0, <2 x float> %1) local_unnamed_addr #4 {
  %3 = load i32, i32 addrspace(2)* @_ZL4salt, align 4, !tbaa !35
  %4 = and i32 %3, 65535
  %5 = tail call float @air.convert.f.f32.u.i32(i32 %4) #7
  %6 = fmul float %5, 0x3F1A36E2E0000000
  %7 = tail call float @llvm.fmuladd.f32(float %6, float 0x3F847AE140000000, float 1.750000e+00)
  %8 = insertelement <2 x float> <float poison, float 1.250000e+00>, float %7, i64 0
  %9 = fneg <2 x float> %8
  %10 = tail call <2 x float> @llvm.fmuladd.v2f32(<2 x float> %1, <2 x float> <float 2.500000e+00, float 2.500000e+00>, <2 x float> %9)
  %11 = and i32 %3, 15
  %12 = or i32 %11, 64
  br label %13

13:                                               ; preds = %2, %28
  %14 = phi <2 x float> [ zeroinitializer, %2 ], [ %25, %28 ]
  %15 = phi i32 [ 0, %2 ], [ %29, %28 ]
  %16 = extractelement <2 x float> %14, i64 0
  %17 = extractelement <2 x float> %14, i64 1
  %18 = fneg float %17
  %19 = fmul float %17, %18
  %20 = tail call float @llvm.fmuladd.f32(float %16, float %16, float %19)
  %21 = insertelement <2 x float> undef, float %20, i64 0
  %22 = fmul float %16, 2.000000e+00
  %23 = fmul float %17, %22
  %24 = insertelement <2 x float> %21, float %23, i64 1
  %25 = fadd <2 x float> %10, %24
  %26 = tail call float @air.dot.v2f32(<2 x float> %25, <2 x float> %25) #7
  %27 = fcmp ogt float %26, 4.000000e+00
  br i1 %27, label %31, label %28

28:                                               ; preds = %13
  %29 = add nuw nsw i32 %15, 1
  %30 = icmp eq i32 %29, %12
  br i1 %30, label %31, label %13, !llvm.loop !46

31:                                               ; preds = %13, %28
  %32 = phi i32 [ %15, %13 ], [ %12, %28 ]
  %33 = tail call float @air.convert.f.f32.u.i32(i32 %32) #7
  %34 = fdiv float %33, 8.000000e+01
  %35 = insertelement <3 x float> poison, float %34, i64 0
  %36 = shufflevector <3 x float> %35, <3 x float> poison, <3 x i32> zeroinitializer
  %37 = fadd <3 x float> %36, <float 0.000000e+00, float 0x3FD51EB860000000, float 0x3FE570A3E0000000>
  %38 = insertelement <3 x float> poison, float %6, i64 0
  %39 = shufflevector <3 x float> %38, <3 x float> poison, <3 x i32> zeroinitializer
  %40 = fadd <3 x float> %39, %37
  %41 = fmul <3 x float> %40, <float 0x401921E500000000, float 0x401921E500000000, float 0x401921E500000000>
  %42 = tail call <3 x float> @air.cos.v3f32(<3 x float> %41) #7
  %43 = tail call <3 x float> @llvm.fmuladd.v3f32(<3 x float> %42, <3 x float> <float 5.000000e-01, float 5.000000e-01, float 5.000000e-01>, <3 x float> <float 5.000000e-01, float 5.000000e-01, float 5.000000e-01>)
  %44 = shufflevector <3 x float> %43, <3 x float> poison, <4 x i32> <i32 0, i32 1, i32 2, i32 undef>
  %45 = insertelement <4 x float> %44, float 1.000000e+00, i64 3
  ret <4 x float> %45
}

; Function Attrs: mustprogress nocallback nofree nosync nounwind readnone speculatable willreturn
declare float @llvm.fmuladd.f32(float, float, float) #3

; Function Attrs: mustprogress nocallback nofree nosync nounwind readnone speculatable willreturn
declare <3 x float> @llvm.fmuladd.v3f32(<3 x float>, <3 x float>, <3 x float>) #3

; Function Attrs: mustprogress nofree nosync nounwind readnone willreturn
declare float @air.dot.v2f32(<2 x float>, <2 x float>) local_unnamed_addr #2

; Function Attrs: mustprogress nofree nosync nounwind readnone willreturn
declare <3 x float> @air.cos.v3f32(<3 x float>) local_unnamed_addr #2

; Function Attrs: mustprogress nofree norecurse nosync nounwind willreturn writeonly
define internal void @_GLOBAL__sub_I_compile.metal() #5 section "air.static_init" {
  %1 = load i32, i32 addrspace(2)* @_Z4salt.MTL_FC_INIT_0_j, align 4, !tbaa !35
  store i32 %1, i32 addrspace(2)* @_ZL4salt, align 4, !tbaa !35
  ret void
}

; Function Attrs: nocallback nofree nosync nounwind readnone speculatable willreturn
declare i32 @llvm.fshl.i32(i32, i32, i32) #6

attributes #0 = { mustprogress nofree nosync nounwind "frame-pointer"="all" "min-legal-vector-width"="0" "no-builtins" "no-trapping-math"="true" "stack-protector-buffer-size"="8" }
attributes #1 = { mustprogress nofree nosync nounwind readnone willreturn "frame-pointer"="all" "min-legal-vector-width"="0" "no-builtins" "no-trapping-math"="true" "stack-protector-buffer-size"="8" }
attributes #2 = { mustprogress nofree nosync nounwind readnone willreturn }
attributes #3 = { mustprogress nocallback nofree nosync nounwind readnone speculatable willreturn }
attributes #4 = { mustprogress nofree nosync nounwind readonly willreturn "frame-pointer"="all" "min-legal-vector-width"="128" "no-builtins" "no-trapping-math"="true" "stack-protector-buffer-size"="8" }
attributes #5 = { mustprogress nofree norecurse nosync nounwind willreturn writeonly "frame-pointer"="all" "min-legal-vector-width"="0" "no-builtins" "no-trapping-math"="true" "stack-protector-buffer-size"="8" }
attributes #6 = { nocallback nofree nosync nounwind readnone speculatable willreturn }
attributes #7 = { nounwind readnone willreturn }

!llvm.module.flags = !{!0, !1, !2, !3, !4, !5, !6, !7, !8}
!air.kernel = !{!9}
!air.vertex = !{!15}
!air.fragment = !{!21}
!air.compile_options = !{!27, !28, !29}
!air.function_constants = !{!30}
!llvm.ident = !{!31}
!air.version = !{!32}
!air.language_version = !{!33}
!air.source_file_name = !{!34}

!0 = !{i32 2, !"SDK Version", [2 x i32] [i32 26, i32 5]}
!1 = !{i32 1, !"wchar_size", i32 4}
!2 = !{i32 7, !"frame-pointer", i32 2}
!3 = !{i32 7, !"air.max_device_buffers", i32 31}
!4 = !{i32 7, !"air.max_constant_buffers", i32 31}
!5 = !{i32 7, !"air.max_threadgroup_buffers", i32 31}
!6 = !{i32 7, !"air.max_textures", i32 128}
!7 = !{i32 7, !"air.max_read_write_textures", i32 8}
!8 = !{i32 7, !"air.max_samplers", i32 16}
!9 = !{void (i32 addrspace(1)*, i32 addrspace(1)*, i32)* @compileKernel, !10, !11}
!10 = !{}
!11 = !{!12, !13, !14}
!12 = !{i32 0, !"air.buffer", !"air.location_index", i32 0, i32 1, !"air.read", !"air.address_space", i32 1, !"air.arg_type_size", i32 4, !"air.arg_type_align_size", i32 4, !"air.arg_type_name", !"uint", !"air.arg_name", !"in"}
!13 = !{i32 1, !"air.buffer", !"air.location_index", i32 1, i32 1, !"air.read_write", !"air.address_space", i32 1, !"air.arg_type_size", i32 4, !"air.arg_type_align_size", i32 4, !"air.arg_type_name", !"uint", !"air.arg_name", !"out"}
!14 = !{i32 2, !"air.thread_position_in_grid", !"air.arg_type_name", !"uint", !"air.arg_name", !"i"}
!15 = !{<{ <4 x float>, <2 x float> }> (i32)* @compileVert, !16, !19}
!16 = !{!17, !18}
!17 = !{!"air.position", !"air.arg_type_name", !"float4", !"air.arg_name", !"pos"}
!18 = !{!"air.vertex_output", !"generated(2uvDv2_f)", !"air.arg_type_name", !"float2", !"air.arg_name", !"uv"}
!19 = !{!20}
!20 = !{i32 0, !"air.vertex_id", !"air.arg_type_name", !"uint", !"air.arg_name", !"id"}
!21 = !{<4 x float> (<4 x float>, <2 x float>)* @compileFrag, !22, !24}
!22 = !{!23}
!23 = !{!"air.render_target", i32 0, i32 0, !"air.arg_type_name", !"float4"}
!24 = !{!25, !26}
!25 = !{i32 0, !"air.position", !"air.center", !"air.no_perspective", !"air.arg_type_name", !"float4", !"air.arg_name", !"pos", !"air.arg_unused"}
!26 = !{i32 1, !"air.fragment_input", !"generated(2uvDv2_f)", !"air.center", !"air.perspective", !"air.arg_type_name", !"float2", !"air.arg_name", !"uv"}
!27 = !{!"air.compile.denorms_disable"}
!28 = !{!"air.compile.fast_math_disable"}
!29 = !{!"air.compile.framebuffer_fetch_enable"}
!30 = !{i32 addrspace(2)* @_Z4salt.MTL_FC_INIT_0_j, !"uint", !"salt", i32 0}
!31 = !{!"Apple metal version 32023.883 (metalfe-32023.883)"}
!32 = !{i32 2, i32 8, i32 0}
!33 = !{!"Metal", i32 3, i32 2, i32 0}
!34 = !{!"/Users/ike/Downloads/air-corpus-r3/src/metaltest/compile.metal"}
!35 = !{!36, !36, i64 0}
!36 = !{!"int", !37, i64 0}
!37 = !{!"omnipotent char", !38, i64 0}
!38 = !{!"Simple C++ TBAA"}
!39 = !{!40}
!40 = distinct !{!40, !41, !"air-alias-scope-arg(0)"}
!41 = distinct !{!41, !"air-alias-scopes(compileKernel)"}
!42 = !{!43}
!43 = distinct !{!43, !41, !"air-alias-scope-arg(1)"}
!44 = distinct !{!44, !45}
!45 = !{!"llvm.loop.mustprogress"}
!46 = distinct !{!46, !45}
