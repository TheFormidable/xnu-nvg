source_filename = "argbuf_phi.metal"
target datalayout = "e-p:64:64:64-i1:8:8-i8:8:8-i16:16:16-i32:32:32-i64:64:64-f32:32:32-f64:64:64-v16:16:16-v24:32:32-v32:32:32-v48:64:64-v64:64:64-v96:128:128-v128:128:128-v192:256:256-v256:256:256-v512:512:512-v1024:1024:1024-n8:16:32"
target triple = "air64_v28-apple-macosx26.0.0"

%struct.K = type { <4 x float> }
%struct.Mat = type { %"struct.metal::texture2d", %"struct.metal::sampler", %"struct.metal::texture2d" }
%"struct.metal::sampler" = type { ptr addrspace(2) }
%"struct.metal::texture2d" = type { ptr addrspace(1) }

; Function Attrs: convergent mustprogress nofree nounwind willreturn memory(read)
define <4 x float> @argbuf_phi(<4 x float> noundef %0, ptr addrspace(2) nocapture noundef readonly align 8 dereferenceable(24) "air-buffer-no-alias" %1, ptr addrspace(2) nocapture noundef readonly align 16 dereferenceable(16) "air-buffer-no-alias" %2) local_unnamed_addr #0 {
  %4 = getelementptr inbounds %struct.K, ptr addrspace(2) %2, i64 0, i32 0
  %5 = load <4 x float>, ptr addrspace(2) %4, align 16, !alias.scope !28, !noalias !31
  %6 = fmul fast <4 x float> %5, %0
  %7 = shufflevector <4 x float> %6, <4 x float> poison, <2 x i32> <i32 0, i32 1>
  %8 = extractelement <4 x float> %5, i64 2
  %9 = fcmp fast ogt float %8, 0.000000e+00
  %10 = getelementptr inbounds %struct.Mat, ptr addrspace(2) %1, i64 0, i32 1, i32 0
  %11 = load ptr addrspace(2), ptr addrspace(2) %10, align 8
  br i1 %9, label %12, label %25

12:                                               ; preds = %3
  %13 = getelementptr inbounds %struct.Mat, ptr addrspace(2) %1, i64 0, i32 0, i32 0
  %14 = load ptr addrspace(1), ptr addrspace(2) %13, align 8, !tbaa !33, !alias.scope !31, !noalias !28
  %15 = tail call { <4 x float>, i8 } @air.sample_texture_2d.v4f32(ptr addrspace(1) nocapture readonly %14, ptr addrspace(2) nocapture readonly %11, <2 x float> %7, i1 true, <2 x i32> zeroinitializer, i1 false, float 0.000000e+00, float 0.000000e+00, i32 0) #4
  %16 = extractvalue { <4 x float>, i8 } %15, 0
  %17 = extractelement <4 x float> %16, i64 0
  %18 = fadd fast <2 x float> %7, splat (float 0x3FC99999A0000000)
  %19 = tail call { <4 x float>, i8 } @air.sample_texture_2d.v4f32(ptr addrspace(1) nocapture readonly %14, ptr addrspace(2) nocapture readonly %11, <2 x float> %18, i1 true, <2 x i32> zeroinitializer, i1 false, float 0.000000e+00, float 0.000000e+00, i32 0) #4
  %20 = extractvalue { <4 x float>, i8 } %19, 0
  %21 = extractelement <4 x float> %20, i64 0
  %22 = fadd fast float %21, %17
  %23 = shufflevector <4 x float> %5, <4 x float> undef, <2 x i32> <i32 3, i32 3>
  %24 = fmul fast <2 x float> %7, %23
  br label %33

25:                                               ; preds = %3
  %26 = getelementptr inbounds %struct.Mat, ptr addrspace(2) %1, i64 0, i32 2, i32 0
  %27 = load ptr addrspace(1), ptr addrspace(2) %26, align 8, !tbaa !33, !alias.scope !31, !noalias !28
  %28 = tail call { <4 x float>, i8 } @air.sample_texture_2d.v4f32(ptr addrspace(1) nocapture readonly %27, ptr addrspace(2) nocapture readonly %11, <2 x float> %7, i1 true, <2 x i32> zeroinitializer, i1 false, float 0.000000e+00, float 0.000000e+00, i32 0) #4
  %29 = extractvalue { <4 x float>, i8 } %28, 0
  %30 = extractelement <4 x float> %29, i64 2
  %31 = getelementptr inbounds %struct.Mat, ptr addrspace(2) %1, i64 0, i32 0, i32 0
  %32 = load ptr addrspace(1), ptr addrspace(2) %31, align 8, !tbaa !33, !alias.scope !31, !noalias !28
  br label %33

33:                                               ; preds = %25, %12
  %34 = phi ptr addrspace(1) [ %14, %12 ], [ %32, %25 ]
  %35 = phi float [ %22, %12 ], [ %30, %25 ]
  %36 = phi <2 x float> [ %24, %12 ], [ %7, %25 ]
  %37 = tail call { <4 x float>, i8 } @air.sample_texture_2d.v4f32(ptr addrspace(1) nocapture readonly %34, ptr addrspace(2) nocapture readonly %11, <2 x float> %36, i1 true, <2 x i32> zeroinitializer, i1 false, float 0.000000e+00, float 0.000000e+00, i32 0) #4
  %38 = extractvalue { <4 x float>, i8 } %37, 0
  %39 = extractelement <4 x float> %38, i64 1
  %40 = fadd fast float %39, %35
  %41 = insertelement <4 x float> undef, float %40, i64 0
  %42 = shufflevector <2 x float> %36, <2 x float> poison, <4 x i32> <i32 0, i32 1, i32 poison, i32 poison>
  %43 = shufflevector <4 x float> %41, <4 x float> %42, <4 x i32> <i32 0, i32 4, i32 5, i32 poison>
  %44 = tail call i32 @air.get_width_texture_2d(ptr addrspace(1) nocapture readonly %34, i32 0) #5
  %45 = tail call fast float @air.convert.f.f32.u.i32(i32 %44) #6
  %46 = insertelement <4 x float> %43, float %45, i64 3
  ret <4 x float> %46
}

; Function Attrs: mustprogress nofree nosync nounwind willreturn memory(none)
declare float @air.convert.f.f32.u.i32(i32) local_unnamed_addr #1

; Function Attrs: convergent mustprogress nofree nounwind willreturn memory(argmem: read)
declare { <4 x float>, i8 } @air.sample_texture_2d.v4f32(ptr addrspace(1) nocapture readonly, ptr addrspace(2) nocapture readonly, <2 x float>, i1, <2 x i32>, i1, float, float, i32) local_unnamed_addr #2

; Function Attrs: mustprogress nofree nounwind willreturn memory(argmem: read)
declare i32 @air.get_width_texture_2d(ptr addrspace(1) nocapture readonly, i32) local_unnamed_addr #3

attributes #0 = { convergent mustprogress nofree nounwind willreturn memory(read) "approx-func-fp-math"="true" "frame-pointer"="all" "min-legal-vector-width"="128" "no-builtins" "no-infs-fp-math"="true" "no-nans-fp-math"="true" "no-signed-zeros-fp-math"="true" "no-trapping-math"="true" "stack-protector-buffer-size"="8" "unsafe-fp-math"="true" }
attributes #1 = { mustprogress nofree nosync nounwind willreturn memory(none) }
attributes #2 = { convergent mustprogress nofree nounwind willreturn memory(argmem: read) }
attributes #3 = { mustprogress nofree nounwind willreturn memory(argmem: read) }
attributes #4 = { convergent nounwind willreturn memory(argmem: read) }
attributes #5 = { nounwind willreturn memory(argmem: read) }
attributes #6 = { nounwind willreturn memory(none) }

!llvm.module.flags = !{!0, !1, !2, !3, !4, !5, !6, !7, !8}
!air.fragment = !{!9}
!air.compile_options = !{!21, !22, !23}
!llvm.ident = !{!24}
!air.version = !{!25}
!air.language_version = !{!26}
!air.source_file_name = !{!27}

!0 = !{i32 2, !"SDK Version", [2 x i32] [i32 26, i32 2]}
!1 = !{i32 1, !"wchar_size", i32 4}
!2 = !{i32 7, !"frame-pointer", i32 2}
!3 = !{i32 7, !"air.max_device_buffers", i32 31}
!4 = !{i32 7, !"air.max_constant_buffers", i32 31}
!5 = !{i32 7, !"air.max_threadgroup_buffers", i32 31}
!6 = !{i32 7, !"air.max_textures", i32 128}
!7 = !{i32 7, !"air.max_read_write_textures", i32 8}
!8 = !{i32 7, !"air.max_samplers", i32 16}
!9 = !{ptr @argbuf_phi, !10, !12}
!10 = !{!11}
!11 = !{!"air.render_target", i32 0, i32 0, !"air.arg_type_name", !"float4"}
!12 = !{!13, !14, !19}
!13 = !{i32 0, !"air.position", !"air.center", !"air.no_perspective", !"air.arg_type_name", !"float4", !"air.arg_name", !"p"}
!14 = !{i32 1, !"air.indirect_buffer", !"air.buffer_size", i32 24, !"air.location_index", i32 0, i32 1, !"air.read", !"air.address_space", i32 2, !"air.struct_type_info", !15, !"air.arg_type_size", i32 24, !"air.arg_type_align_size", i32 8, !"air.arg_type_name", !"Mat", !"air.arg_name", !"m"}
!15 = !{i32 0, i32 8, i32 0, !"texture2d<float, sample>", !"t", !"air.indirect_argument", !16, i32 8, i32 8, i32 0, !"sampler", !"s", !"air.indirect_argument", !17, i32 16, i32 8, i32 0, !"texture2d<float, sample>", !"u", !"air.indirect_argument", !18}
!16 = !{i32 0, !"air.texture", !"air.location_index", i32 0, i32 1, !"air.sample", !"air.arg_type_name", !"texture2d<float, sample>", !"air.arg_name", !"t"}
!17 = !{i32 1, !"air.sampler", !"air.location_index", i32 1, i32 1, !"air.arg_type_name", !"sampler", !"air.arg_name", !"s"}
!18 = !{i32 2, !"air.texture", !"air.location_index", i32 2, i32 1, !"air.sample", !"air.arg_type_name", !"texture2d<float, sample>", !"air.arg_name", !"u"}
!19 = !{i32 2, !"air.buffer", !"air.buffer_size", i32 16, !"air.location_index", i32 1, i32 1, !"air.read", !"air.address_space", i32 2, !"air.struct_type_info", !20, !"air.arg_type_size", i32 16, !"air.arg_type_align_size", i32 16, !"air.arg_type_name", !"K", !"air.arg_name", !"c"}
!20 = !{i32 0, i32 16, i32 0, !"float4", !"k"}
!21 = !{!"air.compile.denorms_disable"}
!22 = !{!"air.compile.fast_math_enable"}
!23 = !{!"air.compile.framebuffer_fetch_enable"}
!24 = !{!"Apple metal version 32023.864 (metalfe-32023.864)"}
!25 = !{i32 2, i32 8, i32 0}
!26 = !{!"Metal", i32 3, i32 2, i32 0}
!27 = !{!"argbuf_phi.metal"}
!28 = !{!29}
!29 = distinct !{!29, !30, !"air-alias-scope-arg(2)"}
!30 = distinct !{!30, !"air-alias-scopes(argbuf_phi)"}
!31 = !{!32}
!32 = distinct !{!32, !30, !"air-alias-scope-arg(1)"}
!33 = !{!34, !35, i64 0}
!34 = !{!"_ZTSN5metal9texture2dIfLNS_6accessE0ELNS_16memory_coherenceE0EvEE", !35, i64 0}
!35 = !{!"__metal_texture_2d_t", !36, i64 0}
!36 = !{!"omnipotent char", !37, i64 0}
!37 = !{!"Simple C++ TBAA"}
