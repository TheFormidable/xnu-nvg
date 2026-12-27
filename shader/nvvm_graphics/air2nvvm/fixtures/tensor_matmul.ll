; ModuleID = 'tensor_matmul'
source_filename = "tensor_matmul.metal"
target datalayout = "e-p:64:64:64-i1:8:8-i8:8:8-i16:16:16-i32:32:32-i64:64:64-f32:32:32-f64:64:64-v16:16:16-v24:32:32-v32:32:32-v48:64:64-v64:64:64-v96:128:128-v128:128:128-v192:256:256-v256:256:256-v512:512:512-v1024:1024:1024-n8:16:32"
target triple = "air64_v28-apple-macosx26.0.0"

%"struct.mpp::tensor_ops::matmul2d_descriptor" = type { i32, i32, i32, i8, i8, i8, i32 }
%"struct.metal::tensor" = type { ptr addrspace(1) }
%"struct.metal::tensor.2" = type { ptr addrspace(1) }

@_ZTAXtlN3mpp10tensor_ops19matmul2d_descriptorELi8ELi8ELi8EEE = linkonce_odr local_unnamed_addr constant %"struct.mpp::tensor_ops::matmul2d_descriptor" { i32 8, i32 8, i32 8, i8 0, i8 0, i8 0, i32 0 }
@_ZTAXtlN3mpp10tensor_ops19matmul2d_descriptorELi8ELi8ELi8ELb1EEE = linkonce_odr local_unnamed_addr constant %"struct.mpp::tensor_ops::matmul2d_descriptor" { i32 8, i32 8, i32 8, i8 1, i8 0, i8 0, i32 0 }
@_ZTAXtlN3mpp10tensor_ops19matmul2d_descriptorELi8ELi8ELi8ELb0ELb1EEE = linkonce_odr local_unnamed_addr constant %"struct.mpp::tensor_ops::matmul2d_descriptor" { i32 8, i32 8, i32 8, i8 0, i8 1, i8 0, i32 0 }
@_ZTAXtlN3mpp10tensor_ops19matmul2d_descriptorELi8ELi8ELi8ELb1ELb1EEE = linkonce_odr local_unnamed_addr constant %"struct.mpp::tensor_ops::matmul2d_descriptor" { i32 8, i32 8, i32 8, i8 1, i8 1, i8 0, i32 0 }
@_ZTAXtlN3mpp10tensor_ops19matmul2d_descriptorELi8ELi8ELin1EEE = linkonce_odr local_unnamed_addr constant %"struct.mpp::tensor_ops::matmul2d_descriptor" { i32 8, i32 8, i32 -1, i8 0, i8 0, i8 0, i32 0 }
@_ZTAXtlN3mpp10tensor_ops19matmul2d_descriptorELi8ELi8ELi8ELb0ELb0ELb0ELNS1_4modeE1EEE = linkonce_odr local_unnamed_addr constant %"struct.mpp::tensor_ops::matmul2d_descriptor" { i32 8, i32 8, i32 8, i8 0, i8 0, i8 0, i32 1 }

; Function Attrs: convergent mustprogress nounwind
define void @mm_thread_float(ptr addrspace(1) %0, ptr addrspace(1) %1, ptr addrspace(1) %2) local_unnamed_addr #0 {
  %4 = alloca %"struct.mpp::tensor_ops::matmul2d_descriptor", align 4
  %5 = alloca %"struct.metal::tensor", align 8
  %6 = alloca %"struct.metal::tensor", align 8
  %7 = alloca %"struct.metal::tensor", align 8
  %8 = getelementptr inbounds %"struct.metal::tensor", ptr %5, i64 0, i32 0
  store ptr addrspace(1) %0, ptr %8, align 8, !tbaa !36
  %9 = getelementptr inbounds %"struct.metal::tensor", ptr %6, i64 0, i32 0
  store ptr addrspace(1) %1, ptr %9, align 8, !tbaa !36
  %10 = getelementptr inbounds %"struct.metal::tensor", ptr %7, i64 0, i32 0
  store ptr addrspace(1) %2, ptr %10, align 8, !tbaa !36
  %11 = bitcast ptr %4 to ptr
  call void @llvm.lifetime.start.p0(i64 20, ptr nonnull %11) #6
  call void @llvm.memcpy.p0.p0.i64(ptr noundef nonnull align 4 dereferenceable(20) %11, ptr noundef nonnull align 4 dereferenceable(20) @_ZTAXtlN3mpp10tensor_ops19matmul2d_descriptorELi8ELi8ELi8EEE, i64 20, i1 false) #6, !tbaa.struct !41
  %12 = bitcast ptr %5 to ptr
  %13 = bitcast ptr %6 to ptr
  %14 = bitcast ptr %7 to ptr
  call void @__tensorops_impl_matmul2d_op_run_single_thread_dv_f32_dv_f32_dv_f32(ptr noundef nonnull align 4 dereferenceable(20) %4, ptr noundef nonnull %12, i32 noundef 0, ptr noundef nonnull %13, i32 noundef 0, ptr noundef nonnull %14, i32 noundef 0) #7
  call void @llvm.lifetime.end.p0(i64 20, ptr nonnull %11) #6
  ret void
}

; Function Attrs: convergent nounwind
define void @mm_simdgroup_float(ptr addrspace(1) %0, ptr addrspace(1) %1, ptr addrspace(1) %2) local_unnamed_addr #1 {
  %4 = alloca %"struct.mpp::tensor_ops::matmul2d_descriptor", align 4
  %5 = alloca %"struct.metal::tensor", align 8
  %6 = alloca %"struct.metal::tensor", align 8
  %7 = alloca %"struct.metal::tensor", align 8
  %8 = getelementptr inbounds %"struct.metal::tensor", ptr %5, i64 0, i32 0
  store ptr addrspace(1) %0, ptr %8, align 8, !tbaa !36
  %9 = getelementptr inbounds %"struct.metal::tensor", ptr %6, i64 0, i32 0
  store ptr addrspace(1) %1, ptr %9, align 8, !tbaa !36
  %10 = getelementptr inbounds %"struct.metal::tensor", ptr %7, i64 0, i32 0
  store ptr addrspace(1) %2, ptr %10, align 8, !tbaa !36
  %11 = tail call i32 @air.get_simdgroup_size.i32() #8
  %12 = bitcast ptr %4 to ptr
  call void @llvm.lifetime.start.p0(i64 20, ptr nonnull %12) #6
  call void @llvm.memcpy.p0.p0.i64(ptr noundef nonnull align 4 dereferenceable(20) %12, ptr noundef nonnull align 4 dereferenceable(20) @_ZTAXtlN3mpp10tensor_ops19matmul2d_descriptorELi8ELi8ELi8EEE, i64 20, i1 false) #6, !tbaa.struct !41
  %13 = bitcast ptr %5 to ptr
  %14 = bitcast ptr %6 to ptr
  %15 = bitcast ptr %7 to ptr
  call void @__tensorops_impl_matmul2d_op_run_dv_f32_dv_f32_dv_f32(ptr noundef nonnull align 4 dereferenceable(20) %4, ptr noundef nonnull %13, i32 noundef 0, ptr noundef nonnull %14, i32 noundef 0, ptr noundef nonnull %15, i32 noundef 0, i32 noundef %11) #7
  call void @llvm.lifetime.end.p0(i64 20, ptr nonnull %12) #6
  ret void
}

; Function Attrs: convergent nounwind
define void @mm_simdgroups4_float(ptr addrspace(1) %0, ptr addrspace(1) %1, ptr addrspace(1) %2) local_unnamed_addr #1 {
  %4 = alloca %"struct.mpp::tensor_ops::matmul2d_descriptor", align 4
  %5 = alloca %"struct.metal::tensor", align 8
  %6 = alloca %"struct.metal::tensor", align 8
  %7 = alloca %"struct.metal::tensor", align 8
  %8 = getelementptr inbounds %"struct.metal::tensor", ptr %5, i64 0, i32 0
  store ptr addrspace(1) %0, ptr %8, align 8, !tbaa !36
  %9 = getelementptr inbounds %"struct.metal::tensor", ptr %6, i64 0, i32 0
  store ptr addrspace(1) %1, ptr %9, align 8, !tbaa !36
  %10 = getelementptr inbounds %"struct.metal::tensor", ptr %7, i64 0, i32 0
  store ptr addrspace(1) %2, ptr %10, align 8, !tbaa !36
  %11 = tail call i32 @air.get_simdgroup_size.i32() #8
  %12 = shl i32 %11, 2
  %13 = bitcast ptr %4 to ptr
  call void @llvm.lifetime.start.p0(i64 20, ptr nonnull %13) #6
  call void @llvm.memcpy.p0.p0.i64(ptr noundef nonnull align 4 dereferenceable(20) %13, ptr noundef nonnull align 4 dereferenceable(20) @_ZTAXtlN3mpp10tensor_ops19matmul2d_descriptorELi8ELi8ELi8EEE, i64 20, i1 false) #6, !tbaa.struct !41
  %14 = bitcast ptr %5 to ptr
  %15 = bitcast ptr %6 to ptr
  %16 = bitcast ptr %7 to ptr
  call void @__tensorops_impl_matmul2d_op_run_dv_f32_dv_f32_dv_f32(ptr noundef nonnull align 4 dereferenceable(20) %4, ptr noundef nonnull %14, i32 noundef 0, ptr noundef nonnull %15, i32 noundef 0, ptr noundef nonnull %16, i32 noundef 0, i32 noundef %12) #7
  call void @llvm.lifetime.end.p0(i64 20, ptr nonnull %13) #6
  ret void
}

; Function Attrs: convergent mustprogress nounwind
define void @mm_thread_half(ptr addrspace(1) %0, ptr addrspace(1) %1, ptr addrspace(1) %2) local_unnamed_addr #0 {
  %4 = alloca %"struct.mpp::tensor_ops::matmul2d_descriptor", align 4
  %5 = alloca %"struct.metal::tensor.2", align 8
  %6 = alloca %"struct.metal::tensor.2", align 8
  %7 = alloca %"struct.metal::tensor.2", align 8
  %8 = getelementptr inbounds %"struct.metal::tensor.2", ptr %5, i64 0, i32 0
  store ptr addrspace(1) %0, ptr %8, align 8, !tbaa !48
  %9 = getelementptr inbounds %"struct.metal::tensor.2", ptr %6, i64 0, i32 0
  store ptr addrspace(1) %1, ptr %9, align 8, !tbaa !48
  %10 = getelementptr inbounds %"struct.metal::tensor.2", ptr %7, i64 0, i32 0
  store ptr addrspace(1) %2, ptr %10, align 8, !tbaa !48
  %11 = bitcast ptr %4 to ptr
  call void @llvm.lifetime.start.p0(i64 20, ptr nonnull %11) #6
  call void @llvm.memcpy.p0.p0.i64(ptr noundef nonnull align 4 dereferenceable(20) %11, ptr noundef nonnull align 4 dereferenceable(20) @_ZTAXtlN3mpp10tensor_ops19matmul2d_descriptorELi8ELi8ELi8EEE, i64 20, i1 false) #6, !tbaa.struct !41
  %12 = bitcast ptr %5 to ptr
  %13 = bitcast ptr %6 to ptr
  %14 = bitcast ptr %7 to ptr
  call void @__tensorops_impl_matmul2d_op_run_single_thread_dv_f16_dv_f16_dv_f16(ptr noundef nonnull align 4 dereferenceable(20) %4, ptr noundef nonnull %12, i32 noundef 0, ptr noundef nonnull %13, i32 noundef 0, ptr noundef nonnull %14, i32 noundef 0) #7
  call void @llvm.lifetime.end.p0(i64 20, ptr nonnull %11) #6
  ret void
}

; Function Attrs: convergent nounwind
define void @mm_simdgroup_half(ptr addrspace(1) %0, ptr addrspace(1) %1, ptr addrspace(1) %2) local_unnamed_addr #1 {
  %4 = alloca %"struct.mpp::tensor_ops::matmul2d_descriptor", align 4
  %5 = alloca %"struct.metal::tensor.2", align 8
  %6 = alloca %"struct.metal::tensor.2", align 8
  %7 = alloca %"struct.metal::tensor.2", align 8
  %8 = getelementptr inbounds %"struct.metal::tensor.2", ptr %5, i64 0, i32 0
  store ptr addrspace(1) %0, ptr %8, align 8, !tbaa !48
  %9 = getelementptr inbounds %"struct.metal::tensor.2", ptr %6, i64 0, i32 0
  store ptr addrspace(1) %1, ptr %9, align 8, !tbaa !48
  %10 = getelementptr inbounds %"struct.metal::tensor.2", ptr %7, i64 0, i32 0
  store ptr addrspace(1) %2, ptr %10, align 8, !tbaa !48
  %11 = tail call i32 @air.get_simdgroup_size.i32() #8
  %12 = bitcast ptr %4 to ptr
  call void @llvm.lifetime.start.p0(i64 20, ptr nonnull %12) #6
  call void @llvm.memcpy.p0.p0.i64(ptr noundef nonnull align 4 dereferenceable(20) %12, ptr noundef nonnull align 4 dereferenceable(20) @_ZTAXtlN3mpp10tensor_ops19matmul2d_descriptorELi8ELi8ELi8EEE, i64 20, i1 false) #6, !tbaa.struct !41
  %13 = bitcast ptr %5 to ptr
  %14 = bitcast ptr %6 to ptr
  %15 = bitcast ptr %7 to ptr
  call void @__tensorops_impl_matmul2d_op_run_dv_f16_dv_f16_dv_f16(ptr noundef nonnull align 4 dereferenceable(20) %4, ptr noundef nonnull %13, i32 noundef 0, ptr noundef nonnull %14, i32 noundef 0, ptr noundef nonnull %15, i32 noundef 0, i32 noundef %11) #7
  call void @llvm.lifetime.end.p0(i64 20, ptr nonnull %12) #6
  ret void
}

; Function Attrs: convergent nounwind
define void @mm_simdgroups4_half(ptr addrspace(1) %0, ptr addrspace(1) %1, ptr addrspace(1) %2) local_unnamed_addr #1 {
  %4 = alloca %"struct.mpp::tensor_ops::matmul2d_descriptor", align 4
  %5 = alloca %"struct.metal::tensor.2", align 8
  %6 = alloca %"struct.metal::tensor.2", align 8
  %7 = alloca %"struct.metal::tensor.2", align 8
  %8 = getelementptr inbounds %"struct.metal::tensor.2", ptr %5, i64 0, i32 0
  store ptr addrspace(1) %0, ptr %8, align 8, !tbaa !48
  %9 = getelementptr inbounds %"struct.metal::tensor.2", ptr %6, i64 0, i32 0
  store ptr addrspace(1) %1, ptr %9, align 8, !tbaa !48
  %10 = getelementptr inbounds %"struct.metal::tensor.2", ptr %7, i64 0, i32 0
  store ptr addrspace(1) %2, ptr %10, align 8, !tbaa !48
  %11 = tail call i32 @air.get_simdgroup_size.i32() #8
  %12 = shl i32 %11, 2
  %13 = bitcast ptr %4 to ptr
  call void @llvm.lifetime.start.p0(i64 20, ptr nonnull %13) #6
  call void @llvm.memcpy.p0.p0.i64(ptr noundef nonnull align 4 dereferenceable(20) %13, ptr noundef nonnull align 4 dereferenceable(20) @_ZTAXtlN3mpp10tensor_ops19matmul2d_descriptorELi8ELi8ELi8EEE, i64 20, i1 false) #6, !tbaa.struct !41
  %14 = bitcast ptr %5 to ptr
  %15 = bitcast ptr %6 to ptr
  %16 = bitcast ptr %7 to ptr
  call void @__tensorops_impl_matmul2d_op_run_dv_f16_dv_f16_dv_f16(ptr noundef nonnull align 4 dereferenceable(20) %4, ptr noundef nonnull %14, i32 noundef 0, ptr noundef nonnull %15, i32 noundef 0, ptr noundef nonnull %16, i32 noundef 0, i32 noundef %12) #7
  call void @llvm.lifetime.end.p0(i64 20, ptr nonnull %13) #6
  ret void
}

; Function Attrs: convergent mustprogress nounwind
define void @mm_tn_float(ptr addrspace(1) %0, ptr addrspace(1) %1, ptr addrspace(1) %2) local_unnamed_addr #0 {
  %4 = alloca %"struct.mpp::tensor_ops::matmul2d_descriptor", align 4
  %5 = alloca %"struct.metal::tensor", align 8
  %6 = alloca %"struct.metal::tensor", align 8
  %7 = alloca %"struct.metal::tensor", align 8
  %8 = getelementptr inbounds %"struct.metal::tensor", ptr %5, i64 0, i32 0
  store ptr addrspace(1) %0, ptr %8, align 8, !tbaa !36
  %9 = getelementptr inbounds %"struct.metal::tensor", ptr %6, i64 0, i32 0
  store ptr addrspace(1) %1, ptr %9, align 8, !tbaa !36
  %10 = getelementptr inbounds %"struct.metal::tensor", ptr %7, i64 0, i32 0
  store ptr addrspace(1) %2, ptr %10, align 8, !tbaa !36
  %11 = bitcast ptr %4 to ptr
  call void @llvm.lifetime.start.p0(i64 20, ptr nonnull %11) #6
  call void @llvm.memcpy.p0.p0.i64(ptr noundef nonnull align 4 dereferenceable(20) %11, ptr noundef nonnull align 4 dereferenceable(20) @_ZTAXtlN3mpp10tensor_ops19matmul2d_descriptorELi8ELi8ELi8ELb1EEE, i64 20, i1 false) #6, !tbaa.struct !41
  %12 = bitcast ptr %5 to ptr
  %13 = bitcast ptr %6 to ptr
  %14 = bitcast ptr %7 to ptr
  call void @__tensorops_impl_matmul2d_op_run_single_thread_dv_f32_dv_f32_dv_f32(ptr noundef nonnull align 4 dereferenceable(20) %4, ptr noundef nonnull %12, i32 noundef 0, ptr noundef nonnull %13, i32 noundef 0, ptr noundef nonnull %14, i32 noundef 0) #7
  call void @llvm.lifetime.end.p0(i64 20, ptr nonnull %11) #6
  ret void
}

; Function Attrs: convergent mustprogress nounwind
define void @mm_nt_float(ptr addrspace(1) %0, ptr addrspace(1) %1, ptr addrspace(1) %2) local_unnamed_addr #0 {
  %4 = alloca %"struct.mpp::tensor_ops::matmul2d_descriptor", align 4
  %5 = alloca %"struct.metal::tensor", align 8
  %6 = alloca %"struct.metal::tensor", align 8
  %7 = alloca %"struct.metal::tensor", align 8
  %8 = getelementptr inbounds %"struct.metal::tensor", ptr %5, i64 0, i32 0
  store ptr addrspace(1) %0, ptr %8, align 8, !tbaa !36
  %9 = getelementptr inbounds %"struct.metal::tensor", ptr %6, i64 0, i32 0
  store ptr addrspace(1) %1, ptr %9, align 8, !tbaa !36
  %10 = getelementptr inbounds %"struct.metal::tensor", ptr %7, i64 0, i32 0
  store ptr addrspace(1) %2, ptr %10, align 8, !tbaa !36
  %11 = bitcast ptr %4 to ptr
  call void @llvm.lifetime.start.p0(i64 20, ptr nonnull %11) #6
  call void @llvm.memcpy.p0.p0.i64(ptr noundef nonnull align 4 dereferenceable(20) %11, ptr noundef nonnull align 4 dereferenceable(20) @_ZTAXtlN3mpp10tensor_ops19matmul2d_descriptorELi8ELi8ELi8ELb0ELb1EEE, i64 20, i1 false) #6, !tbaa.struct !41
  %12 = bitcast ptr %5 to ptr
  %13 = bitcast ptr %6 to ptr
  %14 = bitcast ptr %7 to ptr
  call void @__tensorops_impl_matmul2d_op_run_single_thread_dv_f32_dv_f32_dv_f32(ptr noundef nonnull align 4 dereferenceable(20) %4, ptr noundef nonnull %12, i32 noundef 0, ptr noundef nonnull %13, i32 noundef 0, ptr noundef nonnull %14, i32 noundef 0) #7
  call void @llvm.lifetime.end.p0(i64 20, ptr nonnull %11) #6
  ret void
}

; Function Attrs: convergent mustprogress nounwind
define void @mm_tt_float(ptr addrspace(1) %0, ptr addrspace(1) %1, ptr addrspace(1) %2) local_unnamed_addr #0 {
  %4 = alloca %"struct.mpp::tensor_ops::matmul2d_descriptor", align 4
  %5 = alloca %"struct.metal::tensor", align 8
  %6 = alloca %"struct.metal::tensor", align 8
  %7 = alloca %"struct.metal::tensor", align 8
  %8 = getelementptr inbounds %"struct.metal::tensor", ptr %5, i64 0, i32 0
  store ptr addrspace(1) %0, ptr %8, align 8, !tbaa !36
  %9 = getelementptr inbounds %"struct.metal::tensor", ptr %6, i64 0, i32 0
  store ptr addrspace(1) %1, ptr %9, align 8, !tbaa !36
  %10 = getelementptr inbounds %"struct.metal::tensor", ptr %7, i64 0, i32 0
  store ptr addrspace(1) %2, ptr %10, align 8, !tbaa !36
  %11 = bitcast ptr %4 to ptr
  call void @llvm.lifetime.start.p0(i64 20, ptr nonnull %11) #6
  call void @llvm.memcpy.p0.p0.i64(ptr noundef nonnull align 4 dereferenceable(20) %11, ptr noundef nonnull align 4 dereferenceable(20) @_ZTAXtlN3mpp10tensor_ops19matmul2d_descriptorELi8ELi8ELi8ELb1ELb1EEE, i64 20, i1 false) #6, !tbaa.struct !41
  %12 = bitcast ptr %5 to ptr
  %13 = bitcast ptr %6 to ptr
  %14 = bitcast ptr %7 to ptr
  call void @__tensorops_impl_matmul2d_op_run_single_thread_dv_f32_dv_f32_dv_f32(ptr noundef nonnull align 4 dereferenceable(20) %4, ptr noundef nonnull %12, i32 noundef 0, ptr noundef nonnull %13, i32 noundef 0, ptr noundef nonnull %14, i32 noundef 0) #7
  call void @llvm.lifetime.end.p0(i64 20, ptr nonnull %11) #6
  ret void
}

; Function Attrs: convergent mustprogress nounwind
define void @mm_dynamic_k_float(ptr addrspace(1) %0, ptr addrspace(1) %1, ptr addrspace(1) %2) local_unnamed_addr #0 {
  %4 = alloca %"struct.mpp::tensor_ops::matmul2d_descriptor", align 4
  %5 = alloca %"struct.metal::tensor", align 8
  %6 = alloca %"struct.metal::tensor", align 8
  %7 = alloca %"struct.metal::tensor", align 8
  %8 = getelementptr inbounds %"struct.metal::tensor", ptr %5, i64 0, i32 0
  store ptr addrspace(1) %0, ptr %8, align 8, !tbaa !36
  %9 = getelementptr inbounds %"struct.metal::tensor", ptr %6, i64 0, i32 0
  store ptr addrspace(1) %1, ptr %9, align 8, !tbaa !36
  %10 = getelementptr inbounds %"struct.metal::tensor", ptr %7, i64 0, i32 0
  store ptr addrspace(1) %2, ptr %10, align 8, !tbaa !36
  %11 = bitcast ptr %4 to ptr
  call void @llvm.lifetime.start.p0(i64 20, ptr nonnull %11) #6
  call void @llvm.memcpy.p0.p0.i64(ptr noundef nonnull align 4 dereferenceable(20) %11, ptr noundef nonnull align 4 dereferenceable(20) @_ZTAXtlN3mpp10tensor_ops19matmul2d_descriptorELi8ELi8ELin1EEE, i64 20, i1 false) #6, !tbaa.struct !41
  %12 = bitcast ptr %5 to ptr
  %13 = bitcast ptr %6 to ptr
  %14 = bitcast ptr %7 to ptr
  call void @__tensorops_impl_matmul2d_op_run_single_thread_dv_f32_dv_f32_dv_f32(ptr noundef nonnull align 4 dereferenceable(20) %4, ptr noundef nonnull %12, i32 noundef 0, ptr noundef nonnull %13, i32 noundef 0, ptr noundef nonnull %14, i32 noundef 0) #7
  call void @llvm.lifetime.end.p0(i64 20, ptr nonnull %11) #6
  ret void
}

; Function Attrs: convergent mustprogress nounwind
define void @mm_accumulate_float(ptr addrspace(1) %0, ptr addrspace(1) %1, ptr addrspace(1) %2) local_unnamed_addr #0 {
  %4 = alloca %"struct.mpp::tensor_ops::matmul2d_descriptor", align 4
  %5 = alloca %"struct.metal::tensor", align 8
  %6 = alloca %"struct.metal::tensor", align 8
  %7 = alloca %"struct.metal::tensor", align 8
  %8 = getelementptr inbounds %"struct.metal::tensor", ptr %5, i64 0, i32 0
  store ptr addrspace(1) %0, ptr %8, align 8, !tbaa !36
  %9 = getelementptr inbounds %"struct.metal::tensor", ptr %6, i64 0, i32 0
  store ptr addrspace(1) %1, ptr %9, align 8, !tbaa !36
  %10 = getelementptr inbounds %"struct.metal::tensor", ptr %7, i64 0, i32 0
  store ptr addrspace(1) %2, ptr %10, align 8, !tbaa !36
  %11 = bitcast ptr %4 to ptr
  call void @llvm.lifetime.start.p0(i64 20, ptr nonnull %11) #6
  call void @llvm.memcpy.p0.p0.i64(ptr noundef nonnull align 4 dereferenceable(20) %11, ptr noundef nonnull align 4 dereferenceable(20) @_ZTAXtlN3mpp10tensor_ops19matmul2d_descriptorELi8ELi8ELi8ELb0ELb0ELb0ELNS1_4modeE1EEE, i64 20, i1 false) #6, !tbaa.struct !41
  %12 = bitcast ptr %5 to ptr
  %13 = bitcast ptr %6 to ptr
  %14 = bitcast ptr %7 to ptr
  call void @__tensorops_impl_matmul2d_op_run_single_thread_dv_f32_dv_f32_dv_f32(ptr noundef nonnull align 4 dereferenceable(20) %4, ptr noundef nonnull %12, i32 noundef 0, ptr noundef nonnull %13, i32 noundef 0, ptr noundef nonnull %14, i32 noundef 0) #7
  call void @llvm.lifetime.end.p0(i64 20, ptr nonnull %11) #6
  ret void
}

; Function Attrs: convergent
declare void @__tensorops_impl_matmul2d_op_run_single_thread_dv_f32_dv_f32_dv_f32(ptr noundef nonnull align 4 dereferenceable(20), ptr noundef, i32 noundef, ptr noundef, i32 noundef, ptr noundef, i32 noundef) local_unnamed_addr #2 section "air.externally_defined"

; Function Attrs: convergent
declare void @__tensorops_impl_matmul2d_op_run_dv_f32_dv_f32_dv_f32(ptr noundef nonnull align 4 dereferenceable(20), ptr noundef, i32 noundef, ptr noundef, i32 noundef, ptr noundef, i32 noundef, i32 noundef) local_unnamed_addr #2 section "air.externally_defined"

; Function Attrs: mustprogress nofree nosync nounwind willreturn memory(none)
declare i32 @air.get_simdgroup_size.i32() local_unnamed_addr #3

; Function Attrs: convergent
declare void @__tensorops_impl_matmul2d_op_run_single_thread_dv_f16_dv_f16_dv_f16(ptr noundef nonnull align 4 dereferenceable(20), ptr noundef, i32 noundef, ptr noundef, i32 noundef, ptr noundef, i32 noundef) local_unnamed_addr #2 section "air.externally_defined"

; Function Attrs: convergent
declare void @__tensorops_impl_matmul2d_op_run_dv_f16_dv_f16_dv_f16(ptr noundef nonnull align 4 dereferenceable(20), ptr noundef, i32 noundef, ptr noundef, i32 noundef, ptr noundef, i32 noundef, i32 noundef) local_unnamed_addr #2 section "air.externally_defined"

; Function Attrs: nocallback nofree nosync nounwind willreturn memory(argmem: readwrite)
declare void @llvm.lifetime.start.p0(i64 immarg, ptr nocapture) #4

; Function Attrs: nocallback nofree nosync nounwind willreturn memory(argmem: readwrite)
declare void @llvm.lifetime.end.p0(i64 immarg, ptr nocapture) #4

; Function Attrs: nocallback nofree nounwind willreturn memory(argmem: readwrite)
declare void @llvm.memcpy.p0.p0.i64(ptr noalias nocapture writeonly, ptr noalias nocapture readonly, i64, i1 immarg) #5

attributes #0 = { convergent mustprogress nounwind "approx-func-fp-math"="true" "frame-pointer"="all" "min-legal-vector-width"="0" "no-builtins" "no-infs-fp-math"="true" "no-nans-fp-math"="true" "no-signed-zeros-fp-math"="true" "no-trapping-math"="true" "stack-protector-buffer-size"="8" "unsafe-fp-math"="true" }
attributes #1 = { convergent nounwind "approx-func-fp-math"="true" "frame-pointer"="all" "min-legal-vector-width"="0" "no-builtins" "no-infs-fp-math"="true" "no-nans-fp-math"="true" "no-signed-zeros-fp-math"="true" "no-trapping-math"="true" "stack-protector-buffer-size"="8" "unsafe-fp-math"="true" }
attributes #2 = { convergent "approx-func-fp-math"="true" "frame-pointer"="all" "no-builtins" "no-infs-fp-math"="true" "no-nans-fp-math"="true" "no-signed-zeros-fp-math"="true" "no-trapping-math"="true" "stack-protector-buffer-size"="8" "unsafe-fp-math"="true" }
attributes #3 = { mustprogress nofree nosync nounwind willreturn memory(none) }
attributes #4 = { nocallback nofree nosync nounwind willreturn memory(argmem: readwrite) }
attributes #5 = { nocallback nofree nounwind willreturn memory(argmem: readwrite) }
attributes #6 = { nounwind }
attributes #7 = { convergent nobuiltin nounwind "no-builtins" }
attributes #8 = { nounwind willreturn memory(none) }

!llvm.module.flags = !{!0, !1, !2, !3, !4, !5, !6, !7, !8}
!air.kernel = !{!9, !15, !16, !17, !22, !23, !24, !25, !26, !27, !28}
!air.compile_options = !{!29, !30, !31}
!llvm.ident = !{!32}
!air.version = !{!33}
!air.language_version = !{!34}
!air.source_file_name = !{!35}

!0 = !{i32 2, !"SDK Version", [2 x i32] [i32 26, i32 2]}
!1 = !{i32 1, !"wchar_size", i32 4}
!2 = !{i32 7, !"frame-pointer", i32 2}
!3 = !{i32 7, !"air.max_device_buffers", i32 31}
!4 = !{i32 7, !"air.max_constant_buffers", i32 31}
!5 = !{i32 7, !"air.max_threadgroup_buffers", i32 31}
!6 = !{i32 7, !"air.max_textures", i32 128}
!7 = !{i32 7, !"air.max_read_write_textures", i32 8}
!8 = !{i32 7, !"air.max_samplers", i32 16}
!9 = !{ptr @mm_thread_float, !10, !11}
!10 = !{}
!11 = !{!12, !13, !14}
!12 = !{i32 0, !"air.tensor", !"air.location_index", i32 0, i32 1, !"air.read_write", !"air.address_space", i32 1, !"air.arg_type_name", !"tensor<float, dextents<int, 2>>", !"air.arg_name", !"a"}
!13 = !{i32 1, !"air.tensor", !"air.location_index", i32 1, i32 1, !"air.read_write", !"air.address_space", i32 1, !"air.arg_type_name", !"tensor<float, dextents<int, 2>>", !"air.arg_name", !"b"}
!14 = !{i32 2, !"air.tensor", !"air.location_index", i32 2, i32 1, !"air.read_write", !"air.address_space", i32 1, !"air.arg_type_name", !"tensor<float, dextents<int, 2>>", !"air.arg_name", !"c"}
!15 = !{ptr @mm_simdgroup_float, !10, !11}
!16 = !{ptr @mm_simdgroups4_float, !10, !11}
!17 = !{ptr @mm_thread_half, !10, !18}
!18 = !{!19, !20, !21}
!19 = !{i32 0, !"air.tensor", !"air.location_index", i32 0, i32 1, !"air.read_write", !"air.address_space", i32 1, !"air.arg_type_name", !"tensor<half, dextents<int, 2>>", !"air.arg_name", !"a"}
!20 = !{i32 1, !"air.tensor", !"air.location_index", i32 1, i32 1, !"air.read_write", !"air.address_space", i32 1, !"air.arg_type_name", !"tensor<half, dextents<int, 2>>", !"air.arg_name", !"b"}
!21 = !{i32 2, !"air.tensor", !"air.location_index", i32 2, i32 1, !"air.read_write", !"air.address_space", i32 1, !"air.arg_type_name", !"tensor<half, dextents<int, 2>>", !"air.arg_name", !"c"}
!22 = !{ptr @mm_simdgroup_half, !10, !18}
!23 = !{ptr @mm_simdgroups4_half, !10, !18}
!24 = !{ptr @mm_tn_float, !10, !11}
!25 = !{ptr @mm_nt_float, !10, !11}
!26 = !{ptr @mm_tt_float, !10, !11}
!27 = !{ptr @mm_dynamic_k_float, !10, !11}
!28 = !{ptr @mm_accumulate_float, !10, !11}
!29 = !{!"air.compile.denorms_disable"}
!30 = !{!"air.compile.fast_math_enable"}
!31 = !{!"air.compile.framebuffer_fetch_enable"}
!32 = !{!"Apple metal version 32023.864 (metalfe-32023.864)"}
!33 = !{i32 2, i32 8, i32 0}
!34 = !{!"Metal", i32 4, i32 0, i32 0}
!35 = !{!"tensor_matmul.metal"}
!36 = !{!37, !38, i64 0}
!37 = !{!"_ZTSN5metal6tensorIU9MTLdevicefNS_7extentsIiJLm18446744073709551615ELm18446744073709551615EEEENS_13tensor_handleEJEEE", !38, i64 0}
!38 = !{!"__metal_tensor_t", !39, i64 0}
!39 = !{!"omnipotent char", !40, i64 0}
!40 = !{!"Simple C++ TBAA"}
!41 = !{i64 0, i64 4, !42, i64 4, i64 4, !42, i64 8, i64 4, !42, i64 12, i64 1, !44, i64 13, i64 1, !44, i64 14, i64 1, !44, i64 16, i64 4, !46}
!42 = !{!43, !43, i64 0}
!43 = !{!"int", !39, i64 0}
!44 = !{!45, !45, i64 0}
!45 = !{!"bool", !39, i64 0}
!46 = !{!47, !47, i64 0}
!47 = !{!"_ZTSN3mpp10tensor_ops19matmul2d_descriptor4modeE", !39, i64 0}
!48 = !{!49, !38, i64 0}
!49 = !{!"_ZTSN5metal6tensorIU9MTLdeviceDhNS_7extentsIiJLm18446744073709551615ELm18446744073709551615EEEENS_13tensor_handleEJEEE", !38, i64 0}
