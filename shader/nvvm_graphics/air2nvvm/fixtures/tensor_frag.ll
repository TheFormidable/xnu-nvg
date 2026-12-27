; ModuleID = 'tensor_frag'
source_filename = "tensor_frag.metal"
target datalayout = "e-p:64:64:64-i1:8:8-i8:8:8-i16:16:16-i32:32:32-i64:64:64-f32:32:32-f64:64:64-v16:16:16-v24:32:32-v32:32:32-v48:64:64-v64:64:64-v96:128:128-v128:128:128-v192:256:256-v256:256:256-v512:512:512-v1024:1024:1024-n8:16:32"
target triple = "air64_v28-apple-macosx26.0.0"

%"struct.mpp::tensor_ops::matmul2d_descriptor" = type { i32, i32, i32, i8, i8, i8, i32 }
%"struct.metal::array" = type { [2 x i32] }
%"struct.metal::tensor" = type { ptr addrspace(1) }

@_ZTAXtlN3mpp10tensor_ops19matmul2d_descriptorELi4ELi1ELi4EEE = linkonce_odr local_unnamed_addr constant %"struct.mpp::tensor_ops::matmul2d_descriptor" { i32 4, i32 1, i32 4, i8 0, i8 0, i8 0, i32 0 }

; Function Attrs: convergent nounwind
define <4 x float> @tensor_frag_matmul(<4 x float> noundef %0, ptr addrspace(1) %1) local_unnamed_addr #0 {
  %3 = alloca %"struct.mpp::tensor_ops::matmul2d_descriptor", align 4
  %4 = alloca %"struct.metal::array", align 4
  %5 = alloca %"struct.metal::array", align 4
  %6 = alloca %"struct.metal::array", align 4
  %7 = alloca %"struct.metal::array", align 4
  %8 = alloca %"struct.metal::tensor", align 8
  %9 = alloca [4 x float], align 4
  %10 = alloca [4 x float], align 4
  %11 = tail call i64 @_ZN5metal6tensorIfNS_7extentsIiJLm18446744073709551615ELm18446744073709551615EEEENS_13tensor_inlineEJEEE.MTL_SIZEAS() #7
  %12 = alloca i8, i64 %11, align 8
  %13 = alloca i8, i64 %11, align 8
  %14 = getelementptr inbounds %"struct.metal::tensor", ptr %8, i64 0, i32 0
  store ptr addrspace(1) %1, ptr %14, align 8, !tbaa !22
  %15 = bitcast ptr %9 to ptr
  call void @llvm.lifetime.start.p0(i64 16, ptr nonnull %15) #7
  %16 = getelementptr inbounds [4 x float], ptr %9, i64 0, i64 0
  %17 = extractelement <4 x float> %0, i64 0
  store float %17, ptr %16, align 4, !tbaa !27
  %18 = getelementptr inbounds [4 x float], ptr %9, i64 0, i64 1
  %19 = extractelement <4 x float> %0, i64 1
  store float %19, ptr %18, align 4, !tbaa !27
  %20 = getelementptr inbounds [4 x float], ptr %9, i64 0, i64 2
  store float 1.000000e+00, ptr %20, align 4, !tbaa !27
  %21 = getelementptr inbounds [4 x float], ptr %9, i64 0, i64 3
  store float 0.000000e+00, ptr %21, align 4, !tbaa !27
  %22 = bitcast ptr %10 to ptr
  call void @llvm.lifetime.start.p0(i64 16, ptr nonnull %22) #7
  call void @llvm.lifetime.start.p0(i64 -1, ptr nonnull %12)
  %23 = bitcast ptr %12 to ptr
  %24 = bitcast ptr %6 to ptr
  call void @llvm.lifetime.start.p0(i64 8, ptr nonnull %24) #7
  %25 = getelementptr inbounds %"struct.metal::array", ptr %6, i64 0, i32 0, i64 0
  store i32 4, ptr %25, align 4, !tbaa !29
  %26 = getelementptr inbounds %"struct.metal::array", ptr %6, i64 0, i32 0, i64 1
  store i32 1, ptr %26, align 4, !tbaa !29
  %27 = bitcast ptr %7 to ptr
  call void @llvm.lifetime.start.p0(i64 8, ptr nonnull %27) #7
  %28 = getelementptr inbounds %"struct.metal::array", ptr %7, i64 0, i32 0, i64 0
  store i32 1, ptr %28, align 4, !tbaa !29
  %29 = getelementptr inbounds %"struct.metal::array", ptr %7, i64 0, i32 0, i64 1
  store i32 4, ptr %29, align 4, !tbaa !29
  call void @air.init_strided_private_tensor.i32.private(ptr nocapture nonnull writeonly %23, i16 2, ptr nonnull readnone %15, ptr nocapture nonnull readonly %24, ptr nocapture nonnull readonly %27, i8 0) #8
  call void @llvm.lifetime.end.p0(i64 8, ptr nonnull %27) #7
  call void @llvm.lifetime.end.p0(i64 8, ptr nonnull %24) #7
  call void @llvm.lifetime.start.p0(i64 -1, ptr nonnull %13)
  %30 = getelementptr inbounds [4 x float], ptr %10, i64 0, i64 0
  %31 = bitcast ptr %13 to ptr
  %32 = bitcast ptr %4 to ptr
  call void @llvm.lifetime.start.p0(i64 8, ptr nonnull %32) #7
  %33 = getelementptr inbounds %"struct.metal::array", ptr %4, i64 0, i32 0, i64 0
  store i32 4, ptr %33, align 4, !tbaa !29
  %34 = getelementptr inbounds %"struct.metal::array", ptr %4, i64 0, i32 0, i64 1
  store i32 1, ptr %34, align 4, !tbaa !29
  %35 = bitcast ptr %5 to ptr
  call void @llvm.lifetime.start.p0(i64 8, ptr nonnull %35) #7
  %36 = getelementptr inbounds %"struct.metal::array", ptr %5, i64 0, i32 0, i64 0
  store i32 1, ptr %36, align 4, !tbaa !29
  %37 = getelementptr inbounds %"struct.metal::array", ptr %5, i64 0, i32 0, i64 1
  store i32 4, ptr %37, align 4, !tbaa !29
  call void @air.init_strided_private_tensor.i32.private(ptr nocapture nonnull writeonly %31, i16 2, ptr nonnull readnone %22, ptr nocapture nonnull readonly %32, ptr nocapture nonnull readonly %35, i8 0) #8
  call void @llvm.lifetime.end.p0(i64 8, ptr nonnull %35) #7
  call void @llvm.lifetime.end.p0(i64 8, ptr nonnull %32) #7
  %38 = bitcast ptr %3 to ptr
  call void @llvm.lifetime.start.p0(i64 20, ptr nonnull %38) #7
  call void @llvm.memcpy.p0.p0.i64(ptr noundef nonnull align 4 dereferenceable(20) %38, ptr noundef nonnull align 4 dereferenceable(20) @_ZTAXtlN3mpp10tensor_ops19matmul2d_descriptorELi4ELi1ELi4EEE, i64 20, i1 false) #7, !tbaa.struct !31
  %39 = bitcast ptr %8 to ptr
  call void @__tensorops_impl_matmul2d_op_run_single_thread_dv_f32_th_f32_th_f32(ptr noundef nonnull align 4 dereferenceable(20) %3, ptr noundef nonnull %39, i32 noundef 0, ptr noundef nonnull %12, i32 noundef 2, ptr noundef nonnull %13, i32 noundef 2) #9
  call void @llvm.lifetime.end.p0(i64 20, ptr nonnull %38) #7
  %40 = load float, ptr %30, align 4, !tbaa !27
  %41 = insertelement <4 x float> undef, float %40, i64 0
  %42 = getelementptr inbounds [4 x float], ptr %10, i64 0, i64 1
  %43 = load float, ptr %42, align 4, !tbaa !27
  %44 = insertelement <4 x float> %41, float %43, i64 1
  %45 = getelementptr inbounds [4 x float], ptr %10, i64 0, i64 2
  %46 = load float, ptr %45, align 4, !tbaa !27
  %47 = insertelement <4 x float> %44, float %46, i64 2
  %48 = getelementptr inbounds [4 x float], ptr %10, i64 0, i64 3
  %49 = load float, ptr %48, align 4, !tbaa !27
  %50 = insertelement <4 x float> %47, float %49, i64 3
  call void @llvm.lifetime.end.p0(i64 -1, ptr nonnull %13) #7
  call void @llvm.lifetime.end.p0(i64 -1, ptr nonnull %12) #7
  call void @llvm.lifetime.end.p0(i64 16, ptr nonnull %22) #7
  call void @llvm.lifetime.end.p0(i64 16, ptr nonnull %15) #7
  ret <4 x float> %50
}

; Function Attrs: mustprogress nofree nosync speculatable willreturn memory(none)
define linkonce_odr hidden i64 @_ZN5metal6tensorIfNS_7extentsIiJLm18446744073709551615ELm18446744073709551615EEEENS_13tensor_inlineEJEEE.MTL_SIZEAS() local_unnamed_addr #1 {
  %1 = tail call i16 @air.get_descriptor_size_tensor(i16 2, i16 4) #10
  %2 = zext i16 %1 to i64
  ret i64 %2
}

; Function Attrs: mustprogress nofree nosync nounwind willreturn memory(none)
declare i16 @air.get_descriptor_size_tensor(i16, i16) local_unnamed_addr #2

; Function Attrs: mustprogress nounwind willreturn memory(argmem: readwrite)
declare void @air.init_strided_private_tensor.i32.private(ptr nocapture writeonly, i16, ptr readnone, ptr nocapture readonly, ptr nocapture readonly, i8) local_unnamed_addr #3

; Function Attrs: convergent
declare void @__tensorops_impl_matmul2d_op_run_single_thread_dv_f32_th_f32_th_f32(ptr noundef nonnull align 4 dereferenceable(20), ptr noundef, i32 noundef, ptr noundef, i32 noundef, ptr noundef, i32 noundef) local_unnamed_addr #4 section "air.externally_defined"

; Function Attrs: nocallback nofree nosync nounwind willreturn memory(argmem: readwrite)
declare void @llvm.lifetime.start.p0(i64 immarg, ptr nocapture) #5

; Function Attrs: nocallback nofree nosync nounwind willreturn memory(argmem: readwrite)
declare void @llvm.lifetime.end.p0(i64 immarg, ptr nocapture) #5

; Function Attrs: nocallback nofree nounwind willreturn memory(argmem: readwrite)
declare void @llvm.memcpy.p0.p0.i64(ptr noalias nocapture writeonly, ptr noalias nocapture readonly, i64, i1 immarg) #6

attributes #0 = { convergent nounwind "approx-func-fp-math"="true" "frame-pointer"="all" "min-legal-vector-width"="128" "no-builtins" "no-infs-fp-math"="true" "no-nans-fp-math"="true" "no-signed-zeros-fp-math"="true" "no-trapping-math"="true" "stack-protector-buffer-size"="8" "unsafe-fp-math"="true" }
attributes #1 = { mustprogress nofree nosync speculatable willreturn memory(none) "deferred-static-alloca-size" }
attributes #2 = { mustprogress nofree nosync nounwind willreturn memory(none) }
attributes #3 = { mustprogress nounwind willreturn memory(argmem: readwrite) }
attributes #4 = { convergent "approx-func-fp-math"="true" "frame-pointer"="all" "no-builtins" "no-infs-fp-math"="true" "no-nans-fp-math"="true" "no-signed-zeros-fp-math"="true" "no-trapping-math"="true" "stack-protector-buffer-size"="8" "unsafe-fp-math"="true" }
attributes #5 = { nocallback nofree nosync nounwind willreturn memory(argmem: readwrite) }
attributes #6 = { nocallback nofree nounwind willreturn memory(argmem: readwrite) }
attributes #7 = { nounwind }
attributes #8 = { nounwind willreturn memory(argmem: readwrite) }
attributes #9 = { convergent nobuiltin nounwind "no-builtins" }
attributes #10 = { nounwind willreturn memory(none) }

!llvm.module.flags = !{!0, !1, !2, !3, !4, !5, !6, !7, !8}
!air.fragment = !{!9}
!air.compile_options = !{!15, !16, !17}
!llvm.ident = !{!18}
!air.version = !{!19}
!air.language_version = !{!20}
!air.source_file_name = !{!21}

!0 = !{i32 2, !"SDK Version", [2 x i32] [i32 26, i32 2]}
!1 = !{i32 1, !"wchar_size", i32 4}
!2 = !{i32 7, !"frame-pointer", i32 2}
!3 = !{i32 7, !"air.max_device_buffers", i32 31}
!4 = !{i32 7, !"air.max_constant_buffers", i32 31}
!5 = !{i32 7, !"air.max_threadgroup_buffers", i32 31}
!6 = !{i32 7, !"air.max_textures", i32 128}
!7 = !{i32 7, !"air.max_read_write_textures", i32 8}
!8 = !{i32 7, !"air.max_samplers", i32 16}
!9 = !{ptr @tensor_frag_matmul, !10, !12}
!10 = !{!11}
!11 = !{!"air.render_target", i32 0, i32 0, !"air.arg_type_name", !"float4"}
!12 = !{!13, !14}
!13 = !{i32 0, !"air.position", !"air.center", !"air.no_perspective", !"air.arg_type_name", !"float4", !"air.arg_name", !"pos"}
!14 = !{i32 1, !"air.tensor", !"air.location_index", i32 0, i32 1, !"air.read_write", !"air.address_space", i32 1, !"air.arg_type_name", !"tensor<float, dextents<int, 2>>", !"air.arg_name", !"weights"}
!15 = !{!"air.compile.denorms_disable"}
!16 = !{!"air.compile.fast_math_enable"}
!17 = !{!"air.compile.framebuffer_fetch_enable"}
!18 = !{!"Apple metal version 32023.864 (metalfe-32023.864)"}
!19 = !{i32 2, i32 8, i32 0}
!20 = !{!"Metal", i32 4, i32 0, i32 0}
!21 = !{!"tensor_frag.metal"}
!22 = !{!23, !24, i64 0}
!23 = !{!"_ZTSN5metal6tensorIU9MTLdevicefNS_7extentsIiJLm18446744073709551615ELm18446744073709551615EEEENS_13tensor_handleEJEEE", !24, i64 0}
!24 = !{!"__metal_tensor_t", !25, i64 0}
!25 = !{!"omnipotent char", !26, i64 0}
!26 = !{!"Simple C++ TBAA"}
!27 = !{!28, !28, i64 0}
!28 = !{!"float", !25, i64 0}
!29 = !{!30, !30, i64 0}
!30 = !{!"int", !25, i64 0}
!31 = !{i64 0, i64 4, !29, i64 4, i64 4, !29, i64 8, i64 4, !29, i64 12, i64 1, !32, i64 13, i64 1, !32, i64 14, i64 1, !32, i64 16, i64 4, !34}
!32 = !{!33, !33, i64 0}
!33 = !{!"bool", !25, i64 0}
!34 = !{!35, !35, i64 0}
!35 = !{!"_ZTSN3mpp10tensor_ops19matmul2d_descriptor4modeE", !25, i64 0}
