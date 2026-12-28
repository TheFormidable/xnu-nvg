source_filename = "argbuf_phi2.metal"
target datalayout = "e-p:64:64:64-i1:8:8-i8:8:8-i16:16:16-i32:32:32-i64:64:64-f32:32:32-f64:64:64-v16:16:16-v24:32:32-v32:32:32-v48:64:64-v64:64:64-v96:128:128-v128:128:128-v192:256:256-v256:256:256-v512:512:512-v1024:1024:1024-n8:16:32"
target triple = "air64_v28-apple-macosx26.0.0"

%struct.K = type { <4 x float>, i32, [12 x i8] }
%struct.Mat = type <{ [8 x <4 x float>], %"struct.metal::texture2d", %"struct.metal::sampler", %"struct.metal::texture2d", [8 x i8] }>
%"struct.metal::sampler" = type { ptr addrspace(2) }
%"struct.metal::texture2d" = type { ptr addrspace(1) }

; Function Attrs: mustprogress nofree nounwind willreturn memory(read)
define <4 x float> @argbuf_phi_query(<4 x float> noundef %0, ptr addrspace(2) nocapture noundef readonly align 16 dereferenceable(152) "air-buffer-no-alias" %1, ptr addrspace(2) nocapture noundef readonly align 16 dereferenceable(32) "air-buffer-no-alias" %2) local_unnamed_addr #0 {
  %4 = getelementptr inbounds %struct.K, ptr addrspace(2) %2, i64 0, i32 0
  %5 = load <4 x float>, ptr addrspace(2) %4, align 16, !alias.scope !30, !noalias !33
  %6 = extractelement <4 x float> %5, i64 2
  %7 = fcmp fast ogt float %6, 0.000000e+00
  br i1 %7, label %8, label %15

8:                                                ; preds = %3
  %9 = getelementptr inbounds %struct.Mat, ptr addrspace(2) %1, i64 0, i32 1, i32 0
  %10 = load ptr addrspace(1), ptr addrspace(2) %9, align 16, !tbaa !35, !alias.scope !33, !noalias !30
  %11 = tail call i32 @air.get_width_texture_2d(ptr addrspace(1) nocapture readonly %10, i32 0) #7
  %12 = tail call fast float @air.convert.f.f32.u.i32(i32 %11) #8
  %13 = extractelement <4 x float> %5, i64 0
  %14 = fmul fast float %12, %13
  br label %22

15:                                               ; preds = %3
  %16 = getelementptr inbounds %struct.Mat, ptr addrspace(2) %1, i64 0, i32 3, i32 0
  %17 = load ptr addrspace(1), ptr addrspace(2) %16, align 16, !tbaa !35, !alias.scope !33, !noalias !30
  %18 = tail call i32 @air.get_height_texture_2d(ptr addrspace(1) nocapture readonly %17, i32 0) #7
  %19 = tail call fast float @air.convert.f.f32.u.i32(i32 %18) #8
  %20 = getelementptr inbounds %struct.Mat, ptr addrspace(2) %1, i64 0, i32 1, i32 0
  %21 = load ptr addrspace(1), ptr addrspace(2) %20, align 16, !tbaa !35, !alias.scope !33, !noalias !30
  br label %22

22:                                               ; preds = %15, %8
  %23 = phi ptr addrspace(1) [ %10, %8 ], [ %21, %15 ]
  %24 = phi float [ %14, %8 ], [ %19, %15 ]
  %25 = insertelement <4 x float> undef, float %24, i64 0
  %26 = tail call i32 @air.get_height_texture_2d(ptr addrspace(1) nocapture readonly %23, i32 0) #7
  %27 = tail call fast float @air.convert.f.f32.u.i32(i32 %26) #8
  %28 = insertelement <4 x float> %25, float %27, i64 1
  %29 = shufflevector <4 x float> %28, <4 x float> %0, <4 x i32> <i32 0, i32 1, i32 4, i32 5>
  ret <4 x float> %29
}

; Function Attrs: mustprogress nofree nosync nounwind willreturn memory(none)
declare float @air.convert.f.f32.u.i32(i32) local_unnamed_addr #1

; Function Attrs: convergent nofree nounwind memory(read)
define <4 x float> @argbuf_byval(<4 x float> noundef %0, ptr addrspace(2) nocapture noundef readonly align 16 dereferenceable(152) "air-buffer-no-alias" %1, ptr addrspace(2) nocapture noundef readonly align 16 dereferenceable(32) "air-buffer-no-alias" %2) local_unnamed_addr #2 {
  %4 = alloca %struct.Mat, align 16
  %5 = bitcast ptr %4 to ptr
  call void @llvm.lifetime.start.p0(i64 160, ptr nonnull %5) #9
  %6 = getelementptr inbounds %struct.K, ptr addrspace(2) %2, i64 0, i32 0
  %7 = load <4 x float>, ptr addrspace(2) %6, align 16, !alias.scope !40, !noalias !43
  %8 = shufflevector <4 x float> %7, <4 x float> undef, <4 x i32> <i32 3, i32 3, i32 3, i32 3>
  br label %79

9:                                                ; preds = %79
  %10 = getelementptr inbounds %struct.Mat, ptr addrspace(2) %1, i64 0, i32 1
  %11 = bitcast ptr addrspace(2) %10 to ptr addrspace(2)
  %12 = load i64, ptr addrspace(2) %11, align 16, !alias.scope !43, !noalias !40
  %13 = getelementptr inbounds %struct.Mat, ptr addrspace(2) %1, i64 0, i32 2
  %14 = bitcast ptr addrspace(2) %13 to ptr addrspace(2)
  %15 = load i64, ptr addrspace(2) %14, align 8, !tbaa !45, !alias.scope !43, !noalias !40
  %16 = getelementptr inbounds %struct.Mat, ptr addrspace(2) %1, i64 0, i32 3
  %17 = bitcast ptr addrspace(2) %16 to ptr addrspace(2)
  %18 = load i64, ptr addrspace(2) %17, align 16, !alias.scope !43, !noalias !40
  %19 = getelementptr inbounds %struct.Mat, ptr %4, i64 0, i32 0, i64 0
  %20 = load <4 x float>, ptr %19, align 16
  %21 = getelementptr inbounds %struct.Mat, ptr %4, i64 0, i32 0, i64 1
  %22 = load <4 x float>, ptr %21, align 16
  %23 = getelementptr inbounds %struct.Mat, ptr %4, i64 0, i32 0, i64 2
  %24 = load <4 x float>, ptr %23, align 16
  %25 = getelementptr inbounds %struct.Mat, ptr %4, i64 0, i32 0, i64 3
  %26 = load <4 x float>, ptr %25, align 16
  %27 = getelementptr inbounds %struct.Mat, ptr %4, i64 0, i32 0, i64 4
  %28 = load <4 x float>, ptr %27, align 16
  %29 = getelementptr inbounds %struct.Mat, ptr %4, i64 0, i32 0, i64 5
  %30 = load <4 x float>, ptr %29, align 16
  %31 = getelementptr inbounds %struct.Mat, ptr %4, i64 0, i32 0, i64 6
  %32 = load <4 x float>, ptr %31, align 16
  %33 = getelementptr inbounds %struct.Mat, ptr %4, i64 0, i32 0, i64 7
  %34 = load <4 x float>, ptr %33, align 16
  %35 = inttoptr i64 %12 to ptr addrspace(1)
  %36 = inttoptr i64 %15 to ptr addrspace(2)
  %37 = inttoptr i64 %18 to ptr addrspace(1)
  %38 = getelementptr inbounds %struct.Mat, ptr %4, i64 0, i32 4, i64 0
  %39 = load i8, ptr %38, align 8
  %40 = getelementptr inbounds %struct.Mat, ptr %4, i64 0, i32 4, i64 1
  %41 = load i8, ptr %40, align 1
  %42 = getelementptr inbounds %struct.Mat, ptr %4, i64 0, i32 4, i64 2
  %43 = load i8, ptr %42, align 2
  %44 = getelementptr inbounds %struct.Mat, ptr %4, i64 0, i32 4, i64 3
  %45 = load i8, ptr %44, align 1
  %46 = getelementptr inbounds %struct.Mat, ptr %4, i64 0, i32 4, i64 4
  %47 = load i8, ptr %46, align 4
  %48 = getelementptr inbounds %struct.Mat, ptr %4, i64 0, i32 4, i64 5
  %49 = load i8, ptr %48, align 1
  %50 = getelementptr inbounds %struct.Mat, ptr %4, i64 0, i32 4, i64 6
  %51 = load i8, ptr %50, align 2
  %52 = getelementptr inbounds %struct.Mat, ptr %4, i64 0, i32 4, i64 7
  %53 = load i8, ptr %52, align 1
  %54 = fmul fast <4 x float> %7, %0
  %55 = shufflevector <4 x float> %54, <4 x float> poison, <2 x i32> <i32 0, i32 1>
  %56 = getelementptr inbounds %struct.K, ptr addrspace(2) %2, i64 0, i32 1
  %57 = load i32, ptr addrspace(2) %56, align 16, !tbaa !47, !alias.scope !40, !noalias !43
  %58 = add i32 %57, 1
  %59 = insertvalue [8 x <4 x float>] poison, <4 x float> %20, 0
  %60 = insertvalue [8 x <4 x float>] %59, <4 x float> %22, 1
  %61 = insertvalue [8 x <4 x float>] %60, <4 x float> %24, 2
  %62 = insertvalue [8 x <4 x float>] %61, <4 x float> %26, 3
  %63 = insertvalue [8 x <4 x float>] %62, <4 x float> %28, 4
  %64 = insertvalue [8 x <4 x float>] %63, <4 x float> %30, 5
  %65 = insertvalue [8 x <4 x float>] %64, <4 x float> %32, 6
  %66 = insertvalue [8 x <4 x float>] %65, <4 x float> %34, 7
  %67 = insertvalue %"struct.metal::texture2d" poison, ptr addrspace(1) %35, 0
  %68 = insertvalue %"struct.metal::sampler" poison, ptr addrspace(2) %36, 0
  %69 = insertvalue %"struct.metal::texture2d" poison, ptr addrspace(1) %37, 0
  %70 = insertvalue [8 x i8] poison, i8 %39, 0
  %71 = insertvalue [8 x i8] %70, i8 %41, 1
  %72 = insertvalue [8 x i8] %71, i8 %43, 2
  %73 = insertvalue [8 x i8] %72, i8 %45, 3
  %74 = insertvalue [8 x i8] %73, i8 %47, 4
  %75 = insertvalue [8 x i8] %74, i8 %49, 5
  %76 = insertvalue [8 x i8] %75, i8 %51, 6
  %77 = insertvalue [8 x i8] %76, i8 %53, 7
  %78 = tail call fast fastcc <4 x float> @_ZL5shade3MatDv2_fj([8 x <4 x float>] %66, %"struct.metal::texture2d" %67, %"struct.metal::sampler" %68, %"struct.metal::texture2d" %69, [8 x i8] %77, <2 x float> noundef %55, i32 noundef %58) #10
  call void @llvm.lifetime.end.p0(i64 160, ptr nonnull %5) #9
  ret <4 x float> %78

79:                                               ; preds = %79, %3
  %80 = phi i32 [ 0, %3 ], [ %86, %79 ]
  %81 = zext i32 %80 to i64
  %82 = getelementptr inbounds %struct.Mat, ptr addrspace(2) %1, i64 0, i32 0, i64 %81
  %83 = load <4 x float>, ptr addrspace(2) %82, align 16, !tbaa !50, !alias.scope !43, !noalias !40
  %84 = fmul fast <4 x float> %83, %8
  %85 = getelementptr inbounds %struct.Mat, ptr %4, i64 0, i32 0, i64 %81
  store <4 x float> %84, ptr %85, align 16, !tbaa !50
  %86 = add nuw nsw i32 %80, 1
  %87 = icmp eq i32 %86, 8
  br i1 %87, label %9, label %79, !llvm.loop !51
}

; Function Attrs: convergent mustprogress nofree noinline nounwind willreturn memory(read)
define internal fastcc <4 x float> @_ZL5shade3MatDv2_fj([8 x <4 x float>] %0, %"struct.metal::texture2d" %1, %"struct.metal::sampler" %2, %"struct.metal::texture2d" %3, [8 x i8] %4, <2 x float> noundef %5, i32 noundef %6) unnamed_addr #3 {
  %8 = alloca %struct.Mat, align 16
  %9 = extractvalue [8 x <4 x float>] %0, 0
  %10 = getelementptr inbounds %struct.Mat, ptr %8, i64 0, i32 0, i64 0
  store <4 x float> %9, ptr %10, align 16
  %11 = extractvalue [8 x <4 x float>] %0, 1
  %12 = getelementptr inbounds %struct.Mat, ptr %8, i64 0, i32 0, i64 1
  store <4 x float> %11, ptr %12, align 16
  %13 = extractvalue [8 x <4 x float>] %0, 2
  %14 = getelementptr inbounds %struct.Mat, ptr %8, i64 0, i32 0, i64 2
  store <4 x float> %13, ptr %14, align 16
  %15 = extractvalue [8 x <4 x float>] %0, 3
  %16 = getelementptr inbounds %struct.Mat, ptr %8, i64 0, i32 0, i64 3
  store <4 x float> %15, ptr %16, align 16
  %17 = extractvalue [8 x <4 x float>] %0, 4
  %18 = getelementptr inbounds %struct.Mat, ptr %8, i64 0, i32 0, i64 4
  store <4 x float> %17, ptr %18, align 16
  %19 = extractvalue [8 x <4 x float>] %0, 5
  %20 = getelementptr inbounds %struct.Mat, ptr %8, i64 0, i32 0, i64 5
  store <4 x float> %19, ptr %20, align 16
  %21 = extractvalue [8 x <4 x float>] %0, 6
  %22 = getelementptr inbounds %struct.Mat, ptr %8, i64 0, i32 0, i64 6
  store <4 x float> %21, ptr %22, align 16
  %23 = extractvalue [8 x <4 x float>] %0, 7
  %24 = getelementptr inbounds %struct.Mat, ptr %8, i64 0, i32 0, i64 7
  store <4 x float> %23, ptr %24, align 16
  %25 = extractvalue %"struct.metal::texture2d" %1, 0
  %26 = extractvalue %"struct.metal::sampler" %2, 0
  %27 = extractvalue %"struct.metal::texture2d" %3, 0
  %28 = tail call { <4 x float>, i8 } @air.sample_texture_2d.v4f32(ptr addrspace(1) nocapture readonly %25, ptr addrspace(2) nocapture readonly %26, <2 x float> %5, i1 true, <2 x i32> zeroinitializer, i1 false, float 0.000000e+00, float 0.000000e+00, i32 0) #11
  %29 = extractvalue { <4 x float>, i8 } %28, 0
  %30 = and i32 %6, 7
  %31 = zext i32 %30 to i64
  %32 = getelementptr inbounds %struct.Mat, ptr %8, i64 0, i32 0, i64 %31
  %33 = load <4 x float>, ptr %32, align 16, !tbaa !50
  %34 = fmul fast <4 x float> %29, %33
  %35 = fmul fast <2 x float> %5, splat (float 2.000000e+00)
  %36 = tail call { <4 x float>, i8 } @air.sample_texture_2d.v4f32(ptr addrspace(1) nocapture readonly %27, ptr addrspace(2) nocapture readonly %26, <2 x float> %35, i1 true, <2 x i32> zeroinitializer, i1 false, float 0.000000e+00, float 0.000000e+00, i32 0) #11
  %37 = extractvalue { <4 x float>, i8 } %36, 0
  %38 = fadd fast <4 x float> %37, %34
  ret <4 x float> %38
}

; Function Attrs: convergent mustprogress nofree nounwind willreturn memory(argmem: read)
declare { <4 x float>, i8 } @air.sample_texture_2d.v4f32(ptr addrspace(1) nocapture readonly, ptr addrspace(2) nocapture readonly, <2 x float>, i1, <2 x i32>, i1, float, float, i32) local_unnamed_addr #4

; Function Attrs: mustprogress nofree nounwind willreturn memory(argmem: read)
declare i32 @air.get_width_texture_2d(ptr addrspace(1) nocapture readonly, i32) local_unnamed_addr #5

; Function Attrs: mustprogress nofree nounwind willreturn memory(argmem: read)
declare i32 @air.get_height_texture_2d(ptr addrspace(1) nocapture readonly, i32) local_unnamed_addr #5

; Function Attrs: nocallback nofree nosync nounwind willreturn memory(argmem: readwrite)
declare void @llvm.lifetime.start.p0(i64 immarg, ptr nocapture) #6

; Function Attrs: nocallback nofree nosync nounwind willreturn memory(argmem: readwrite)
declare void @llvm.lifetime.end.p0(i64 immarg, ptr nocapture) #6

attributes #0 = { mustprogress nofree nounwind willreturn memory(read) "approx-func-fp-math"="true" "frame-pointer"="all" "min-legal-vector-width"="128" "no-builtins" "no-infs-fp-math"="true" "no-nans-fp-math"="true" "no-signed-zeros-fp-math"="true" "no-trapping-math"="true" "stack-protector-buffer-size"="8" "unsafe-fp-math"="true" }
attributes #1 = { mustprogress nofree nosync nounwind willreturn memory(none) }
attributes #2 = { convergent nofree nounwind memory(read) "approx-func-fp-math"="true" "frame-pointer"="all" "min-legal-vector-width"="128" "no-builtins" "no-infs-fp-math"="true" "no-nans-fp-math"="true" "no-signed-zeros-fp-math"="true" "no-trapping-math"="true" "stack-protector-buffer-size"="8" "unsafe-fp-math"="true" }
attributes #3 = { convergent mustprogress nofree noinline nounwind willreturn memory(read) "approx-func-fp-math"="true" "frame-pointer"="all" "min-legal-vector-width"="128" "no-builtins" "no-infs-fp-math"="true" "no-nans-fp-math"="true" "no-signed-zeros-fp-math"="true" "no-trapping-math"="true" "stack-protector-buffer-size"="8" "unsafe-fp-math"="true" }
attributes #4 = { convergent mustprogress nofree nounwind willreturn memory(argmem: read) }
attributes #5 = { mustprogress nofree nounwind willreturn memory(argmem: read) }
attributes #6 = { nocallback nofree nosync nounwind willreturn memory(argmem: readwrite) }
attributes #7 = { nounwind willreturn memory(argmem: read) }
attributes #8 = { nounwind willreturn memory(none) }
attributes #9 = { nounwind }
attributes #10 = { convergent nobuiltin "no-builtins" }
attributes #11 = { convergent nounwind willreturn memory(argmem: read) }

!llvm.module.flags = !{!0, !1, !2, !3, !4, !5, !6, !7, !8}
!air.fragment = !{!9, !22}
!air.compile_options = !{!23, !24, !25}
!llvm.ident = !{!26}
!air.version = !{!27}
!air.language_version = !{!28}
!air.source_file_name = !{!29}

!0 = !{i32 2, !"SDK Version", [2 x i32] [i32 26, i32 2]}
!1 = !{i32 1, !"wchar_size", i32 4}
!2 = !{i32 7, !"frame-pointer", i32 2}
!3 = !{i32 7, !"air.max_device_buffers", i32 31}
!4 = !{i32 7, !"air.max_constant_buffers", i32 31}
!5 = !{i32 7, !"air.max_threadgroup_buffers", i32 31}
!6 = !{i32 7, !"air.max_textures", i32 128}
!7 = !{i32 7, !"air.max_read_write_textures", i32 8}
!8 = !{i32 7, !"air.max_samplers", i32 16}
!9 = !{ptr @argbuf_phi_query, !10, !12}
!10 = !{!11}
!11 = !{!"air.render_target", i32 0, i32 0, !"air.arg_type_name", !"float4"}
!12 = !{!13, !14, !20}
!13 = !{i32 0, !"air.position", !"air.center", !"air.no_perspective", !"air.arg_type_name", !"float4", !"air.arg_name", !"p"}
!14 = !{i32 1, !"air.indirect_buffer", !"air.buffer_size", i32 160, !"air.location_index", i32 0, i32 1, !"air.read", !"air.address_space", i32 2, !"air.struct_type_info", !15, !"air.arg_type_size", i32 160, !"air.arg_type_align_size", i32 16, !"air.arg_type_name", !"Mat", !"air.arg_name", !"m"}
!15 = !{i32 0, i32 16, i32 8, !"float4", !"v", !"air.indirect_argument", !16, i32 128, i32 8, i32 0, !"texture2d<float, sample>", !"t", !"air.indirect_argument", !17, i32 136, i32 8, i32 0, !"sampler", !"s", !"air.indirect_argument", !18, i32 144, i32 8, i32 0, !"texture2d<float, sample>", !"u", !"air.indirect_argument", !19}
!16 = !{i32 0, !"air.indirect_constant", !"air.location_index", i32 0, i32 1, !"air.arg_type_name", !"float4", !"air.arg_name", !"v"}
!17 = !{i32 1, !"air.texture", !"air.location_index", i32 8, i32 1, !"air.sample", !"air.arg_type_name", !"texture2d<float, sample>", !"air.arg_name", !"t"}
!18 = !{i32 2, !"air.sampler", !"air.location_index", i32 9, i32 1, !"air.arg_type_name", !"sampler", !"air.arg_name", !"s"}
!19 = !{i32 3, !"air.texture", !"air.location_index", i32 10, i32 1, !"air.sample", !"air.arg_type_name", !"texture2d<float, sample>", !"air.arg_name", !"u"}
!20 = !{i32 2, !"air.buffer", !"air.buffer_size", i32 32, !"air.location_index", i32 1, i32 1, !"air.read", !"air.address_space", i32 2, !"air.struct_type_info", !21, !"air.arg_type_size", i32 32, !"air.arg_type_align_size", i32 16, !"air.arg_type_name", !"K", !"air.arg_name", !"c"}
!21 = !{i32 0, i32 16, i32 0, !"float4", !"k", i32 16, i32 4, i32 0, !"uint", !"i"}
!22 = !{ptr @argbuf_byval, !10, !12}
!23 = !{!"air.compile.denorms_disable"}
!24 = !{!"air.compile.fast_math_enable"}
!25 = !{!"air.compile.framebuffer_fetch_enable"}
!26 = !{!"Apple metal version 32023.864 (metalfe-32023.864)"}
!27 = !{i32 2, i32 8, i32 0}
!28 = !{!"Metal", i32 3, i32 2, i32 0}
!29 = !{!"argbuf_phi2.metal"}
!30 = !{!31}
!31 = distinct !{!31, !32, !"air-alias-scope-arg(2)"}
!32 = distinct !{!32, !"air-alias-scopes(argbuf_phi_query)"}
!33 = !{!34}
!34 = distinct !{!34, !32, !"air-alias-scope-arg(1)"}
!35 = !{!36, !37, i64 0}
!36 = !{!"_ZTSN5metal9texture2dIfLNS_6accessE0ELNS_16memory_coherenceE0EvEE", !37, i64 0}
!37 = !{!"__metal_texture_2d_t", !38, i64 0}
!38 = !{!"omnipotent char", !39, i64 0}
!39 = !{!"Simple C++ TBAA"}
!40 = !{!41}
!41 = distinct !{!41, !42, !"air-alias-scope-arg(2)"}
!42 = distinct !{!42, !"air-alias-scopes(argbuf_byval)"}
!43 = !{!44}
!44 = distinct !{!44, !42, !"air-alias-scope-arg(1)"}
!45 = !{!46, !46, i64 0}
!46 = !{!"__metal_sampler_t", !38, i64 0}
!47 = !{!48, !49, i64 16}
!48 = !{!"_ZTS1K", !38, i64 0, !49, i64 16}
!49 = !{!"int", !38, i64 0}
!50 = !{!38, !38, i64 0}
!51 = distinct !{!51, !52}
!52 = !{!"llvm.loop.mustprogress"}
