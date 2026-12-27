; ModuleID = 'tensor_inline'
source_filename = "tensor_inline.metal"
target datalayout = "e-p:64:64:64-i1:8:8-i8:8:8-i16:16:16-i32:32:32-i64:64:64-f32:32:32-f64:64:64-v16:16:16-v24:32:32-v32:32:32-v48:64:64-v64:64:64-v96:128:128-v128:128:128-v192:256:256-v256:256:256-v512:512:512-v1024:1024:1024-n8:16:32"
target triple = "air64_v28-apple-macosx26.0.0"

%"struct.metal::array" = type { [2 x i32] }

; Function Attrs: nounwind
define void @tensor_inline_thread(ptr addrspace(1) nocapture noundef writeonly "air-buffer-no-alias" %0, i32 noundef %1) local_unnamed_addr #0 {
  %3 = alloca [2 x i32], align 4
  %4 = alloca %"struct.metal::array", align 4
  %5 = alloca %"struct.metal::array", align 4
  %6 = alloca [16 x float], align 4
  %7 = tail call i64 @_ZN5metal6tensorIfNS_7extentsIiJLm18446744073709551615ELm18446744073709551615EEEENS_13tensor_inlineEJEEE.MTL_SIZEAS() #7
  %8 = alloca i8, i64 %7, align 8
  %9 = bitcast ptr %6 to ptr
  call void @llvm.lifetime.start.p0(i64 64, ptr nonnull %9) #7
  br label %30

10:                                               ; preds = %30
  call void @llvm.lifetime.start.p0(i64 -1, ptr nonnull %8)
  %11 = bitcast ptr %8 to ptr
  %12 = bitcast ptr %4 to ptr
  call void @llvm.lifetime.start.p0(i64 8, ptr nonnull %12) #7
  %13 = getelementptr inbounds %"struct.metal::array", ptr %4, i64 0, i32 0, i64 0
  store i32 4, ptr %13, align 4, !tbaa !26
  %14 = getelementptr inbounds %"struct.metal::array", ptr %4, i64 0, i32 0, i64 1
  store i32 4, ptr %14, align 4, !tbaa !26
  %15 = bitcast ptr %5 to ptr
  call void @llvm.lifetime.start.p0(i64 8, ptr nonnull %15) #7
  %16 = getelementptr inbounds %"struct.metal::array", ptr %5, i64 0, i32 0, i64 0
  store i32 1, ptr %16, align 4, !tbaa !26
  %17 = getelementptr inbounds %"struct.metal::array", ptr %5, i64 0, i32 0, i64 1
  store i32 4, ptr %17, align 4, !tbaa !26
  call void @air.init_strided_private_tensor.i32.private(ptr nocapture nonnull writeonly %11, i16 2, ptr nonnull readnone %9, ptr nocapture nonnull readonly %12, ptr nocapture nonnull readonly %15, i8 0) #8
  call void @llvm.lifetime.end.p0(i64 8, ptr nonnull %15) #7
  call void @llvm.lifetime.end.p0(i64 8, ptr nonnull %12) #7
  %18 = and i32 %1, 3
  %19 = bitcast ptr %3 to ptr
  call void @llvm.lifetime.start.p0(i64 8, ptr nonnull %19)
  %20 = getelementptr inbounds [2 x i32], ptr %3, i64 0, i64 0
  store i32 %18, ptr %20, align 4, !tbaa !26
  %21 = getelementptr inbounds [2 x i32], ptr %3, i64 0, i64 1
  store i32 1, ptr %21, align 4, !tbaa !26
  %22 = call ptr @air.get_data_pointer_private_tensor.s.i32.private(ptr nocapture nonnull readonly %11, i16 2, ptr nocapture nonnull readonly %19) #8
  %23 = bitcast ptr %22 to ptr
  call void @llvm.lifetime.end.p0(i64 8, ptr nonnull %19)
  %24 = load float, ptr %23, align 4, !tbaa !30
  %25 = call i32 @air.get_extent_private_tensor.i32(ptr nocapture nonnull readonly %11, i16 2, i16 0) #8
  %26 = call fast float @air.convert.f.f32.s.i32(i32 %25) #9
  %27 = fadd fast float %26, %24
  %28 = zext i32 %1 to i64
  %29 = getelementptr inbounds float, ptr addrspace(1) %0, i64 %28
  store float %27, ptr addrspace(1) %29, align 4, !tbaa !30, !alias.scope !32
  call void @llvm.lifetime.end.p0(i64 -1, ptr nonnull %8) #7
  call void @llvm.lifetime.end.p0(i64 64, ptr nonnull %9) #7
  ret void

30:                                               ; preds = %30, %2
  %31 = phi i32 [ 0, %2 ], [ %36, %30 ]
  %32 = add i32 %31, %1
  %33 = tail call fast float @air.convert.f.f32.u.i32(i32 %32) #9
  %34 = zext i32 %31 to i64
  %35 = getelementptr inbounds [16 x float], ptr %6, i64 0, i64 %34
  store float %33, ptr %35, align 4, !tbaa !30
  %36 = add nuw nsw i32 %31, 1
  %37 = icmp eq i32 %36, 16
  br i1 %37, label %10, label %30, !llvm.loop !35
}

; Function Attrs: mustprogress nofree nosync nounwind willreturn memory(none)
declare float @air.convert.f.f32.u.i32(i32) local_unnamed_addr #1

; Function Attrs: mustprogress nofree nosync speculatable willreturn memory(none)
define linkonce_odr hidden i64 @_ZN5metal6tensorIfNS_7extentsIiJLm18446744073709551615ELm18446744073709551615EEEENS_13tensor_inlineEJEEE.MTL_SIZEAS() local_unnamed_addr #2 {
  %1 = tail call i16 @air.get_descriptor_size_tensor(i16 2, i16 4) #9
  %2 = zext i16 %1 to i64
  ret i64 %2
}

; Function Attrs: mustprogress nofree nosync nounwind willreturn memory(none)
declare i16 @air.get_descriptor_size_tensor(i16, i16) local_unnamed_addr #1

; Function Attrs: mustprogress nofree nosync nounwind willreturn memory(none)
declare float @air.convert.f.f32.s.i32(i32) local_unnamed_addr #1

; Function Attrs: convergent mustprogress nounwind willreturn
define void @tensor_inline_threadgroup(ptr addrspace(1) nocapture noundef writeonly "air-buffer-no-alias" %0, ptr addrspace(3) noundef "air-buffer-no-alias" %1, i32 noundef %2) local_unnamed_addr #3 {
  %4 = alloca [2 x i32], align 4
  %5 = alloca [2 x i32], align 4
  %6 = alloca %"struct.metal::array", align 4
  %7 = alloca %"struct.metal::array", align 4
  %8 = tail call i64 @_ZN5metal6tensorIU14MTLthreadgroupDhNS_7extentsIiJLm18446744073709551615ELm18446744073709551615EEEENS_13tensor_inlineEJEEE.MTL_SIZEAS() #7
  %9 = alloca i8, i64 %8, align 8
  call void @llvm.lifetime.start.p0(i64 -1, ptr nonnull %9)
  %10 = bitcast ptr %9 to ptr
  %11 = bitcast ptr addrspace(3) %1 to ptr addrspace(3)
  %12 = bitcast ptr %6 to ptr
  call void @llvm.lifetime.start.p0(i64 8, ptr nonnull %12) #7
  %13 = getelementptr inbounds %"struct.metal::array", ptr %6, i64 0, i32 0, i64 0
  store i32 8, ptr %13, align 4, !tbaa !26
  %14 = getelementptr inbounds %"struct.metal::array", ptr %6, i64 0, i32 0, i64 1
  store i32 8, ptr %14, align 4, !tbaa !26
  %15 = bitcast ptr %7 to ptr
  call void @llvm.lifetime.start.p0(i64 8, ptr nonnull %15) #7
  %16 = getelementptr inbounds %"struct.metal::array", ptr %7, i64 0, i32 0, i64 0
  store i32 1, ptr %16, align 4, !tbaa !26
  %17 = getelementptr inbounds %"struct.metal::array", ptr %7, i64 0, i32 0, i64 1
  store i32 8, ptr %17, align 4, !tbaa !26
  call void @air.init_strided_private_tensor.i32.local(ptr nocapture nonnull writeonly %10, i16 2, ptr addrspace(3) readnone %11, ptr nocapture nonnull readonly %12, ptr nocapture nonnull readonly %15, i8 1) #8
  call void @llvm.lifetime.end.p0(i64 8, ptr nonnull %15) #7
  call void @llvm.lifetime.end.p0(i64 8, ptr nonnull %12) #7
  %18 = tail call fast half @air.convert.f.f16.u.i32(i32 %2) #9
  %19 = and i32 %2, 7
  %20 = lshr i32 %2, 3
  %21 = and i32 %20, 7
  %22 = bitcast ptr %5 to ptr
  call void @llvm.lifetime.start.p0(i64 8, ptr nonnull %22)
  %23 = getelementptr inbounds [2 x i32], ptr %5, i64 0, i64 0
  store i32 %19, ptr %23, align 4, !tbaa !26
  %24 = getelementptr inbounds [2 x i32], ptr %5, i64 0, i64 1
  store i32 %21, ptr %24, align 4, !tbaa !26
  %25 = call ptr addrspace(3) @air.get_data_pointer_private_tensor.s.i32.local(ptr nocapture nonnull readonly %10, i16 2, ptr nocapture nonnull readonly %22) #8
  %26 = bitcast ptr addrspace(3) %25 to ptr addrspace(3)
  call void @llvm.lifetime.end.p0(i64 8, ptr nonnull %22)
  store half %18, ptr addrspace(3) %26, align 2, !tbaa !37
  tail call void @air.wg.barrier(i32 2, i32 1) #10
  %27 = bitcast ptr %4 to ptr
  call void @llvm.lifetime.start.p0(i64 8, ptr nonnull %27)
  %28 = getelementptr inbounds [2 x i32], ptr %4, i64 0, i64 0
  store i32 %21, ptr %28, align 4, !tbaa !26
  %29 = getelementptr inbounds [2 x i32], ptr %4, i64 0, i64 1
  store i32 %19, ptr %29, align 4, !tbaa !26
  %30 = call ptr addrspace(3) @air.get_data_pointer_private_tensor.s.i32.local(ptr nocapture nonnull readonly %10, i16 2, ptr nocapture nonnull readonly %27) #8
  %31 = bitcast ptr addrspace(3) %30 to ptr addrspace(3)
  call void @llvm.lifetime.end.p0(i64 8, ptr nonnull %27)
  %32 = load half, ptr addrspace(3) %31, align 2, !tbaa !37
  %33 = zext i32 %2 to i64
  %34 = getelementptr inbounds half, ptr addrspace(1) %0, i64 %33
  store half %32, ptr addrspace(1) %34, align 2, !tbaa !37, !alias.scope !39, !noalias !42
  call void @llvm.lifetime.end.p0(i64 -1, ptr nonnull %9) #7
  ret void
}

; Function Attrs: mustprogress nofree nosync speculatable willreturn memory(none)
define linkonce_odr hidden i64 @_ZN5metal6tensorIU14MTLthreadgroupDhNS_7extentsIiJLm18446744073709551615ELm18446744073709551615EEEENS_13tensor_inlineEJEEE.MTL_SIZEAS() local_unnamed_addr #2 {
  %1 = tail call i16 @air.get_descriptor_size_tensor(i16 2, i16 4) #9
  %2 = zext i16 %1 to i64
  ret i64 %2
}

; Function Attrs: mustprogress nofree nosync nounwind willreturn memory(none)
declare half @air.convert.f.f16.u.i32(i32) local_unnamed_addr #1

; Function Attrs: convergent mustprogress nounwind willreturn
declare void @air.wg.barrier(i32, i32) local_unnamed_addr #4

; Function Attrs: mustprogress nounwind willreturn memory(argmem: readwrite)
declare void @air.init_strided_private_tensor.i32.private(ptr nocapture writeonly, i16, ptr readnone, ptr nocapture readonly, ptr nocapture readonly, i8) local_unnamed_addr #5

; Function Attrs: mustprogress nounwind willreturn memory(argmem: readwrite)
declare ptr @air.get_data_pointer_private_tensor.s.i32.private(ptr nocapture readonly, i16, ptr nocapture readonly) local_unnamed_addr #5

; Function Attrs: mustprogress nounwind willreturn memory(argmem: readwrite)
declare i32 @air.get_extent_private_tensor.i32(ptr nocapture readonly, i16, i16) local_unnamed_addr #5

; Function Attrs: mustprogress nounwind willreturn memory(argmem: readwrite)
declare void @air.init_strided_private_tensor.i32.local(ptr nocapture writeonly, i16, ptr addrspace(3) readnone, ptr nocapture readonly, ptr nocapture readonly, i8) local_unnamed_addr #5

; Function Attrs: mustprogress nounwind willreturn memory(argmem: readwrite)
declare ptr addrspace(3) @air.get_data_pointer_private_tensor.s.i32.local(ptr nocapture readonly, i16, ptr nocapture readonly) local_unnamed_addr #5

; Function Attrs: nocallback nofree nosync nounwind willreturn memory(argmem: readwrite)
declare void @llvm.lifetime.start.p0(i64 immarg, ptr nocapture) #6

; Function Attrs: nocallback nofree nosync nounwind willreturn memory(argmem: readwrite)
declare void @llvm.lifetime.end.p0(i64 immarg, ptr nocapture) #6

attributes #0 = { nounwind "approx-func-fp-math"="true" "frame-pointer"="all" "min-legal-vector-width"="0" "no-builtins" "no-infs-fp-math"="true" "no-nans-fp-math"="true" "no-signed-zeros-fp-math"="true" "no-trapping-math"="true" "stack-protector-buffer-size"="8" "unsafe-fp-math"="true" }
attributes #1 = { mustprogress nofree nosync nounwind willreturn memory(none) }
attributes #2 = { mustprogress nofree nosync speculatable willreturn memory(none) "deferred-static-alloca-size" }
attributes #3 = { convergent mustprogress nounwind willreturn "approx-func-fp-math"="true" "frame-pointer"="all" "min-legal-vector-width"="0" "no-builtins" "no-infs-fp-math"="true" "no-nans-fp-math"="true" "no-signed-zeros-fp-math"="true" "no-trapping-math"="true" "stack-protector-buffer-size"="8" "unsafe-fp-math"="true" }
attributes #4 = { convergent mustprogress nounwind willreturn }
attributes #5 = { mustprogress nounwind willreturn memory(argmem: readwrite) }
attributes #6 = { nocallback nofree nosync nounwind willreturn memory(argmem: readwrite) }
attributes #7 = { nounwind }
attributes #8 = { nounwind willreturn memory(argmem: readwrite) }
attributes #9 = { nounwind willreturn memory(none) }
attributes #10 = { convergent nounwind willreturn }

!llvm.module.flags = !{!0, !1, !2, !3, !4, !5, !6, !7, !8}
!air.kernel = !{!9, !14}
!air.compile_options = !{!19, !20, !21}
!llvm.ident = !{!22}
!air.version = !{!23}
!air.language_version = !{!24}
!air.source_file_name = !{!25}

!0 = !{i32 2, !"SDK Version", [2 x i32] [i32 26, i32 2]}
!1 = !{i32 1, !"wchar_size", i32 4}
!2 = !{i32 7, !"frame-pointer", i32 2}
!3 = !{i32 7, !"air.max_device_buffers", i32 31}
!4 = !{i32 7, !"air.max_constant_buffers", i32 31}
!5 = !{i32 7, !"air.max_threadgroup_buffers", i32 31}
!6 = !{i32 7, !"air.max_textures", i32 128}
!7 = !{i32 7, !"air.max_read_write_textures", i32 8}
!8 = !{i32 7, !"air.max_samplers", i32 16}
!9 = !{ptr @tensor_inline_thread, !10, !11}
!10 = !{}
!11 = !{!12, !13}
!12 = !{i32 0, !"air.buffer", !"air.location_index", i32 0, i32 1, !"air.read_write", !"air.address_space", i32 1, !"air.arg_type_size", i32 4, !"air.arg_type_align_size", i32 4, !"air.arg_type_name", !"float", !"air.arg_name", !"o"}
!13 = !{i32 1, !"air.thread_position_in_grid", !"air.arg_type_name", !"uint", !"air.arg_name", !"i"}
!14 = !{ptr @tensor_inline_threadgroup, !10, !15}
!15 = !{!16, !17, !18}
!16 = !{i32 0, !"air.buffer", !"air.location_index", i32 0, i32 1, !"air.read_write", !"air.address_space", i32 1, !"air.arg_type_size", i32 2, !"air.arg_type_align_size", i32 2, !"air.arg_type_name", !"half", !"air.arg_name", !"o"}
!17 = !{i32 1, !"air.buffer", !"air.location_index", i32 0, i32 1, !"air.read_write", !"air.address_space", i32 3, !"air.arg_type_size", i32 2, !"air.arg_type_align_size", i32 2, !"air.arg_type_name", !"half", !"air.arg_name", !"g"}
!18 = !{i32 2, !"air.thread_position_in_threadgroup", !"air.arg_type_name", !"uint", !"air.arg_name", !"i"}
!19 = !{!"air.compile.denorms_disable"}
!20 = !{!"air.compile.fast_math_enable"}
!21 = !{!"air.compile.framebuffer_fetch_enable"}
!22 = !{!"Apple metal version 32023.864 (metalfe-32023.864)"}
!23 = !{i32 2, i32 8, i32 0}
!24 = !{!"Metal", i32 4, i32 0, i32 0}
!25 = !{!"tensor_inline.metal"}
!26 = !{!27, !27, i64 0}
!27 = !{!"int", !28, i64 0}
!28 = !{!"omnipotent char", !29, i64 0}
!29 = !{!"Simple C++ TBAA"}
!30 = !{!31, !31, i64 0}
!31 = !{!"float", !28, i64 0}
!32 = !{!33}
!33 = distinct !{!33, !34, !"air-alias-scope-arg(0)"}
!34 = distinct !{!34, !"air-alias-scopes(tensor_inline_thread)"}
!35 = distinct !{!35, !36}
!36 = !{!"llvm.loop.mustprogress"}
!37 = !{!38, !38, i64 0}
!38 = !{!"half", !28, i64 0}
!39 = !{!40}
!40 = distinct !{!40, !41, !"air-alias-scope-arg(0)"}
!41 = distinct !{!41, !"air-alias-scopes(tensor_inline_threadgroup)"}
!42 = !{!43}
!43 = distinct !{!43, !41, !"air-alias-scope-arg(1)"}
