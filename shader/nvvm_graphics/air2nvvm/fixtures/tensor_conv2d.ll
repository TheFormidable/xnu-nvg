; ModuleID = 'tensor_conv2d'
source_filename = "tensor_conv2d.metal"
target datalayout = "e-p:64:64:64-i1:8:8-i8:8:8-i16:16:16-i32:32:32-i64:64:64-f32:32:32-f64:64:64-v16:16:16-v24:32:32-v32:32:32-v48:64:64-v64:64:64-v96:128:128-v128:128:128-v192:256:256-v256:256:256-v512:512:512-v1024:1024:1024-n8:16:32"
target triple = "air64_v28-apple-macosx26.0.0"

%"struct.mpp::tensor_ops::convolution2d_descriptor" = type <{ <4 x i32>, <4 x i32>, <2 x i32>, i32, i32, <2 x i32>, <2 x i32>, i32, i8, [3 x i8], i32, [4 x i8] }>
%"struct.metal::tensor" = type { ptr addrspace(1) }

@_ZTAXtlN3mpp10tensor_ops24convolution2d_descriptorEtlDv4_iLi4ELi8ELi8ELi1EEtlS2_Li3ELi10ELi10ELi1EEtlDv2_iLi3ELi3EELNS0_31convolution2d_activation_layoutE0ELNS0_28convolution2d_weights_layoutE0EtlS3_Li1ELi1EEtlS3_Li1ELi1EELi1EEE = linkonce_odr local_unnamed_addr constant { <4 x i32>, <4 x i32>, <2 x i32>, i32, i32, <2 x i32>, <2 x i32>, i32, i8, i32 } { <4 x i32> <i32 4, i32 8, i32 8, i32 1>, <4 x i32> <i32 3, i32 10, i32 10, i32 1>, <2 x i32> splat (i32 3), i32 0, i32 0, <2 x i32> splat (i32 1), <2 x i32> splat (i32 1), i32 1, i8 0, i32 0 }
@_ZTAXtlN3mpp10tensor_ops24convolution2d_descriptorEtlDv4_iLi4ELi8ELi8ELi1EEtlS2_Li3ELi10ELi10ELi1EEtlDv2_iLi3ELi3EELNS0_31convolution2d_activation_layoutE0ELNS0_28convolution2d_weights_layoutE0EtlS3_Li1ELi1EEtlS3_Li1ELi1EELi1ELb0ELNS1_4modeE1EEE = linkonce_odr local_unnamed_addr constant { <4 x i32>, <4 x i32>, <2 x i32>, i32, i32, <2 x i32>, <2 x i32>, i32, i8, i32 } { <4 x i32> <i32 4, i32 8, i32 8, i32 1>, <4 x i32> <i32 3, i32 10, i32 10, i32 1>, <2 x i32> splat (i32 3), i32 0, i32 0, <2 x i32> splat (i32 1), <2 x i32> splat (i32 1), i32 1, i8 0, i32 1 }

; Function Attrs: convergent nounwind
define void @conv2d_thread(ptr addrspace(1) %0, ptr addrspace(1) %1, ptr addrspace(1) %2) local_unnamed_addr #0 {
  %4 = alloca <2 x i32>, align 8
  %5 = alloca %"struct.mpp::tensor_ops::convolution2d_descriptor", align 16
  %6 = alloca %"struct.metal::tensor", align 8
  %7 = alloca %"struct.metal::tensor", align 8
  %8 = alloca %"struct.metal::tensor", align 8
  %9 = getelementptr inbounds %"struct.metal::tensor", ptr %6, i64 0, i32 0
  store ptr addrspace(1) %0, ptr %9, align 8, !tbaa !25
  %10 = getelementptr inbounds %"struct.metal::tensor", ptr %7, i64 0, i32 0
  store ptr addrspace(1) %1, ptr %10, align 8, !tbaa !25
  %11 = getelementptr inbounds %"struct.metal::tensor", ptr %8, i64 0, i32 0
  store ptr addrspace(1) %2, ptr %11, align 8, !tbaa !25
  %12 = bitcast ptr %6 to ptr
  %13 = bitcast ptr %7 to ptr
  %14 = bitcast ptr %4 to ptr
  call void @llvm.lifetime.start.p0(i64 8, ptr nonnull %14) #5
  store <2 x i32> zeroinitializer, ptr %4, align 8, !tbaa !30
  %15 = bitcast ptr %5 to ptr
  call void @llvm.lifetime.start.p0(i64 80, ptr nonnull %15) #5
  call void @llvm.memcpy.p0.p0.i64(ptr noundef nonnull align 16 dereferenceable(80) %15, ptr noundef nonnull align 16 dereferenceable(80) @_ZTAXtlN3mpp10tensor_ops24convolution2d_descriptorEtlDv4_iLi4ELi8ELi8ELi1EEtlS2_Li3ELi10ELi10ELi1EEtlDv2_iLi3ELi3EELNS0_31convolution2d_activation_layoutE0ELNS0_28convolution2d_weights_layoutE0EtlS3_Li1ELi1EEtlS3_Li1ELi1EELi1EEE, i64 80, i1 false) #5, !tbaa.struct !31
  %16 = bitcast ptr %8 to ptr
  call void @__tensorops_impl_convolution2d_op_run_dv_f16_dv_f16_dv_f16(ptr noundef nonnull align 16 dereferenceable(76) %5, ptr noundef nonnull %12, i32 noundef 0, ptr noundef nonnull %13, i32 noundef 0, ptr noundef nonnull %16, i32 noundef 0, i32 noundef 1, ptr noundef nonnull align 8 dereferenceable(8) %4) #6
  call void @llvm.lifetime.end.p0(i64 80, ptr nonnull %15) #5
  call void @llvm.lifetime.end.p0(i64 8, ptr nonnull %14) #5
  ret void
}

; Function Attrs: convergent nounwind
define void @conv2d_simdgroup(ptr addrspace(1) %0, ptr addrspace(1) %1, ptr addrspace(1) %2) local_unnamed_addr #0 {
  %4 = alloca <2 x i32>, align 8
  %5 = alloca %"struct.mpp::tensor_ops::convolution2d_descriptor", align 16
  %6 = alloca %"struct.metal::tensor", align 8
  %7 = alloca %"struct.metal::tensor", align 8
  %8 = alloca %"struct.metal::tensor", align 8
  %9 = getelementptr inbounds %"struct.metal::tensor", ptr %6, i64 0, i32 0
  store ptr addrspace(1) %0, ptr %9, align 8, !tbaa !25
  %10 = getelementptr inbounds %"struct.metal::tensor", ptr %7, i64 0, i32 0
  store ptr addrspace(1) %1, ptr %10, align 8, !tbaa !25
  %11 = getelementptr inbounds %"struct.metal::tensor", ptr %8, i64 0, i32 0
  store ptr addrspace(1) %2, ptr %11, align 8, !tbaa !25
  %12 = tail call i32 @air.get_simdgroup_size.i32() #7
  %13 = bitcast ptr %6 to ptr
  %14 = bitcast ptr %7 to ptr
  %15 = bitcast ptr %4 to ptr
  call void @llvm.lifetime.start.p0(i64 8, ptr nonnull %15) #5
  store <2 x i32> zeroinitializer, ptr %4, align 8, !tbaa !30
  %16 = bitcast ptr %5 to ptr
  call void @llvm.lifetime.start.p0(i64 80, ptr nonnull %16) #5
  call void @llvm.memcpy.p0.p0.i64(ptr noundef nonnull align 16 dereferenceable(80) %16, ptr noundef nonnull align 16 dereferenceable(80) @_ZTAXtlN3mpp10tensor_ops24convolution2d_descriptorEtlDv4_iLi4ELi8ELi8ELi1EEtlS2_Li3ELi10ELi10ELi1EEtlDv2_iLi3ELi3EELNS0_31convolution2d_activation_layoutE0ELNS0_28convolution2d_weights_layoutE0EtlS3_Li1ELi1EEtlS3_Li1ELi1EELi1EEE, i64 80, i1 false) #5, !tbaa.struct !31
  %17 = bitcast ptr %8 to ptr
  call void @__tensorops_impl_convolution2d_op_run_dv_f16_dv_f16_dv_f16(ptr noundef nonnull align 16 dereferenceable(76) %5, ptr noundef nonnull %13, i32 noundef 0, ptr noundef nonnull %14, i32 noundef 0, ptr noundef nonnull %17, i32 noundef 0, i32 noundef %12, ptr noundef nonnull align 8 dereferenceable(8) %4) #6
  call void @llvm.lifetime.end.p0(i64 80, ptr nonnull %16) #5
  call void @llvm.lifetime.end.p0(i64 8, ptr nonnull %15) #5
  ret void
}

; Function Attrs: convergent nounwind
define void @conv2d_simdgroups4(ptr addrspace(1) %0, ptr addrspace(1) %1, ptr addrspace(1) %2) local_unnamed_addr #0 {
  %4 = alloca <2 x i32>, align 8
  %5 = alloca %"struct.mpp::tensor_ops::convolution2d_descriptor", align 16
  %6 = alloca %"struct.metal::tensor", align 8
  %7 = alloca %"struct.metal::tensor", align 8
  %8 = alloca %"struct.metal::tensor", align 8
  %9 = getelementptr inbounds %"struct.metal::tensor", ptr %6, i64 0, i32 0
  store ptr addrspace(1) %0, ptr %9, align 8, !tbaa !25
  %10 = getelementptr inbounds %"struct.metal::tensor", ptr %7, i64 0, i32 0
  store ptr addrspace(1) %1, ptr %10, align 8, !tbaa !25
  %11 = getelementptr inbounds %"struct.metal::tensor", ptr %8, i64 0, i32 0
  store ptr addrspace(1) %2, ptr %11, align 8, !tbaa !25
  %12 = tail call i32 @air.get_simdgroup_size.i32() #7
  %13 = shl i32 %12, 2
  %14 = bitcast ptr %6 to ptr
  %15 = bitcast ptr %7 to ptr
  %16 = bitcast ptr %4 to ptr
  call void @llvm.lifetime.start.p0(i64 8, ptr nonnull %16) #5
  store <2 x i32> zeroinitializer, ptr %4, align 8, !tbaa !30
  %17 = bitcast ptr %5 to ptr
  call void @llvm.lifetime.start.p0(i64 80, ptr nonnull %17) #5
  call void @llvm.memcpy.p0.p0.i64(ptr noundef nonnull align 16 dereferenceable(80) %17, ptr noundef nonnull align 16 dereferenceable(80) @_ZTAXtlN3mpp10tensor_ops24convolution2d_descriptorEtlDv4_iLi4ELi8ELi8ELi1EEtlS2_Li3ELi10ELi10ELi1EEtlDv2_iLi3ELi3EELNS0_31convolution2d_activation_layoutE0ELNS0_28convolution2d_weights_layoutE0EtlS3_Li1ELi1EEtlS3_Li1ELi1EELi1EEE, i64 80, i1 false) #5, !tbaa.struct !31
  %18 = bitcast ptr %8 to ptr
  call void @__tensorops_impl_convolution2d_op_run_dv_f16_dv_f16_dv_f16(ptr noundef nonnull align 16 dereferenceable(76) %5, ptr noundef nonnull %14, i32 noundef 0, ptr noundef nonnull %15, i32 noundef 0, ptr noundef nonnull %18, i32 noundef 0, i32 noundef %13, ptr noundef nonnull align 8 dereferenceable(8) %4) #6
  call void @llvm.lifetime.end.p0(i64 80, ptr nonnull %17) #5
  call void @llvm.lifetime.end.p0(i64 8, ptr nonnull %16) #5
  ret void
}

; Function Attrs: convergent nounwind
define void @conv2d_accumulate(ptr addrspace(1) %0, ptr addrspace(1) %1, ptr addrspace(1) %2) local_unnamed_addr #0 {
  %4 = alloca <2 x i32>, align 8
  %5 = alloca %"struct.mpp::tensor_ops::convolution2d_descriptor", align 16
  %6 = alloca %"struct.metal::tensor", align 8
  %7 = alloca %"struct.metal::tensor", align 8
  %8 = alloca %"struct.metal::tensor", align 8
  %9 = getelementptr inbounds %"struct.metal::tensor", ptr %6, i64 0, i32 0
  store ptr addrspace(1) %0, ptr %9, align 8, !tbaa !25
  %10 = getelementptr inbounds %"struct.metal::tensor", ptr %7, i64 0, i32 0
  store ptr addrspace(1) %1, ptr %10, align 8, !tbaa !25
  %11 = getelementptr inbounds %"struct.metal::tensor", ptr %8, i64 0, i32 0
  store ptr addrspace(1) %2, ptr %11, align 8, !tbaa !25
  %12 = bitcast ptr %6 to ptr
  %13 = bitcast ptr %7 to ptr
  %14 = bitcast ptr %4 to ptr
  call void @llvm.lifetime.start.p0(i64 8, ptr nonnull %14) #5
  store <2 x i32> zeroinitializer, ptr %4, align 8, !tbaa !30
  %15 = bitcast ptr %5 to ptr
  call void @llvm.lifetime.start.p0(i64 80, ptr nonnull %15) #5
  call void @llvm.memcpy.p0.p0.i64(ptr noundef nonnull align 16 dereferenceable(80) %15, ptr noundef nonnull align 16 dereferenceable(80) @_ZTAXtlN3mpp10tensor_ops24convolution2d_descriptorEtlDv4_iLi4ELi8ELi8ELi1EEtlS2_Li3ELi10ELi10ELi1EEtlDv2_iLi3ELi3EELNS0_31convolution2d_activation_layoutE0ELNS0_28convolution2d_weights_layoutE0EtlS3_Li1ELi1EEtlS3_Li1ELi1EELi1ELb0ELNS1_4modeE1EEE, i64 80, i1 false) #5, !tbaa.struct !31
  %16 = bitcast ptr %8 to ptr
  call void @__tensorops_impl_convolution2d_op_run_dv_f16_dv_f16_dv_f16(ptr noundef nonnull align 16 dereferenceable(76) %5, ptr noundef nonnull %12, i32 noundef 0, ptr noundef nonnull %13, i32 noundef 0, ptr noundef nonnull %16, i32 noundef 0, i32 noundef 1, ptr noundef nonnull align 8 dereferenceable(8) %4) #6
  call void @llvm.lifetime.end.p0(i64 80, ptr nonnull %15) #5
  call void @llvm.lifetime.end.p0(i64 8, ptr nonnull %14) #5
  ret void
}

; Function Attrs: convergent
declare void @__tensorops_impl_convolution2d_op_run_dv_f16_dv_f16_dv_f16(ptr noundef nonnull align 16 dereferenceable(76), ptr noundef, i32 noundef, ptr noundef, i32 noundef, ptr noundef, i32 noundef, i32 noundef, ptr noundef nonnull align 8 dereferenceable(8)) local_unnamed_addr #1 section "air.externally_defined"

; Function Attrs: mustprogress nofree nosync nounwind willreturn memory(none)
declare i32 @air.get_simdgroup_size.i32() local_unnamed_addr #2

; Function Attrs: nocallback nofree nosync nounwind willreturn memory(argmem: readwrite)
declare void @llvm.lifetime.start.p0(i64 immarg, ptr nocapture) #3

; Function Attrs: nocallback nofree nosync nounwind willreturn memory(argmem: readwrite)
declare void @llvm.lifetime.end.p0(i64 immarg, ptr nocapture) #3

; Function Attrs: nocallback nofree nounwind willreturn memory(argmem: readwrite)
declare void @llvm.memcpy.p0.p0.i64(ptr noalias nocapture writeonly, ptr noalias nocapture readonly, i64, i1 immarg) #4

attributes #0 = { convergent nounwind "approx-func-fp-math"="true" "frame-pointer"="all" "min-legal-vector-width"="64" "no-builtins" "no-infs-fp-math"="true" "no-nans-fp-math"="true" "no-signed-zeros-fp-math"="true" "no-trapping-math"="true" "stack-protector-buffer-size"="8" "unsafe-fp-math"="true" }
attributes #1 = { convergent "approx-func-fp-math"="true" "frame-pointer"="all" "no-builtins" "no-infs-fp-math"="true" "no-nans-fp-math"="true" "no-signed-zeros-fp-math"="true" "no-trapping-math"="true" "stack-protector-buffer-size"="8" "unsafe-fp-math"="true" }
attributes #2 = { mustprogress nofree nosync nounwind willreturn memory(none) }
attributes #3 = { nocallback nofree nosync nounwind willreturn memory(argmem: readwrite) }
attributes #4 = { nocallback nofree nounwind willreturn memory(argmem: readwrite) }
attributes #5 = { nounwind }
attributes #6 = { convergent nobuiltin nounwind "no-builtins" }
attributes #7 = { nounwind willreturn memory(none) }

!llvm.module.flags = !{!0, !1, !2, !3, !4, !5, !6, !7, !8}
!air.kernel = !{!9, !15, !16, !17}
!air.compile_options = !{!18, !19, !20}
!llvm.ident = !{!21}
!air.version = !{!22}
!air.language_version = !{!23}
!air.source_file_name = !{!24}

!0 = !{i32 2, !"SDK Version", [2 x i32] [i32 26, i32 2]}
!1 = !{i32 1, !"wchar_size", i32 4}
!2 = !{i32 7, !"frame-pointer", i32 2}
!3 = !{i32 7, !"air.max_device_buffers", i32 31}
!4 = !{i32 7, !"air.max_constant_buffers", i32 31}
!5 = !{i32 7, !"air.max_threadgroup_buffers", i32 31}
!6 = !{i32 7, !"air.max_textures", i32 128}
!7 = !{i32 7, !"air.max_read_write_textures", i32 8}
!8 = !{i32 7, !"air.max_samplers", i32 16}
!9 = !{ptr @conv2d_thread, !10, !11}
!10 = !{}
!11 = !{!12, !13, !14}
!12 = !{i32 0, !"air.tensor", !"air.location_index", i32 0, i32 1, !"air.read_write", !"air.address_space", i32 1, !"air.arg_type_name", !"tensor<half, dextents<int, 4>>", !"air.arg_name", !"a"}
!13 = !{i32 1, !"air.tensor", !"air.location_index", i32 1, i32 1, !"air.read_write", !"air.address_space", i32 1, !"air.arg_type_name", !"tensor<half, dextents<int, 4>>", !"air.arg_name", !"w"}
!14 = !{i32 2, !"air.tensor", !"air.location_index", i32 2, i32 1, !"air.read_write", !"air.address_space", i32 1, !"air.arg_type_name", !"tensor<half, dextents<int, 4>>", !"air.arg_name", !"o"}
!15 = !{ptr @conv2d_simdgroup, !10, !11}
!16 = !{ptr @conv2d_simdgroups4, !10, !11}
!17 = !{ptr @conv2d_accumulate, !10, !11}
!18 = !{!"air.compile.denorms_disable"}
!19 = !{!"air.compile.fast_math_enable"}
!20 = !{!"air.compile.framebuffer_fetch_enable"}
!21 = !{!"Apple metal version 32023.864 (metalfe-32023.864)"}
!22 = !{i32 2, i32 8, i32 0}
!23 = !{!"Metal", i32 4, i32 0, i32 0}
!24 = !{!"tensor_conv2d.metal"}
!25 = !{!26, !27, i64 0}
!26 = !{!"_ZTSN5metal6tensorIU9MTLdeviceDhNS_7extentsIiJLm18446744073709551615ELm18446744073709551615ELm18446744073709551615ELm18446744073709551615EEEENS_13tensor_handleEJEEE", !27, i64 0}
!27 = !{!"__metal_tensor_t", !28, i64 0}
!28 = !{!"omnipotent char", !29, i64 0}
!29 = !{!"Simple C++ TBAA"}
!30 = !{!28, !28, i64 0}
!31 = !{i64 0, i64 16, !30, i64 16, i64 16, !30, i64 32, i64 8, !30, i64 40, i64 4, !32, i64 44, i64 4, !34, i64 48, i64 8, !30, i64 56, i64 8, !30, i64 64, i64 4, !36, i64 68, i64 1, !38, i64 72, i64 4, !40}
!32 = !{!33, !33, i64 0}
!33 = !{!"_ZTSN3mpp10tensor_ops31convolution2d_activation_layoutE", !28, i64 0}
!34 = !{!35, !35, i64 0}
!35 = !{!"_ZTSN3mpp10tensor_ops28convolution2d_weights_layoutE", !28, i64 0}
!36 = !{!37, !37, i64 0}
!37 = !{!"int", !28, i64 0}
!38 = !{!39, !39, i64 0}
!39 = !{!"bool", !28, i64 0}
!40 = !{!41, !41, i64 0}
!41 = !{!"_ZTSN3mpp10tensor_ops24convolution2d_descriptor4modeE", !28, i64 0}
