; ModuleID = 'tl.air'
source_filename = "link.metal"
target datalayout = "e-p:64:64:64-i1:8:8-i8:8:8-i16:16:16-i32:32:32-i64:64:64-f32:32:32-f64:64:64-v16:16:16-v24:32:32-v32:32:32-v48:64:64-v64:64:64-v96:128:128-v128:128:128-v192:256:256-v256:256:256-v512:512:512-v1024:1024:1024-n8:16:32"
target triple = "air64_v28-apple-macosx26.0.0"

%struct.Layer = type { %"struct.metal::texture2d", [5 x <2 x float>] }
%"struct.metal::texture2d" = type { ptr addrspace(1) }

; as Apple's stitching libraries do: a list that keeps internal functions no caller needs
@llvm.compiler.used = appending global [1 x ptr] [ptr @kept_only_by_the_list], section "llvm.metadata"
@__air_sampler_state = internal addrspace(2) constant [2 x i64] [i64 34901797601020489, i64 0], align 8

; Function Attrs: convergent nofree nounwind memory(read)
define internal i32 @kept_only_by_the_list(i32 %0) {
  ret i32 %0
}

define <4 x float> @blur5(<2 x float> %0, ptr addrspace(1) %1, ptr addrspace(2) nocapture readonly %2) local_unnamed_addr #0 {
  %4 = alloca %struct.Layer, align 8
  %handle = getelementptr inbounds %struct.Layer, ptr %4, i64 0, i32 0, i32 0
  store ptr addrspace(1) %1, ptr %handle, align 8
  %5 = bitcast ptr %4 to ptr
  call void @llvm.lifetime.start.p0(i64 48, ptr nonnull %5) #4
  %6 = getelementptr inbounds float, ptr addrspace(2) %2, i64 10
  %7 = load float, ptr addrspace(2) %6, align 4, !tbaa !24
  %8 = tail call i32 @air.convert.s.i32.f.f32(float %7) #5
  %9 = icmp sgt i32 %8, 0
  br i1 %9, label %46, label %21

10:                                               ; preds = %46
  %11 = getelementptr inbounds %struct.Layer, ptr %4, i64 0, i32 1, i64 0
  %12 = load <2 x float>, ptr %11, align 8, !tbaa !28
  %13 = getelementptr inbounds %struct.Layer, ptr %4, i64 0, i32 1, i64 1
  %14 = load <2 x float>, ptr %13, align 8, !tbaa !28
  %15 = getelementptr inbounds %struct.Layer, ptr %4, i64 0, i32 1, i64 2
  %16 = load <2 x float>, ptr %15, align 8, !tbaa !28
  %17 = getelementptr inbounds %struct.Layer, ptr %4, i64 0, i32 1, i64 3
  %18 = load <2 x float>, ptr %17, align 8, !tbaa !28
  %19 = getelementptr inbounds %struct.Layer, ptr %4, i64 0, i32 1, i64 4
  %20 = load <2 x float>, ptr %19, align 8, !tbaa !28
  br label %21

21:                                               ; preds = %10, %3
  %22 = phi <2 x float> [ %20, %10 ], [ undef, %3 ]
  %23 = phi <2 x float> [ %18, %10 ], [ undef, %3 ]
  %24 = phi <2 x float> [ %16, %10 ], [ undef, %3 ]
  %25 = phi <2 x float> [ %14, %10 ], [ undef, %3 ]
  %26 = phi <2 x float> [ %12, %10 ], [ undef, %3 ]
  %27 = fadd fast <2 x float> %26, %0
  %28 = tail call { <4 x float>, i8 } @air.sample_texture_2d.v4f32(ptr addrspace(1) nocapture readonly %1, ptr addrspace(2) nocapture readonly @__air_sampler_state, <2 x float> %27, i1 true, <2 x i32> zeroinitializer, i1 false, float 0.000000e+00, float 0.000000e+00, i32 0) #6
  %29 = extractvalue { <4 x float>, i8 } %28, 0
  %30 = fadd fast <2 x float> %25, %0
  %31 = tail call { <4 x float>, i8 } @air.sample_texture_2d.v4f32(ptr addrspace(1) nocapture readonly %1, ptr addrspace(2) nocapture readonly @__air_sampler_state, <2 x float> %30, i1 true, <2 x i32> zeroinitializer, i1 false, float 0.000000e+00, float 0.000000e+00, i32 0) #6
  %32 = extractvalue { <4 x float>, i8 } %31, 0
  %33 = fadd fast <4 x float> %32, %29
  %34 = fadd fast <2 x float> %24, %0
  %35 = tail call { <4 x float>, i8 } @air.sample_texture_2d.v4f32(ptr addrspace(1) nocapture readonly %1, ptr addrspace(2) nocapture readonly @__air_sampler_state, <2 x float> %34, i1 true, <2 x i32> zeroinitializer, i1 false, float 0.000000e+00, float 0.000000e+00, i32 0) #6
  %36 = extractvalue { <4 x float>, i8 } %35, 0
  %37 = fadd fast <4 x float> %33, %36
  %38 = fadd fast <2 x float> %23, %0
  %39 = tail call { <4 x float>, i8 } @air.sample_texture_2d.v4f32(ptr addrspace(1) nocapture readonly %1, ptr addrspace(2) nocapture readonly @__air_sampler_state, <2 x float> %38, i1 true, <2 x i32> zeroinitializer, i1 false, float 0.000000e+00, float 0.000000e+00, i32 0) #6
  %40 = extractvalue { <4 x float>, i8 } %39, 0
  %41 = fadd fast <4 x float> %37, %40
  %42 = fadd fast <2 x float> %22, %0
  %43 = tail call { <4 x float>, i8 } @air.sample_texture_2d.v4f32(ptr addrspace(1) nocapture readonly %1, ptr addrspace(2) nocapture readonly @__air_sampler_state, <2 x float> %42, i1 true, <2 x i32> zeroinitializer, i1 false, float 0.000000e+00, float 0.000000e+00, i32 0) #6
  %44 = extractvalue { <4 x float>, i8 } %43, 0
  %45 = fadd fast <4 x float> %41, %44
  call void @llvm.lifetime.end.p0(i64 48, ptr nonnull %5) #4
  ret <4 x float> %45

46:                                               ; preds = %46, %3
  %47 = phi i32 [ %58, %46 ], [ 0, %3 ]
  %48 = zext i32 %47 to i64
  %49 = getelementptr inbounds float, ptr addrspace(2) %2, i64 %48
  %50 = load float, ptr addrspace(2) %49, align 4, !tbaa !24
  %51 = insertelement <2 x float> undef, float %50, i64 0
  %52 = add nuw nsw i32 %47, 5
  %53 = zext i32 %52 to i64
  %54 = getelementptr inbounds float, ptr addrspace(2) %2, i64 %53
  %55 = load float, ptr addrspace(2) %54, align 4, !tbaa !24
  %56 = insertelement <2 x float> %51, float %55, i64 1
  %57 = getelementptr inbounds %struct.Layer, ptr %4, i64 0, i32 1, i64 %48
  store <2 x float> %56, ptr %57, align 8, !tbaa !28
  %58 = add nuw nsw i32 %47, 1
  %59 = icmp eq i32 %58, %8
  br i1 %59, label %10, label %46, !llvm.loop !29
}

; Function Attrs: mustprogress nofree nosync nounwind willreturn memory(none)
declare i32 @air.convert.s.i32.f.f32(float) local_unnamed_addr #1

; Function Attrs: convergent mustprogress nofree nounwind willreturn memory(argmem: read)
declare { <4 x float>, i8 } @air.sample_texture_2d.v4f32(ptr addrspace(1) nocapture readonly, ptr addrspace(2) nocapture readonly, <2 x float>, i1, <2 x i32>, i1, float, float, i32) local_unnamed_addr #2

; Function Attrs: nocallback nofree nosync nounwind willreturn memory(argmem: readwrite)
declare void @llvm.lifetime.start.p0(i64 immarg, ptr nocapture) #3

; Function Attrs: nocallback nofree nosync nounwind willreturn memory(argmem: readwrite)
declare void @llvm.lifetime.end.p0(i64 immarg, ptr nocapture) #3

attributes #0 = { convergent nofree nounwind memory(read) "approx-func-fp-math"="true" "frame-pointer"="all" "min-legal-vector-width"="128" "no-builtins" "no-infs-fp-math"="true" "no-nans-fp-math"="true" "no-signed-zeros-fp-math"="true" "no-trapping-math"="true" "stack-protector-buffer-size"="8" "unsafe-fp-math"="true" }
attributes #1 = { mustprogress nofree nosync nounwind willreturn memory(none) }
attributes #2 = { convergent mustprogress nofree nounwind willreturn memory(argmem: read) }
attributes #3 = { nocallback nofree nosync nounwind willreturn memory(argmem: readwrite) }
attributes #4 = { nounwind }
attributes #5 = { nounwind willreturn memory(none) }
attributes #6 = { convergent nounwind willreturn memory(argmem: read) }

!llvm.module.flags = !{!0, !1, !2, !3, !4, !5, !6, !7, !8}
!air.visible = !{!9}
!air.compile_options = !{!16, !17, !18}
!air.sampler_states = !{!19}
!llvm.ident = !{!20}
!air.version = !{!21}
!air.language_version = !{!22}
!air.source_file_name = !{!23}

!0 = !{i32 2, !"SDK Version", [2 x i32] [i32 26, i32 2]}
!1 = !{i32 1, !"wchar_size", i32 4}
!2 = !{i32 7, !"frame-pointer", i32 2}
!3 = !{i32 7, !"air.max_device_buffers", i32 31}
!4 = !{i32 7, !"air.max_constant_buffers", i32 31}
!5 = !{i32 7, !"air.max_threadgroup_buffers", i32 31}
!6 = !{i32 7, !"air.max_textures", i32 128}
!7 = !{i32 7, !"air.max_read_write_textures", i32 8}
!8 = !{i32 7, !"air.max_samplers", i32 16}
!9 = !{ptr @blur5, !10, !12}
!10 = !{!11}
!11 = !{!"air.visible_output", !"air.arg_type_name", !"float4"}
!12 = !{!13, !14, !15}
!13 = !{i32 0, !"air.visible_input", !"air.arg_type_name", !"float2", !"air.arg_name", !"p"}
!14 = !{i32 1, !"air.visible_input", !"air.arg_type_name", !"__metal_texture_2d_t", !"air.arg_name", !"t"}
!15 = !{i32 2, !"air.visible_input", !"air.arg_type_name", !"float", !"air.arg_name", !"w"}
!16 = !{!"air.compile.denorms_disable"}
!17 = !{!"air.compile.fast_math_enable"}
!18 = !{!"air.compile.framebuffer_fetch_enable"}
!19 = !{!"air.sampler_state", ptr addrspace(2) @__air_sampler_state}
!20 = !{!"Apple metal version 32023.864 (metalfe-32023.864)"}
!21 = !{i32 2, i32 8, i32 0}
!22 = !{!"Metal", i32 3, i32 0, i32 0}
!23 = !{!"link.metal"}
!24 = !{!25, !25, i64 0}
!25 = !{!"float", !26, i64 0}
!26 = !{!"omnipotent char", !27, i64 0}
!27 = !{!"Simple C++ TBAA"}
!28 = !{!26, !26, i64 0}
!29 = distinct !{!29, !30}
!30 = !{!"llvm.loop.mustprogress"}
