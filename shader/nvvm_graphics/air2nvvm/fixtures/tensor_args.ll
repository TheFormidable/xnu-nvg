; ModuleID = 'tensor_args'
source_filename = "tensor_args.metal"
target datalayout = "e-p:64:64:64-i1:8:8-i8:8:8-i16:16:16-i32:32:32-i64:64:64-f32:32:32-f64:64:64-v16:16:16-v24:32:32-v32:32:32-v48:64:64-v64:64:64-v96:128:128-v128:128:128-v192:256:256-v256:256:256-v512:512:512-v1024:1024:1024-n8:16:32"
target triple = "air64_v28-apple-macosx26.0.0"

; Function Attrs: mustprogress nounwind willreturn
define void @tensor_args_float(ptr addrspace(1) %0, ptr addrspace(1) %1, ptr addrspace(1) nocapture noundef writeonly "air-buffer-no-alias" %2, <2 x i32> noundef %3) local_unnamed_addr #0 {
  %5 = alloca [2 x i32], align 4
  %6 = alloca [2 x i32], align 4
  %7 = tail call i32 @air.get_extent_global_tensor.i32(ptr addrspace(1) nocapture readonly %0, i16 2, i16 0) #3, !alias.scope !28, !noalias !31
  store i32 %7, ptr addrspace(1) %2, align 4, !tbaa !34, !alias.scope !38, !noalias !39
  %8 = tail call i32 @air.get_extent_global_tensor.i32(ptr addrspace(1) nocapture readonly %0, i16 2, i16 1) #3, !alias.scope !28, !noalias !31
  %9 = getelementptr inbounds i32, ptr addrspace(1) %2, i64 1
  store i32 %8, ptr addrspace(1) %9, align 4, !tbaa !34, !alias.scope !38, !noalias !39
  %10 = extractelement <2 x i32> %3, i64 0
  %11 = tail call i32 @air.get_extent_global_tensor.i32(ptr addrspace(1) nocapture readonly %1, i16 2, i16 0) #3, !alias.scope !40, !noalias !41
  %12 = icmp slt i32 %10, %11
  br i1 %12, label %13, label %30

13:                                               ; preds = %4
  %14 = extractelement <2 x i32> %3, i64 1
  %15 = tail call i32 @air.get_extent_global_tensor.i32(ptr addrspace(1) nocapture readonly %1, i16 2, i16 1) #3, !alias.scope !40, !noalias !41
  %16 = icmp slt i32 %14, %15
  br i1 %16, label %17, label %30

17:                                               ; preds = %13
  %18 = bitcast ptr %6 to ptr
  call void @llvm.lifetime.start.p0(i64 8, ptr nonnull %18)
  %19 = getelementptr inbounds [2 x i32], ptr %6, i64 0, i64 0
  store i32 %10, ptr %19, align 4, !tbaa !34
  %20 = getelementptr inbounds [2 x i32], ptr %6, i64 0, i64 1
  store i32 %14, ptr %20, align 4, !tbaa !34
  %21 = call ptr addrspace(1) @air.get_data_pointer_global_tensor.s.i32.global(ptr addrspace(1) nocapture readonly %0, i16 2, ptr nocapture nonnull readonly %18) #3
  %22 = bitcast ptr addrspace(1) %21 to ptr addrspace(1)
  call void @llvm.lifetime.end.p0(i64 8, ptr nonnull %18)
  %23 = load float, ptr addrspace(1) %22, align 4, !tbaa !42
  %24 = fmul fast float %23, 2.000000e+00
  %25 = bitcast ptr %5 to ptr
  call void @llvm.lifetime.start.p0(i64 8, ptr nonnull %25)
  %26 = getelementptr inbounds [2 x i32], ptr %5, i64 0, i64 0
  store i32 %10, ptr %26, align 4, !tbaa !34
  %27 = getelementptr inbounds [2 x i32], ptr %5, i64 0, i64 1
  store i32 %14, ptr %27, align 4, !tbaa !34
  %28 = call ptr addrspace(1) @air.get_data_pointer_global_tensor.s.i32.global(ptr addrspace(1) nocapture readonly %1, i16 2, ptr nocapture nonnull readonly %25) #3
  %29 = bitcast ptr addrspace(1) %28 to ptr addrspace(1)
  call void @llvm.lifetime.end.p0(i64 8, ptr nonnull %25)
  store float %24, ptr addrspace(1) %29, align 4, !tbaa !42
  br label %30

30:                                               ; preds = %17, %13, %4
  ret void
}

; Function Attrs: mustprogress nounwind willreturn
define void @tensor_args_half(ptr addrspace(1) %0, ptr addrspace(1) %1, <2 x i32> noundef %2) local_unnamed_addr #0 {
  %4 = alloca [2 x i32], align 4
  %5 = alloca [2 x i32], align 4
  %6 = extractelement <2 x i32> %2, i64 0
  %7 = extractelement <2 x i32> %2, i64 1
  %8 = bitcast ptr %5 to ptr
  call void @llvm.lifetime.start.p0(i64 8, ptr nonnull %8)
  %9 = getelementptr inbounds [2 x i32], ptr %5, i64 0, i64 0
  store i32 %6, ptr %9, align 4, !tbaa !34
  %10 = getelementptr inbounds [2 x i32], ptr %5, i64 0, i64 1
  store i32 %7, ptr %10, align 4, !tbaa !34
  %11 = call ptr addrspace(1) @air.get_data_pointer_global_tensor.s.i32.global(ptr addrspace(1) nocapture readonly %0, i16 2, ptr nocapture nonnull readonly %8) #3
  %12 = bitcast ptr addrspace(1) %11 to ptr addrspace(1)
  call void @llvm.lifetime.end.p0(i64 8, ptr nonnull %8)
  %13 = load half, ptr addrspace(1) %12, align 2, !tbaa !44
  %14 = fadd fast half %13, 0xH3C00
  %15 = bitcast ptr %4 to ptr
  call void @llvm.lifetime.start.p0(i64 8, ptr nonnull %15)
  %16 = getelementptr inbounds [2 x i32], ptr %4, i64 0, i64 0
  store i32 %6, ptr %16, align 4, !tbaa !34
  %17 = getelementptr inbounds [2 x i32], ptr %4, i64 0, i64 1
  store i32 %7, ptr %17, align 4, !tbaa !34
  %18 = call ptr addrspace(1) @air.get_data_pointer_global_tensor.s.i32.global(ptr addrspace(1) nocapture readonly %1, i16 2, ptr nocapture nonnull readonly %15) #3
  %19 = bitcast ptr addrspace(1) %18 to ptr addrspace(1)
  call void @llvm.lifetime.end.p0(i64 8, ptr nonnull %15)
  store half %14, ptr addrspace(1) %19, align 2, !tbaa !44
  ret void
}

; Function Attrs: mustprogress nounwind willreturn memory(argmem: readwrite)
declare i32 @air.get_extent_global_tensor.i32(ptr addrspace(1) nocapture readonly, i16, i16) local_unnamed_addr #1

; Function Attrs: mustprogress nounwind willreturn memory(argmem: readwrite)
declare ptr addrspace(1) @air.get_data_pointer_global_tensor.s.i32.global(ptr addrspace(1) nocapture readonly, i16, ptr nocapture readonly) local_unnamed_addr #1

; Function Attrs: nocallback nofree nosync nounwind willreturn memory(argmem: readwrite)
declare void @llvm.lifetime.start.p0(i64 immarg, ptr nocapture) #2

; Function Attrs: nocallback nofree nosync nounwind willreturn memory(argmem: readwrite)
declare void @llvm.lifetime.end.p0(i64 immarg, ptr nocapture) #2

attributes #0 = { mustprogress nounwind willreturn "approx-func-fp-math"="true" "frame-pointer"="all" "min-legal-vector-width"="64" "no-builtins" "no-infs-fp-math"="true" "no-nans-fp-math"="true" "no-signed-zeros-fp-math"="true" "no-trapping-math"="true" "stack-protector-buffer-size"="8" "unsafe-fp-math"="true" }
attributes #1 = { mustprogress nounwind willreturn memory(argmem: readwrite) }
attributes #2 = { nocallback nofree nosync nounwind willreturn memory(argmem: readwrite) }
attributes #3 = { nounwind willreturn memory(argmem: readwrite) }

!llvm.module.flags = !{!0, !1, !2, !3, !4, !5, !6, !7, !8}
!air.kernel = !{!9, !16}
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
!9 = !{ptr @tensor_args_float, !10, !11}
!10 = !{}
!11 = !{!12, !13, !14, !15}
!12 = !{i32 0, !"air.tensor", !"air.location_index", i32 0, i32 1, !"air.read_write", !"air.address_space", i32 1, !"air.arg_type_name", !"tensor<float, dextents<int, 2>>", !"air.arg_name", !"a"}
!13 = !{i32 1, !"air.tensor", !"air.location_index", i32 1, i32 1, !"air.read_write", !"air.address_space", i32 1, !"air.arg_type_name", !"tensor<float, dextents<int, 2>>", !"air.arg_name", !"b"}
!14 = !{i32 2, !"air.buffer", !"air.location_index", i32 2, i32 1, !"air.read_write", !"air.address_space", i32 1, !"air.arg_type_size", i32 4, !"air.arg_type_align_size", i32 4, !"air.arg_type_name", !"int", !"air.arg_name", !"e"}
!15 = !{i32 3, !"air.thread_position_in_grid", !"air.arg_type_name", !"uint2", !"air.arg_name", !"p"}
!16 = !{ptr @tensor_args_half, !10, !17}
!17 = !{!18, !19, !20}
!18 = !{i32 0, !"air.tensor", !"air.location_index", i32 0, i32 1, !"air.read_write", !"air.address_space", i32 1, !"air.arg_type_name", !"tensor<half, dextents<int, 2>>", !"air.arg_name", !"a"}
!19 = !{i32 1, !"air.tensor", !"air.location_index", i32 1, i32 1, !"air.read_write", !"air.address_space", i32 1, !"air.arg_type_name", !"tensor<half, dextents<int, 2>>", !"air.arg_name", !"b"}
!20 = !{i32 2, !"air.thread_position_in_grid", !"air.arg_type_name", !"uint2", !"air.arg_name", !"p"}
!21 = !{!"air.compile.denorms_disable"}
!22 = !{!"air.compile.fast_math_enable"}
!23 = !{!"air.compile.framebuffer_fetch_enable"}
!24 = !{!"Apple metal version 32023.864 (metalfe-32023.864)"}
!25 = !{i32 2, i32 8, i32 0}
!26 = !{!"Metal", i32 4, i32 0, i32 0}
!27 = !{!"tensor_args.metal"}
!28 = !{!29}
!29 = distinct !{!29, !30, !"air-alias-scope-arg(0)"}
!30 = distinct !{!30, !"air-alias-scopes(tensor_args_float)"}
!31 = !{!32, !33}
!32 = distinct !{!32, !30, !"air-alias-scope-arg(1)"}
!33 = distinct !{!33, !30, !"air-alias-scope-arg(2)"}
!34 = !{!35, !35, i64 0}
!35 = !{!"int", !36, i64 0}
!36 = !{!"omnipotent char", !37, i64 0}
!37 = !{!"Simple C++ TBAA"}
!38 = !{!33}
!39 = !{!29, !32}
!40 = !{!32}
!41 = !{!29, !33}
!42 = !{!43, !43, i64 0}
!43 = !{!"float", !36, i64 0}
!44 = !{!45, !45, i64 0}
!45 = !{!"half", !36, i64 0}
