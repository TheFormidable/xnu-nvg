; ModuleID = 'tensor_types'
source_filename = "tensor_types.metal"
target datalayout = "e-p:64:64:64-i1:8:8-i8:8:8-i16:16:16-i32:32:32-i64:64:64-f32:32:32-f64:64:64-v16:16:16-v24:32:32-v32:32:32-v48:64:64-v64:64:64-v96:128:128-v128:128:128-v192:256:256-v256:256:256-v512:512:512-v1024:1024:1024-n8:16:32"
target triple = "air64_v28-apple-macosx26.0.0"

%"struct.metal::array" = type { [1 x i32] }

; Function Attrs: mustprogress nounwind willreturn
define void @ty_half(ptr addrspace(1) nocapture noundef writeonly "air-buffer-no-alias" %0, ptr addrspace(1) nocapture noundef readonly "air-buffer-no-alias" %1, i32 noundef %2) local_unnamed_addr #0 {
  %4 = alloca [1 x i32], align 4
  %5 = alloca %"struct.metal::array", align 4
  %6 = alloca %"struct.metal::array", align 4
  %7 = alloca [4 x half], align 2
  %8 = tail call i64 @_ZN5metal6tensorIDhNS_7extentsIiJLm18446744073709551615EEEENS_13tensor_inlineEJEEE.MTL_SIZEAS() #5
  %9 = alloca i8, i64 %8, align 8
  %10 = bitcast ptr %7 to ptr
  call void @llvm.lifetime.start.p0(i64 8, ptr nonnull %10) #5
  %11 = getelementptr inbounds [4 x half], ptr %7, i64 0, i64 0
  %12 = load half, ptr addrspace(1) %1, align 2, !tbaa !58, !alias.scope !62, !noalias !65
  store half %12, ptr %11, align 2, !tbaa !58
  %13 = getelementptr inbounds [4 x half], ptr %7, i64 0, i64 1
  %14 = getelementptr inbounds half, ptr addrspace(1) %1, i64 1
  %15 = load half, ptr addrspace(1) %14, align 2, !tbaa !58, !alias.scope !62, !noalias !65
  store half %15, ptr %13, align 2, !tbaa !58
  %16 = getelementptr inbounds [4 x half], ptr %7, i64 0, i64 2
  %17 = getelementptr inbounds half, ptr addrspace(1) %1, i64 2
  %18 = load half, ptr addrspace(1) %17, align 2, !tbaa !58, !alias.scope !62, !noalias !65
  store half %18, ptr %16, align 2, !tbaa !58
  %19 = getelementptr inbounds [4 x half], ptr %7, i64 0, i64 3
  %20 = getelementptr inbounds half, ptr addrspace(1) %1, i64 3
  %21 = load half, ptr addrspace(1) %20, align 2, !tbaa !58, !alias.scope !62, !noalias !65
  store half %21, ptr %19, align 2, !tbaa !58
  call void @llvm.lifetime.start.p0(i64 -1, ptr nonnull %9)
  %22 = bitcast ptr %9 to ptr
  %23 = bitcast ptr %5 to ptr
  call void @llvm.lifetime.start.p0(i64 4, ptr nonnull %23) #5
  %24 = getelementptr inbounds %"struct.metal::array", ptr %5, i64 0, i32 0, i64 0
  store i32 4, ptr %24, align 4, !tbaa !67
  %25 = bitcast ptr %6 to ptr
  call void @llvm.lifetime.start.p0(i64 4, ptr nonnull %25) #5
  %26 = getelementptr inbounds %"struct.metal::array", ptr %6, i64 0, i32 0, i64 0
  store i32 1, ptr %26, align 4, !tbaa !67
  call void @air.init_strided_private_tensor.i32.private(ptr nocapture nonnull writeonly %22, i16 1, ptr nonnull readnone %10, ptr nocapture nonnull readonly %23, ptr nocapture nonnull readonly %25, i8 1) #6
  call void @llvm.lifetime.end.p0(i64 4, ptr nonnull %25) #5
  call void @llvm.lifetime.end.p0(i64 4, ptr nonnull %23) #5
  %27 = and i32 %2, 3
  %28 = bitcast ptr %4 to ptr
  call void @llvm.lifetime.start.p0(i64 4, ptr nonnull %28)
  %29 = getelementptr inbounds [1 x i32], ptr %4, i64 0, i64 0
  store i32 %27, ptr %29, align 4, !tbaa !67
  %30 = call ptr @air.get_data_pointer_private_tensor.s.i32.private(ptr nocapture nonnull readonly %22, i16 1, ptr nocapture nonnull readonly %28) #6
  %31 = bitcast ptr %30 to ptr
  call void @llvm.lifetime.end.p0(i64 4, ptr nonnull %28)
  %32 = load half, ptr %31, align 2, !tbaa !58
  %33 = zext i32 %2 to i64
  %34 = getelementptr inbounds half, ptr addrspace(1) %0, i64 %33
  store half %32, ptr addrspace(1) %34, align 2, !tbaa !58, !alias.scope !65, !noalias !62
  call void @llvm.lifetime.end.p0(i64 -1, ptr nonnull %9) #5
  call void @llvm.lifetime.end.p0(i64 8, ptr nonnull %10) #5
  ret void
}

; Function Attrs: mustprogress nofree nosync speculatable willreturn memory(none)
define linkonce_odr hidden i64 @_ZN5metal6tensorIDhNS_7extentsIiJLm18446744073709551615EEEENS_13tensor_inlineEJEEE.MTL_SIZEAS() local_unnamed_addr #1 {
  %1 = tail call i16 @air.get_descriptor_size_tensor(i16 1, i16 4) #7
  %2 = zext i16 %1 to i64
  ret i64 %2
}

; Function Attrs: mustprogress nofree nosync nounwind willreturn memory(none)
declare i16 @air.get_descriptor_size_tensor(i16, i16) local_unnamed_addr #2

; Function Attrs: mustprogress nounwind willreturn
define void @ty_bfloat(ptr addrspace(1) nocapture noundef writeonly "air-buffer-no-alias" %0, ptr addrspace(1) nocapture noundef readonly "air-buffer-no-alias" %1, i32 noundef %2) local_unnamed_addr #0 {
  %4 = alloca [1 x i32], align 4
  %5 = alloca %"struct.metal::array", align 4
  %6 = alloca %"struct.metal::array", align 4
  %7 = alloca [4 x bfloat], align 2
  %8 = tail call i64 @_ZN5metal6tensorIDF16bNS_7extentsIiJLm18446744073709551615EEEENS_13tensor_inlineEJEEE.MTL_SIZEAS() #5
  %9 = alloca i8, i64 %8, align 8
  %10 = bitcast ptr %7 to ptr
  call void @llvm.lifetime.start.p0(i64 8, ptr nonnull %10) #5
  %11 = getelementptr inbounds [4 x bfloat], ptr %7, i64 0, i64 0
  %12 = load bfloat, ptr addrspace(1) %1, align 2, !tbaa !69, !alias.scope !71, !noalias !74
  store bfloat %12, ptr %11, align 2, !tbaa !69
  %13 = getelementptr inbounds [4 x bfloat], ptr %7, i64 0, i64 1
  %14 = getelementptr inbounds bfloat, ptr addrspace(1) %1, i64 1
  %15 = load bfloat, ptr addrspace(1) %14, align 2, !tbaa !69, !alias.scope !71, !noalias !74
  store bfloat %15, ptr %13, align 2, !tbaa !69
  %16 = getelementptr inbounds [4 x bfloat], ptr %7, i64 0, i64 2
  %17 = getelementptr inbounds bfloat, ptr addrspace(1) %1, i64 2
  %18 = load bfloat, ptr addrspace(1) %17, align 2, !tbaa !69, !alias.scope !71, !noalias !74
  store bfloat %18, ptr %16, align 2, !tbaa !69
  %19 = getelementptr inbounds [4 x bfloat], ptr %7, i64 0, i64 3
  %20 = getelementptr inbounds bfloat, ptr addrspace(1) %1, i64 3
  %21 = load bfloat, ptr addrspace(1) %20, align 2, !tbaa !69, !alias.scope !71, !noalias !74
  store bfloat %21, ptr %19, align 2, !tbaa !69
  call void @llvm.lifetime.start.p0(i64 -1, ptr nonnull %9)
  %22 = bitcast ptr %9 to ptr
  %23 = bitcast ptr %5 to ptr
  call void @llvm.lifetime.start.p0(i64 4, ptr nonnull %23) #5
  %24 = getelementptr inbounds %"struct.metal::array", ptr %5, i64 0, i32 0, i64 0
  store i32 4, ptr %24, align 4, !tbaa !67
  %25 = bitcast ptr %6 to ptr
  call void @llvm.lifetime.start.p0(i64 4, ptr nonnull %25) #5
  %26 = getelementptr inbounds %"struct.metal::array", ptr %6, i64 0, i32 0, i64 0
  store i32 1, ptr %26, align 4, !tbaa !67
  call void @air.init_strided_private_tensor.i32.private(ptr nocapture nonnull writeonly %22, i16 1, ptr nonnull readnone %10, ptr nocapture nonnull readonly %23, ptr nocapture nonnull readonly %25, i8 2) #6
  call void @llvm.lifetime.end.p0(i64 4, ptr nonnull %25) #5
  call void @llvm.lifetime.end.p0(i64 4, ptr nonnull %23) #5
  %27 = and i32 %2, 3
  %28 = bitcast ptr %4 to ptr
  call void @llvm.lifetime.start.p0(i64 4, ptr nonnull %28)
  %29 = getelementptr inbounds [1 x i32], ptr %4, i64 0, i64 0
  store i32 %27, ptr %29, align 4, !tbaa !67
  %30 = call ptr @air.get_data_pointer_private_tensor.s.i32.private(ptr nocapture nonnull readonly %22, i16 1, ptr nocapture nonnull readonly %28) #6
  %31 = bitcast ptr %30 to ptr
  call void @llvm.lifetime.end.p0(i64 4, ptr nonnull %28)
  %32 = load bfloat, ptr %31, align 2, !tbaa !69
  %33 = zext i32 %2 to i64
  %34 = getelementptr inbounds bfloat, ptr addrspace(1) %0, i64 %33
  store bfloat %32, ptr addrspace(1) %34, align 2, !tbaa !69, !alias.scope !74, !noalias !71
  call void @llvm.lifetime.end.p0(i64 -1, ptr nonnull %9) #5
  call void @llvm.lifetime.end.p0(i64 8, ptr nonnull %10) #5
  ret void
}

; Function Attrs: mustprogress nofree nosync speculatable willreturn memory(none)
define linkonce_odr hidden i64 @_ZN5metal6tensorIDF16bNS_7extentsIiJLm18446744073709551615EEEENS_13tensor_inlineEJEEE.MTL_SIZEAS() local_unnamed_addr #1 {
  %1 = tail call i16 @air.get_descriptor_size_tensor(i16 1, i16 4) #7
  %2 = zext i16 %1 to i64
  ret i64 %2
}

; Function Attrs: mustprogress nounwind willreturn
define void @ty_float(ptr addrspace(1) nocapture noundef writeonly "air-buffer-no-alias" %0, ptr addrspace(1) nocapture noundef readonly "air-buffer-no-alias" %1, i32 noundef %2) local_unnamed_addr #0 {
  %4 = alloca [1 x i32], align 4
  %5 = alloca %"struct.metal::array", align 4
  %6 = alloca %"struct.metal::array", align 4
  %7 = alloca [4 x float], align 4
  %8 = tail call i64 @_ZN5metal6tensorIfNS_7extentsIiJLm18446744073709551615EEEENS_13tensor_inlineEJEEE.MTL_SIZEAS() #5
  %9 = alloca i8, i64 %8, align 8
  %10 = bitcast ptr %7 to ptr
  call void @llvm.lifetime.start.p0(i64 16, ptr nonnull %10) #5
  %11 = getelementptr inbounds [4 x float], ptr %7, i64 0, i64 0
  %12 = load float, ptr addrspace(1) %1, align 4, !tbaa !76, !alias.scope !78, !noalias !81
  store float %12, ptr %11, align 4, !tbaa !76
  %13 = getelementptr inbounds [4 x float], ptr %7, i64 0, i64 1
  %14 = getelementptr inbounds float, ptr addrspace(1) %1, i64 1
  %15 = load float, ptr addrspace(1) %14, align 4, !tbaa !76, !alias.scope !78, !noalias !81
  store float %15, ptr %13, align 4, !tbaa !76
  %16 = getelementptr inbounds [4 x float], ptr %7, i64 0, i64 2
  %17 = getelementptr inbounds float, ptr addrspace(1) %1, i64 2
  %18 = load float, ptr addrspace(1) %17, align 4, !tbaa !76, !alias.scope !78, !noalias !81
  store float %18, ptr %16, align 4, !tbaa !76
  %19 = getelementptr inbounds [4 x float], ptr %7, i64 0, i64 3
  %20 = getelementptr inbounds float, ptr addrspace(1) %1, i64 3
  %21 = load float, ptr addrspace(1) %20, align 4, !tbaa !76, !alias.scope !78, !noalias !81
  store float %21, ptr %19, align 4, !tbaa !76
  call void @llvm.lifetime.start.p0(i64 -1, ptr nonnull %9)
  %22 = bitcast ptr %9 to ptr
  %23 = bitcast ptr %5 to ptr
  call void @llvm.lifetime.start.p0(i64 4, ptr nonnull %23) #5
  %24 = getelementptr inbounds %"struct.metal::array", ptr %5, i64 0, i32 0, i64 0
  store i32 4, ptr %24, align 4, !tbaa !67
  %25 = bitcast ptr %6 to ptr
  call void @llvm.lifetime.start.p0(i64 4, ptr nonnull %25) #5
  %26 = getelementptr inbounds %"struct.metal::array", ptr %6, i64 0, i32 0, i64 0
  store i32 1, ptr %26, align 4, !tbaa !67
  call void @air.init_strided_private_tensor.i32.private(ptr nocapture nonnull writeonly %22, i16 1, ptr nonnull readnone %10, ptr nocapture nonnull readonly %23, ptr nocapture nonnull readonly %25, i8 0) #6
  call void @llvm.lifetime.end.p0(i64 4, ptr nonnull %25) #5
  call void @llvm.lifetime.end.p0(i64 4, ptr nonnull %23) #5
  %27 = and i32 %2, 3
  %28 = bitcast ptr %4 to ptr
  call void @llvm.lifetime.start.p0(i64 4, ptr nonnull %28)
  %29 = getelementptr inbounds [1 x i32], ptr %4, i64 0, i64 0
  store i32 %27, ptr %29, align 4, !tbaa !67
  %30 = call ptr @air.get_data_pointer_private_tensor.s.i32.private(ptr nocapture nonnull readonly %22, i16 1, ptr nocapture nonnull readonly %28) #6
  %31 = bitcast ptr %30 to ptr
  call void @llvm.lifetime.end.p0(i64 4, ptr nonnull %28)
  %32 = load float, ptr %31, align 4, !tbaa !76
  %33 = zext i32 %2 to i64
  %34 = getelementptr inbounds float, ptr addrspace(1) %0, i64 %33
  store float %32, ptr addrspace(1) %34, align 4, !tbaa !76, !alias.scope !81, !noalias !78
  call void @llvm.lifetime.end.p0(i64 -1, ptr nonnull %9) #5
  call void @llvm.lifetime.end.p0(i64 16, ptr nonnull %10) #5
  ret void
}

; Function Attrs: mustprogress nofree nosync speculatable willreturn memory(none)
define linkonce_odr hidden i64 @_ZN5metal6tensorIfNS_7extentsIiJLm18446744073709551615EEEENS_13tensor_inlineEJEEE.MTL_SIZEAS() local_unnamed_addr #1 {
  %1 = tail call i16 @air.get_descriptor_size_tensor(i16 1, i16 4) #7
  %2 = zext i16 %1 to i64
  ret i64 %2
}

; Function Attrs: mustprogress nounwind willreturn
define void @ty_int8(ptr addrspace(1) nocapture noundef writeonly "air-buffer-no-alias" %0, ptr addrspace(1) nocapture noundef readonly "air-buffer-no-alias" %1, i32 noundef %2) local_unnamed_addr #0 {
  %4 = alloca [1 x i32], align 4
  %5 = alloca %"struct.metal::array", align 4
  %6 = alloca %"struct.metal::array", align 4
  %7 = alloca [4 x i8], align 1
  %8 = tail call i64 @_ZN5metal6tensorIaNS_7extentsIiJLm18446744073709551615EEEENS_13tensor_inlineEJEEE.MTL_SIZEAS() #5
  %9 = alloca i8, i64 %8, align 8
  %10 = getelementptr inbounds [4 x i8], ptr %7, i64 0, i64 0
  call void @llvm.lifetime.start.p0(i64 4, ptr nonnull %10) #5
  %11 = load i8, ptr addrspace(1) %1, align 1, !tbaa !83, !alias.scope !84, !noalias !87
  store i8 %11, ptr %10, align 1, !tbaa !83
  %12 = getelementptr inbounds [4 x i8], ptr %7, i64 0, i64 1
  %13 = getelementptr inbounds i8, ptr addrspace(1) %1, i64 1
  %14 = load i8, ptr addrspace(1) %13, align 1, !tbaa !83, !alias.scope !84, !noalias !87
  store i8 %14, ptr %12, align 1, !tbaa !83
  %15 = getelementptr inbounds [4 x i8], ptr %7, i64 0, i64 2
  %16 = getelementptr inbounds i8, ptr addrspace(1) %1, i64 2
  %17 = load i8, ptr addrspace(1) %16, align 1, !tbaa !83, !alias.scope !84, !noalias !87
  store i8 %17, ptr %15, align 1, !tbaa !83
  %18 = getelementptr inbounds [4 x i8], ptr %7, i64 0, i64 3
  %19 = getelementptr inbounds i8, ptr addrspace(1) %1, i64 3
  %20 = load i8, ptr addrspace(1) %19, align 1, !tbaa !83, !alias.scope !84, !noalias !87
  store i8 %20, ptr %18, align 1, !tbaa !83
  call void @llvm.lifetime.start.p0(i64 -1, ptr nonnull %9)
  %21 = bitcast ptr %9 to ptr
  %22 = bitcast ptr %5 to ptr
  call void @llvm.lifetime.start.p0(i64 4, ptr nonnull %22) #5
  %23 = getelementptr inbounds %"struct.metal::array", ptr %5, i64 0, i32 0, i64 0
  store i32 4, ptr %23, align 4, !tbaa !67
  %24 = bitcast ptr %6 to ptr
  call void @llvm.lifetime.start.p0(i64 4, ptr nonnull %24) #5
  %25 = getelementptr inbounds %"struct.metal::array", ptr %6, i64 0, i32 0, i64 0
  store i32 1, ptr %25, align 4, !tbaa !67
  call void @air.init_strided_private_tensor.i32.private(ptr nocapture nonnull writeonly %21, i16 1, ptr nonnull readnone %10, ptr nocapture nonnull readonly %22, ptr nocapture nonnull readonly %24, i8 3) #6
  call void @llvm.lifetime.end.p0(i64 4, ptr nonnull %24) #5
  call void @llvm.lifetime.end.p0(i64 4, ptr nonnull %22) #5
  %26 = and i32 %2, 3
  %27 = bitcast ptr %4 to ptr
  call void @llvm.lifetime.start.p0(i64 4, ptr nonnull %27)
  %28 = getelementptr inbounds [1 x i32], ptr %4, i64 0, i64 0
  store i32 %26, ptr %28, align 4, !tbaa !67
  %29 = call nonnull dereferenceable(1) ptr @air.get_data_pointer_private_tensor.s.i32.private(ptr nocapture nonnull readonly %21, i16 1, ptr nocapture nonnull readonly %27) #6
  call void @llvm.lifetime.end.p0(i64 4, ptr nonnull %27)
  %30 = load i8, ptr %29, align 1, !tbaa !83
  %31 = zext i32 %2 to i64
  %32 = getelementptr inbounds i8, ptr addrspace(1) %0, i64 %31
  store i8 %30, ptr addrspace(1) %32, align 1, !tbaa !83, !alias.scope !87, !noalias !84
  call void @llvm.lifetime.end.p0(i64 -1, ptr nonnull %9) #5
  call void @llvm.lifetime.end.p0(i64 4, ptr nonnull %10) #5
  ret void
}

; Function Attrs: mustprogress nofree nosync speculatable willreturn memory(none)
define linkonce_odr hidden i64 @_ZN5metal6tensorIaNS_7extentsIiJLm18446744073709551615EEEENS_13tensor_inlineEJEEE.MTL_SIZEAS() local_unnamed_addr #1 {
  %1 = tail call i16 @air.get_descriptor_size_tensor(i16 1, i16 4) #7
  %2 = zext i16 %1 to i64
  ret i64 %2
}

; Function Attrs: mustprogress nounwind willreturn
define void @ty_uint8(ptr addrspace(1) nocapture noundef writeonly "air-buffer-no-alias" %0, ptr addrspace(1) nocapture noundef readonly "air-buffer-no-alias" %1, i32 noundef %2) local_unnamed_addr #0 {
  %4 = alloca [1 x i32], align 4
  %5 = alloca %"struct.metal::array", align 4
  %6 = alloca %"struct.metal::array", align 4
  %7 = alloca [4 x i8], align 1
  %8 = tail call i64 @_ZN5metal6tensorIhNS_7extentsIiJLm18446744073709551615EEEENS_13tensor_inlineEJEEE.MTL_SIZEAS() #5
  %9 = alloca i8, i64 %8, align 8
  %10 = getelementptr inbounds [4 x i8], ptr %7, i64 0, i64 0
  call void @llvm.lifetime.start.p0(i64 4, ptr nonnull %10) #5
  %11 = load i8, ptr addrspace(1) %1, align 1, !tbaa !83, !alias.scope !89, !noalias !92
  store i8 %11, ptr %10, align 1, !tbaa !83
  %12 = getelementptr inbounds [4 x i8], ptr %7, i64 0, i64 1
  %13 = getelementptr inbounds i8, ptr addrspace(1) %1, i64 1
  %14 = load i8, ptr addrspace(1) %13, align 1, !tbaa !83, !alias.scope !89, !noalias !92
  store i8 %14, ptr %12, align 1, !tbaa !83
  %15 = getelementptr inbounds [4 x i8], ptr %7, i64 0, i64 2
  %16 = getelementptr inbounds i8, ptr addrspace(1) %1, i64 2
  %17 = load i8, ptr addrspace(1) %16, align 1, !tbaa !83, !alias.scope !89, !noalias !92
  store i8 %17, ptr %15, align 1, !tbaa !83
  %18 = getelementptr inbounds [4 x i8], ptr %7, i64 0, i64 3
  %19 = getelementptr inbounds i8, ptr addrspace(1) %1, i64 3
  %20 = load i8, ptr addrspace(1) %19, align 1, !tbaa !83, !alias.scope !89, !noalias !92
  store i8 %20, ptr %18, align 1, !tbaa !83
  call void @llvm.lifetime.start.p0(i64 -1, ptr nonnull %9)
  %21 = bitcast ptr %9 to ptr
  %22 = bitcast ptr %5 to ptr
  call void @llvm.lifetime.start.p0(i64 4, ptr nonnull %22) #5
  %23 = getelementptr inbounds %"struct.metal::array", ptr %5, i64 0, i32 0, i64 0
  store i32 4, ptr %23, align 4, !tbaa !67
  %24 = bitcast ptr %6 to ptr
  call void @llvm.lifetime.start.p0(i64 4, ptr nonnull %24) #5
  %25 = getelementptr inbounds %"struct.metal::array", ptr %6, i64 0, i32 0, i64 0
  store i32 1, ptr %25, align 4, !tbaa !67
  call void @air.init_strided_private_tensor.i32.private(ptr nocapture nonnull writeonly %21, i16 1, ptr nonnull readnone %10, ptr nocapture nonnull readonly %22, ptr nocapture nonnull readonly %24, i8 4) #6
  call void @llvm.lifetime.end.p0(i64 4, ptr nonnull %24) #5
  call void @llvm.lifetime.end.p0(i64 4, ptr nonnull %22) #5
  %26 = and i32 %2, 3
  %27 = bitcast ptr %4 to ptr
  call void @llvm.lifetime.start.p0(i64 4, ptr nonnull %27)
  %28 = getelementptr inbounds [1 x i32], ptr %4, i64 0, i64 0
  store i32 %26, ptr %28, align 4, !tbaa !67
  %29 = call nonnull dereferenceable(1) ptr @air.get_data_pointer_private_tensor.s.i32.private(ptr nocapture nonnull readonly %21, i16 1, ptr nocapture nonnull readonly %27) #6
  call void @llvm.lifetime.end.p0(i64 4, ptr nonnull %27)
  %30 = load i8, ptr %29, align 1, !tbaa !83
  %31 = zext i32 %2 to i64
  %32 = getelementptr inbounds i8, ptr addrspace(1) %0, i64 %31
  store i8 %30, ptr addrspace(1) %32, align 1, !tbaa !83, !alias.scope !92, !noalias !89
  call void @llvm.lifetime.end.p0(i64 -1, ptr nonnull %9) #5
  call void @llvm.lifetime.end.p0(i64 4, ptr nonnull %10) #5
  ret void
}

; Function Attrs: mustprogress nofree nosync speculatable willreturn memory(none)
define linkonce_odr hidden i64 @_ZN5metal6tensorIhNS_7extentsIiJLm18446744073709551615EEEENS_13tensor_inlineEJEEE.MTL_SIZEAS() local_unnamed_addr #1 {
  %1 = tail call i16 @air.get_descriptor_size_tensor(i16 1, i16 4) #7
  %2 = zext i16 %1 to i64
  ret i64 %2
}

; Function Attrs: mustprogress nounwind willreturn
define void @ty_int16(ptr addrspace(1) nocapture noundef writeonly "air-buffer-no-alias" %0, ptr addrspace(1) nocapture noundef readonly "air-buffer-no-alias" %1, i32 noundef %2) local_unnamed_addr #0 {
  %4 = alloca [1 x i32], align 4
  %5 = alloca %"struct.metal::array", align 4
  %6 = alloca %"struct.metal::array", align 4
  %7 = alloca [4 x i16], align 2
  %8 = tail call i64 @_ZN5metal6tensorIsNS_7extentsIiJLm18446744073709551615EEEENS_13tensor_inlineEJEEE.MTL_SIZEAS() #5
  %9 = alloca i8, i64 %8, align 8
  %10 = bitcast ptr %7 to ptr
  call void @llvm.lifetime.start.p0(i64 8, ptr nonnull %10) #5
  %11 = getelementptr inbounds [4 x i16], ptr %7, i64 0, i64 0
  %12 = load i16, ptr addrspace(1) %1, align 2, !tbaa !94, !alias.scope !96, !noalias !99
  store i16 %12, ptr %11, align 2, !tbaa !94
  %13 = getelementptr inbounds [4 x i16], ptr %7, i64 0, i64 1
  %14 = getelementptr inbounds i16, ptr addrspace(1) %1, i64 1
  %15 = load i16, ptr addrspace(1) %14, align 2, !tbaa !94, !alias.scope !96, !noalias !99
  store i16 %15, ptr %13, align 2, !tbaa !94
  %16 = getelementptr inbounds [4 x i16], ptr %7, i64 0, i64 2
  %17 = getelementptr inbounds i16, ptr addrspace(1) %1, i64 2
  %18 = load i16, ptr addrspace(1) %17, align 2, !tbaa !94, !alias.scope !96, !noalias !99
  store i16 %18, ptr %16, align 2, !tbaa !94
  %19 = getelementptr inbounds [4 x i16], ptr %7, i64 0, i64 3
  %20 = getelementptr inbounds i16, ptr addrspace(1) %1, i64 3
  %21 = load i16, ptr addrspace(1) %20, align 2, !tbaa !94, !alias.scope !96, !noalias !99
  store i16 %21, ptr %19, align 2, !tbaa !94
  call void @llvm.lifetime.start.p0(i64 -1, ptr nonnull %9)
  %22 = bitcast ptr %9 to ptr
  %23 = bitcast ptr %5 to ptr
  call void @llvm.lifetime.start.p0(i64 4, ptr nonnull %23) #5
  %24 = getelementptr inbounds %"struct.metal::array", ptr %5, i64 0, i32 0, i64 0
  store i32 4, ptr %24, align 4, !tbaa !67
  %25 = bitcast ptr %6 to ptr
  call void @llvm.lifetime.start.p0(i64 4, ptr nonnull %25) #5
  %26 = getelementptr inbounds %"struct.metal::array", ptr %6, i64 0, i32 0, i64 0
  store i32 1, ptr %26, align 4, !tbaa !67
  call void @air.init_strided_private_tensor.i32.private(ptr nocapture nonnull writeonly %22, i16 1, ptr nonnull readnone %10, ptr nocapture nonnull readonly %23, ptr nocapture nonnull readonly %25, i8 5) #6
  call void @llvm.lifetime.end.p0(i64 4, ptr nonnull %25) #5
  call void @llvm.lifetime.end.p0(i64 4, ptr nonnull %23) #5
  %27 = and i32 %2, 3
  %28 = bitcast ptr %4 to ptr
  call void @llvm.lifetime.start.p0(i64 4, ptr nonnull %28)
  %29 = getelementptr inbounds [1 x i32], ptr %4, i64 0, i64 0
  store i32 %27, ptr %29, align 4, !tbaa !67
  %30 = call ptr @air.get_data_pointer_private_tensor.s.i32.private(ptr nocapture nonnull readonly %22, i16 1, ptr nocapture nonnull readonly %28) #6
  %31 = bitcast ptr %30 to ptr
  call void @llvm.lifetime.end.p0(i64 4, ptr nonnull %28)
  %32 = load i16, ptr %31, align 2, !tbaa !94
  %33 = zext i32 %2 to i64
  %34 = getelementptr inbounds i16, ptr addrspace(1) %0, i64 %33
  store i16 %32, ptr addrspace(1) %34, align 2, !tbaa !94, !alias.scope !99, !noalias !96
  call void @llvm.lifetime.end.p0(i64 -1, ptr nonnull %9) #5
  call void @llvm.lifetime.end.p0(i64 8, ptr nonnull %10) #5
  ret void
}

; Function Attrs: mustprogress nofree nosync speculatable willreturn memory(none)
define linkonce_odr hidden i64 @_ZN5metal6tensorIsNS_7extentsIiJLm18446744073709551615EEEENS_13tensor_inlineEJEEE.MTL_SIZEAS() local_unnamed_addr #1 {
  %1 = tail call i16 @air.get_descriptor_size_tensor(i16 1, i16 4) #7
  %2 = zext i16 %1 to i64
  ret i64 %2
}

; Function Attrs: mustprogress nounwind willreturn
define void @ty_uint16(ptr addrspace(1) nocapture noundef writeonly "air-buffer-no-alias" %0, ptr addrspace(1) nocapture noundef readonly "air-buffer-no-alias" %1, i32 noundef %2) local_unnamed_addr #0 {
  %4 = alloca [1 x i32], align 4
  %5 = alloca %"struct.metal::array", align 4
  %6 = alloca %"struct.metal::array", align 4
  %7 = alloca [4 x i16], align 2
  %8 = tail call i64 @_ZN5metal6tensorItNS_7extentsIiJLm18446744073709551615EEEENS_13tensor_inlineEJEEE.MTL_SIZEAS() #5
  %9 = alloca i8, i64 %8, align 8
  %10 = bitcast ptr %7 to ptr
  call void @llvm.lifetime.start.p0(i64 8, ptr nonnull %10) #5
  %11 = getelementptr inbounds [4 x i16], ptr %7, i64 0, i64 0
  %12 = load i16, ptr addrspace(1) %1, align 2, !tbaa !94, !alias.scope !101, !noalias !104
  store i16 %12, ptr %11, align 2, !tbaa !94
  %13 = getelementptr inbounds [4 x i16], ptr %7, i64 0, i64 1
  %14 = getelementptr inbounds i16, ptr addrspace(1) %1, i64 1
  %15 = load i16, ptr addrspace(1) %14, align 2, !tbaa !94, !alias.scope !101, !noalias !104
  store i16 %15, ptr %13, align 2, !tbaa !94
  %16 = getelementptr inbounds [4 x i16], ptr %7, i64 0, i64 2
  %17 = getelementptr inbounds i16, ptr addrspace(1) %1, i64 2
  %18 = load i16, ptr addrspace(1) %17, align 2, !tbaa !94, !alias.scope !101, !noalias !104
  store i16 %18, ptr %16, align 2, !tbaa !94
  %19 = getelementptr inbounds [4 x i16], ptr %7, i64 0, i64 3
  %20 = getelementptr inbounds i16, ptr addrspace(1) %1, i64 3
  %21 = load i16, ptr addrspace(1) %20, align 2, !tbaa !94, !alias.scope !101, !noalias !104
  store i16 %21, ptr %19, align 2, !tbaa !94
  call void @llvm.lifetime.start.p0(i64 -1, ptr nonnull %9)
  %22 = bitcast ptr %9 to ptr
  %23 = bitcast ptr %5 to ptr
  call void @llvm.lifetime.start.p0(i64 4, ptr nonnull %23) #5
  %24 = getelementptr inbounds %"struct.metal::array", ptr %5, i64 0, i32 0, i64 0
  store i32 4, ptr %24, align 4, !tbaa !67
  %25 = bitcast ptr %6 to ptr
  call void @llvm.lifetime.start.p0(i64 4, ptr nonnull %25) #5
  %26 = getelementptr inbounds %"struct.metal::array", ptr %6, i64 0, i32 0, i64 0
  store i32 1, ptr %26, align 4, !tbaa !67
  call void @air.init_strided_private_tensor.i32.private(ptr nocapture nonnull writeonly %22, i16 1, ptr nonnull readnone %10, ptr nocapture nonnull readonly %23, ptr nocapture nonnull readonly %25, i8 6) #6
  call void @llvm.lifetime.end.p0(i64 4, ptr nonnull %25) #5
  call void @llvm.lifetime.end.p0(i64 4, ptr nonnull %23) #5
  %27 = and i32 %2, 3
  %28 = bitcast ptr %4 to ptr
  call void @llvm.lifetime.start.p0(i64 4, ptr nonnull %28)
  %29 = getelementptr inbounds [1 x i32], ptr %4, i64 0, i64 0
  store i32 %27, ptr %29, align 4, !tbaa !67
  %30 = call ptr @air.get_data_pointer_private_tensor.s.i32.private(ptr nocapture nonnull readonly %22, i16 1, ptr nocapture nonnull readonly %28) #6
  %31 = bitcast ptr %30 to ptr
  call void @llvm.lifetime.end.p0(i64 4, ptr nonnull %28)
  %32 = load i16, ptr %31, align 2, !tbaa !94
  %33 = zext i32 %2 to i64
  %34 = getelementptr inbounds i16, ptr addrspace(1) %0, i64 %33
  store i16 %32, ptr addrspace(1) %34, align 2, !tbaa !94, !alias.scope !104, !noalias !101
  call void @llvm.lifetime.end.p0(i64 -1, ptr nonnull %9) #5
  call void @llvm.lifetime.end.p0(i64 8, ptr nonnull %10) #5
  ret void
}

; Function Attrs: mustprogress nofree nosync speculatable willreturn memory(none)
define linkonce_odr hidden i64 @_ZN5metal6tensorItNS_7extentsIiJLm18446744073709551615EEEENS_13tensor_inlineEJEEE.MTL_SIZEAS() local_unnamed_addr #1 {
  %1 = tail call i16 @air.get_descriptor_size_tensor(i16 1, i16 4) #7
  %2 = zext i16 %1 to i64
  ret i64 %2
}

; Function Attrs: mustprogress nounwind willreturn
define void @ty_int32(ptr addrspace(1) nocapture noundef writeonly "air-buffer-no-alias" %0, ptr addrspace(1) nocapture noundef readonly "air-buffer-no-alias" %1, i32 noundef %2) local_unnamed_addr #0 {
  %4 = alloca [1 x i32], align 4
  %5 = alloca %"struct.metal::array", align 4
  %6 = alloca %"struct.metal::array", align 4
  %7 = alloca [4 x i32], align 4
  %8 = tail call i64 @_ZN5metal6tensorIiNS_7extentsIiJLm18446744073709551615EEEENS_13tensor_inlineEJEEE.MTL_SIZEAS() #5
  %9 = alloca i8, i64 %8, align 8
  %10 = bitcast ptr %7 to ptr
  call void @llvm.lifetime.start.p0(i64 16, ptr nonnull %10) #5
  %11 = getelementptr inbounds [4 x i32], ptr %7, i64 0, i64 0
  %12 = load i32, ptr addrspace(1) %1, align 4, !tbaa !67, !alias.scope !106, !noalias !109
  store i32 %12, ptr %11, align 4, !tbaa !67
  %13 = getelementptr inbounds [4 x i32], ptr %7, i64 0, i64 1
  %14 = getelementptr inbounds i32, ptr addrspace(1) %1, i64 1
  %15 = load i32, ptr addrspace(1) %14, align 4, !tbaa !67, !alias.scope !106, !noalias !109
  store i32 %15, ptr %13, align 4, !tbaa !67
  %16 = getelementptr inbounds [4 x i32], ptr %7, i64 0, i64 2
  %17 = getelementptr inbounds i32, ptr addrspace(1) %1, i64 2
  %18 = load i32, ptr addrspace(1) %17, align 4, !tbaa !67, !alias.scope !106, !noalias !109
  store i32 %18, ptr %16, align 4, !tbaa !67
  %19 = getelementptr inbounds [4 x i32], ptr %7, i64 0, i64 3
  %20 = getelementptr inbounds i32, ptr addrspace(1) %1, i64 3
  %21 = load i32, ptr addrspace(1) %20, align 4, !tbaa !67, !alias.scope !106, !noalias !109
  store i32 %21, ptr %19, align 4, !tbaa !67
  call void @llvm.lifetime.start.p0(i64 -1, ptr nonnull %9)
  %22 = bitcast ptr %9 to ptr
  %23 = bitcast ptr %5 to ptr
  call void @llvm.lifetime.start.p0(i64 4, ptr nonnull %23) #5
  %24 = getelementptr inbounds %"struct.metal::array", ptr %5, i64 0, i32 0, i64 0
  store i32 4, ptr %24, align 4, !tbaa !67
  %25 = bitcast ptr %6 to ptr
  call void @llvm.lifetime.start.p0(i64 4, ptr nonnull %25) #5
  %26 = getelementptr inbounds %"struct.metal::array", ptr %6, i64 0, i32 0, i64 0
  store i32 1, ptr %26, align 4, !tbaa !67
  call void @air.init_strided_private_tensor.i32.private(ptr nocapture nonnull writeonly %22, i16 1, ptr nonnull readnone %10, ptr nocapture nonnull readonly %23, ptr nocapture nonnull readonly %25, i8 7) #6
  call void @llvm.lifetime.end.p0(i64 4, ptr nonnull %25) #5
  call void @llvm.lifetime.end.p0(i64 4, ptr nonnull %23) #5
  %27 = and i32 %2, 3
  %28 = bitcast ptr %4 to ptr
  call void @llvm.lifetime.start.p0(i64 4, ptr nonnull %28)
  %29 = getelementptr inbounds [1 x i32], ptr %4, i64 0, i64 0
  store i32 %27, ptr %29, align 4, !tbaa !67
  %30 = call ptr @air.get_data_pointer_private_tensor.s.i32.private(ptr nocapture nonnull readonly %22, i16 1, ptr nocapture nonnull readonly %28) #6
  %31 = bitcast ptr %30 to ptr
  call void @llvm.lifetime.end.p0(i64 4, ptr nonnull %28)
  %32 = load i32, ptr %31, align 4, !tbaa !67
  %33 = zext i32 %2 to i64
  %34 = getelementptr inbounds i32, ptr addrspace(1) %0, i64 %33
  store i32 %32, ptr addrspace(1) %34, align 4, !tbaa !67, !alias.scope !109, !noalias !106
  call void @llvm.lifetime.end.p0(i64 -1, ptr nonnull %9) #5
  call void @llvm.lifetime.end.p0(i64 16, ptr nonnull %10) #5
  ret void
}

; Function Attrs: mustprogress nofree nosync speculatable willreturn memory(none)
define linkonce_odr hidden i64 @_ZN5metal6tensorIiNS_7extentsIiJLm18446744073709551615EEEENS_13tensor_inlineEJEEE.MTL_SIZEAS() local_unnamed_addr #1 {
  %1 = tail call i16 @air.get_descriptor_size_tensor(i16 1, i16 4) #7
  %2 = zext i16 %1 to i64
  ret i64 %2
}

; Function Attrs: mustprogress nounwind willreturn
define void @ty_uint32(ptr addrspace(1) nocapture noundef writeonly "air-buffer-no-alias" %0, ptr addrspace(1) nocapture noundef readonly "air-buffer-no-alias" %1, i32 noundef %2) local_unnamed_addr #0 {
  %4 = alloca [1 x i32], align 4
  %5 = alloca %"struct.metal::array", align 4
  %6 = alloca %"struct.metal::array", align 4
  %7 = alloca [4 x i32], align 4
  %8 = tail call i64 @_ZN5metal6tensorIjNS_7extentsIiJLm18446744073709551615EEEENS_13tensor_inlineEJEEE.MTL_SIZEAS() #5
  %9 = alloca i8, i64 %8, align 8
  %10 = bitcast ptr %7 to ptr
  call void @llvm.lifetime.start.p0(i64 16, ptr nonnull %10) #5
  %11 = getelementptr inbounds [4 x i32], ptr %7, i64 0, i64 0
  %12 = load i32, ptr addrspace(1) %1, align 4, !tbaa !67, !alias.scope !111, !noalias !114
  store i32 %12, ptr %11, align 4, !tbaa !67
  %13 = getelementptr inbounds [4 x i32], ptr %7, i64 0, i64 1
  %14 = getelementptr inbounds i32, ptr addrspace(1) %1, i64 1
  %15 = load i32, ptr addrspace(1) %14, align 4, !tbaa !67, !alias.scope !111, !noalias !114
  store i32 %15, ptr %13, align 4, !tbaa !67
  %16 = getelementptr inbounds [4 x i32], ptr %7, i64 0, i64 2
  %17 = getelementptr inbounds i32, ptr addrspace(1) %1, i64 2
  %18 = load i32, ptr addrspace(1) %17, align 4, !tbaa !67, !alias.scope !111, !noalias !114
  store i32 %18, ptr %16, align 4, !tbaa !67
  %19 = getelementptr inbounds [4 x i32], ptr %7, i64 0, i64 3
  %20 = getelementptr inbounds i32, ptr addrspace(1) %1, i64 3
  %21 = load i32, ptr addrspace(1) %20, align 4, !tbaa !67, !alias.scope !111, !noalias !114
  store i32 %21, ptr %19, align 4, !tbaa !67
  call void @llvm.lifetime.start.p0(i64 -1, ptr nonnull %9)
  %22 = bitcast ptr %9 to ptr
  %23 = bitcast ptr %5 to ptr
  call void @llvm.lifetime.start.p0(i64 4, ptr nonnull %23) #5
  %24 = getelementptr inbounds %"struct.metal::array", ptr %5, i64 0, i32 0, i64 0
  store i32 4, ptr %24, align 4, !tbaa !67
  %25 = bitcast ptr %6 to ptr
  call void @llvm.lifetime.start.p0(i64 4, ptr nonnull %25) #5
  %26 = getelementptr inbounds %"struct.metal::array", ptr %6, i64 0, i32 0, i64 0
  store i32 1, ptr %26, align 4, !tbaa !67
  call void @air.init_strided_private_tensor.i32.private(ptr nocapture nonnull writeonly %22, i16 1, ptr nonnull readnone %10, ptr nocapture nonnull readonly %23, ptr nocapture nonnull readonly %25, i8 8) #6
  call void @llvm.lifetime.end.p0(i64 4, ptr nonnull %25) #5
  call void @llvm.lifetime.end.p0(i64 4, ptr nonnull %23) #5
  %27 = and i32 %2, 3
  %28 = bitcast ptr %4 to ptr
  call void @llvm.lifetime.start.p0(i64 4, ptr nonnull %28)
  %29 = getelementptr inbounds [1 x i32], ptr %4, i64 0, i64 0
  store i32 %27, ptr %29, align 4, !tbaa !67
  %30 = call ptr @air.get_data_pointer_private_tensor.s.i32.private(ptr nocapture nonnull readonly %22, i16 1, ptr nocapture nonnull readonly %28) #6
  %31 = bitcast ptr %30 to ptr
  call void @llvm.lifetime.end.p0(i64 4, ptr nonnull %28)
  %32 = load i32, ptr %31, align 4, !tbaa !67
  %33 = zext i32 %2 to i64
  %34 = getelementptr inbounds i32, ptr addrspace(1) %0, i64 %33
  store i32 %32, ptr addrspace(1) %34, align 4, !tbaa !67, !alias.scope !114, !noalias !111
  call void @llvm.lifetime.end.p0(i64 -1, ptr nonnull %9) #5
  call void @llvm.lifetime.end.p0(i64 16, ptr nonnull %10) #5
  ret void
}

; Function Attrs: mustprogress nofree nosync speculatable willreturn memory(none)
define linkonce_odr hidden i64 @_ZN5metal6tensorIjNS_7extentsIiJLm18446744073709551615EEEENS_13tensor_inlineEJEEE.MTL_SIZEAS() local_unnamed_addr #1 {
  %1 = tail call i16 @air.get_descriptor_size_tensor(i16 1, i16 4) #7
  %2 = zext i16 %1 to i64
  ret i64 %2
}

; Function Attrs: mustprogress nounwind willreturn
define void @ty_float_threadgroup(ptr addrspace(1) nocapture noundef writeonly "air-buffer-no-alias" %0, ptr addrspace(3) noundef "air-buffer-no-alias" %1, i32 noundef %2) local_unnamed_addr #0 {
  %4 = alloca [1 x i32], align 4
  %5 = alloca %"struct.metal::array", align 4
  %6 = alloca %"struct.metal::array", align 4
  %7 = tail call i64 @_ZN5metal6tensorIU14MTLthreadgroupfNS_7extentsIiJLm18446744073709551615EEEENS_13tensor_inlineEJEEE.MTL_SIZEAS() #5
  %8 = alloca i8, i64 %7, align 8
  call void @llvm.lifetime.start.p0(i64 -1, ptr nonnull %8)
  %9 = bitcast ptr %8 to ptr
  %10 = bitcast ptr addrspace(3) %1 to ptr addrspace(3)
  %11 = bitcast ptr %5 to ptr
  call void @llvm.lifetime.start.p0(i64 4, ptr nonnull %11) #5
  %12 = getelementptr inbounds %"struct.metal::array", ptr %5, i64 0, i32 0, i64 0
  store i32 64, ptr %12, align 4, !tbaa !67
  %13 = bitcast ptr %6 to ptr
  call void @llvm.lifetime.start.p0(i64 4, ptr nonnull %13) #5
  %14 = getelementptr inbounds %"struct.metal::array", ptr %6, i64 0, i32 0, i64 0
  store i32 1, ptr %14, align 4, !tbaa !67
  call void @air.init_strided_private_tensor.i32.local(ptr nocapture nonnull writeonly %9, i16 1, ptr addrspace(3) readnone %10, ptr nocapture nonnull readonly %11, ptr nocapture nonnull readonly %13, i8 0) #6
  call void @llvm.lifetime.end.p0(i64 4, ptr nonnull %13) #5
  call void @llvm.lifetime.end.p0(i64 4, ptr nonnull %11) #5
  %15 = and i32 %2, 63
  %16 = bitcast ptr %4 to ptr
  call void @llvm.lifetime.start.p0(i64 4, ptr nonnull %16)
  %17 = getelementptr inbounds [1 x i32], ptr %4, i64 0, i64 0
  store i32 %15, ptr %17, align 4, !tbaa !67
  %18 = call ptr addrspace(3) @air.get_data_pointer_private_tensor.s.i32.local(ptr nocapture nonnull readonly %9, i16 1, ptr nocapture nonnull readonly %16) #6
  %19 = bitcast ptr addrspace(3) %18 to ptr addrspace(3)
  call void @llvm.lifetime.end.p0(i64 4, ptr nonnull %16)
  %20 = load float, ptr addrspace(3) %19, align 4, !tbaa !76
  %21 = zext i32 %2 to i64
  %22 = getelementptr inbounds float, ptr addrspace(1) %0, i64 %21
  store float %20, ptr addrspace(1) %22, align 4, !tbaa !76, !alias.scope !116, !noalias !119
  call void @llvm.lifetime.end.p0(i64 -1, ptr nonnull %8) #5
  ret void
}

; Function Attrs: mustprogress nofree nosync speculatable willreturn memory(none)
define linkonce_odr hidden i64 @_ZN5metal6tensorIU14MTLthreadgroupfNS_7extentsIiJLm18446744073709551615EEEENS_13tensor_inlineEJEEE.MTL_SIZEAS() local_unnamed_addr #1 {
  %1 = tail call i16 @air.get_descriptor_size_tensor(i16 1, i16 4) #7
  %2 = zext i16 %1 to i64
  ret i64 %2
}

; Function Attrs: mustprogress nounwind willreturn memory(argmem: readwrite)
declare void @air.init_strided_private_tensor.i32.private(ptr nocapture writeonly, i16, ptr readnone, ptr nocapture readonly, ptr nocapture readonly, i8) local_unnamed_addr #3

; Function Attrs: mustprogress nounwind willreturn memory(argmem: readwrite)
declare ptr @air.get_data_pointer_private_tensor.s.i32.private(ptr nocapture readonly, i16, ptr nocapture readonly) local_unnamed_addr #3

; Function Attrs: mustprogress nounwind willreturn memory(argmem: readwrite)
declare void @air.init_strided_private_tensor.i32.local(ptr nocapture writeonly, i16, ptr addrspace(3) readnone, ptr nocapture readonly, ptr nocapture readonly, i8) local_unnamed_addr #3

; Function Attrs: mustprogress nounwind willreturn memory(argmem: readwrite)
declare ptr addrspace(3) @air.get_data_pointer_private_tensor.s.i32.local(ptr nocapture readonly, i16, ptr nocapture readonly) local_unnamed_addr #3

; Function Attrs: nocallback nofree nosync nounwind willreturn memory(argmem: readwrite)
declare void @llvm.lifetime.start.p0(i64 immarg, ptr nocapture) #4

; Function Attrs: nocallback nofree nosync nounwind willreturn memory(argmem: readwrite)
declare void @llvm.lifetime.end.p0(i64 immarg, ptr nocapture) #4

attributes #0 = { mustprogress nounwind willreturn "approx-func-fp-math"="true" "frame-pointer"="all" "min-legal-vector-width"="0" "no-builtins" "no-infs-fp-math"="true" "no-nans-fp-math"="true" "no-signed-zeros-fp-math"="true" "no-trapping-math"="true" "stack-protector-buffer-size"="8" "unsafe-fp-math"="true" }
attributes #1 = { mustprogress nofree nosync speculatable willreturn memory(none) "deferred-static-alloca-size" }
attributes #2 = { mustprogress nofree nosync nounwind willreturn memory(none) }
attributes #3 = { mustprogress nounwind willreturn memory(argmem: readwrite) }
attributes #4 = { nocallback nofree nosync nounwind willreturn memory(argmem: readwrite) }
attributes #5 = { nounwind }
attributes #6 = { nounwind willreturn memory(argmem: readwrite) }
attributes #7 = { nounwind willreturn memory(none) }

!llvm.module.flags = !{!0, !1, !2, !3, !4, !5, !6, !7, !8}
!air.kernel = !{!9, !15, !19, !23, !27, !31, !35, !39, !43, !47}
!air.compile_options = !{!51, !52, !53}
!llvm.ident = !{!54}
!air.version = !{!55}
!air.language_version = !{!56}
!air.source_file_name = !{!57}

!0 = !{i32 2, !"SDK Version", [2 x i32] [i32 26, i32 2]}
!1 = !{i32 1, !"wchar_size", i32 4}
!2 = !{i32 7, !"frame-pointer", i32 2}
!3 = !{i32 7, !"air.max_device_buffers", i32 31}
!4 = !{i32 7, !"air.max_constant_buffers", i32 31}
!5 = !{i32 7, !"air.max_threadgroup_buffers", i32 31}
!6 = !{i32 7, !"air.max_textures", i32 128}
!7 = !{i32 7, !"air.max_read_write_textures", i32 8}
!8 = !{i32 7, !"air.max_samplers", i32 16}
!9 = !{ptr @ty_half, !10, !11}
!10 = !{}
!11 = !{!12, !13, !14}
!12 = !{i32 0, !"air.buffer", !"air.location_index", i32 0, i32 1, !"air.read_write", !"air.address_space", i32 1, !"air.arg_type_size", i32 2, !"air.arg_type_align_size", i32 2, !"air.arg_type_name", !"half", !"air.arg_name", !"o"}
!13 = !{i32 1, !"air.buffer", !"air.location_index", i32 1, i32 1, !"air.read", !"air.address_space", i32 1, !"air.arg_type_size", i32 2, !"air.arg_type_align_size", i32 2, !"air.arg_type_name", !"half", !"air.arg_name", !"in"}
!14 = !{i32 2, !"air.thread_position_in_grid", !"air.arg_type_name", !"uint", !"air.arg_name", !"i"}
!15 = !{ptr @ty_bfloat, !10, !16}
!16 = !{!17, !18, !14}
!17 = !{i32 0, !"air.buffer", !"air.location_index", i32 0, i32 1, !"air.read_write", !"air.address_space", i32 1, !"air.arg_type_size", i32 2, !"air.arg_type_align_size", i32 2, !"air.arg_type_name", !"bfloat", !"air.arg_name", !"o"}
!18 = !{i32 1, !"air.buffer", !"air.location_index", i32 1, i32 1, !"air.read", !"air.address_space", i32 1, !"air.arg_type_size", i32 2, !"air.arg_type_align_size", i32 2, !"air.arg_type_name", !"bfloat", !"air.arg_name", !"in"}
!19 = !{ptr @ty_float, !10, !20}
!20 = !{!21, !22, !14}
!21 = !{i32 0, !"air.buffer", !"air.location_index", i32 0, i32 1, !"air.read_write", !"air.address_space", i32 1, !"air.arg_type_size", i32 4, !"air.arg_type_align_size", i32 4, !"air.arg_type_name", !"float", !"air.arg_name", !"o"}
!22 = !{i32 1, !"air.buffer", !"air.location_index", i32 1, i32 1, !"air.read", !"air.address_space", i32 1, !"air.arg_type_size", i32 4, !"air.arg_type_align_size", i32 4, !"air.arg_type_name", !"float", !"air.arg_name", !"in"}
!23 = !{ptr @ty_int8, !10, !24}
!24 = !{!25, !26, !14}
!25 = !{i32 0, !"air.buffer", !"air.location_index", i32 0, i32 1, !"air.read_write", !"air.address_space", i32 1, !"air.arg_type_size", i32 1, !"air.arg_type_align_size", i32 1, !"air.arg_type_name", !"char", !"air.arg_name", !"o"}
!26 = !{i32 1, !"air.buffer", !"air.location_index", i32 1, i32 1, !"air.read", !"air.address_space", i32 1, !"air.arg_type_size", i32 1, !"air.arg_type_align_size", i32 1, !"air.arg_type_name", !"char", !"air.arg_name", !"in"}
!27 = !{ptr @ty_uint8, !10, !28}
!28 = !{!29, !30, !14}
!29 = !{i32 0, !"air.buffer", !"air.location_index", i32 0, i32 1, !"air.read_write", !"air.address_space", i32 1, !"air.arg_type_size", i32 1, !"air.arg_type_align_size", i32 1, !"air.arg_type_name", !"uchar", !"air.arg_name", !"o"}
!30 = !{i32 1, !"air.buffer", !"air.location_index", i32 1, i32 1, !"air.read", !"air.address_space", i32 1, !"air.arg_type_size", i32 1, !"air.arg_type_align_size", i32 1, !"air.arg_type_name", !"uchar", !"air.arg_name", !"in"}
!31 = !{ptr @ty_int16, !10, !32}
!32 = !{!33, !34, !14}
!33 = !{i32 0, !"air.buffer", !"air.location_index", i32 0, i32 1, !"air.read_write", !"air.address_space", i32 1, !"air.arg_type_size", i32 2, !"air.arg_type_align_size", i32 2, !"air.arg_type_name", !"short", !"air.arg_name", !"o"}
!34 = !{i32 1, !"air.buffer", !"air.location_index", i32 1, i32 1, !"air.read", !"air.address_space", i32 1, !"air.arg_type_size", i32 2, !"air.arg_type_align_size", i32 2, !"air.arg_type_name", !"short", !"air.arg_name", !"in"}
!35 = !{ptr @ty_uint16, !10, !36}
!36 = !{!37, !38, !14}
!37 = !{i32 0, !"air.buffer", !"air.location_index", i32 0, i32 1, !"air.read_write", !"air.address_space", i32 1, !"air.arg_type_size", i32 2, !"air.arg_type_align_size", i32 2, !"air.arg_type_name", !"ushort", !"air.arg_name", !"o"}
!38 = !{i32 1, !"air.buffer", !"air.location_index", i32 1, i32 1, !"air.read", !"air.address_space", i32 1, !"air.arg_type_size", i32 2, !"air.arg_type_align_size", i32 2, !"air.arg_type_name", !"ushort", !"air.arg_name", !"in"}
!39 = !{ptr @ty_int32, !10, !40}
!40 = !{!41, !42, !14}
!41 = !{i32 0, !"air.buffer", !"air.location_index", i32 0, i32 1, !"air.read_write", !"air.address_space", i32 1, !"air.arg_type_size", i32 4, !"air.arg_type_align_size", i32 4, !"air.arg_type_name", !"int", !"air.arg_name", !"o"}
!42 = !{i32 1, !"air.buffer", !"air.location_index", i32 1, i32 1, !"air.read", !"air.address_space", i32 1, !"air.arg_type_size", i32 4, !"air.arg_type_align_size", i32 4, !"air.arg_type_name", !"int", !"air.arg_name", !"in"}
!43 = !{ptr @ty_uint32, !10, !44}
!44 = !{!45, !46, !14}
!45 = !{i32 0, !"air.buffer", !"air.location_index", i32 0, i32 1, !"air.read_write", !"air.address_space", i32 1, !"air.arg_type_size", i32 4, !"air.arg_type_align_size", i32 4, !"air.arg_type_name", !"uint", !"air.arg_name", !"o"}
!46 = !{i32 1, !"air.buffer", !"air.location_index", i32 1, i32 1, !"air.read", !"air.address_space", i32 1, !"air.arg_type_size", i32 4, !"air.arg_type_align_size", i32 4, !"air.arg_type_name", !"uint", !"air.arg_name", !"in"}
!47 = !{ptr @ty_float_threadgroup, !10, !48}
!48 = !{!21, !49, !50}
!49 = !{i32 1, !"air.buffer", !"air.location_index", i32 0, i32 1, !"air.read_write", !"air.address_space", i32 3, !"air.arg_type_size", i32 4, !"air.arg_type_align_size", i32 4, !"air.arg_type_name", !"float", !"air.arg_name", !"g"}
!50 = !{i32 2, !"air.thread_position_in_threadgroup", !"air.arg_type_name", !"uint", !"air.arg_name", !"i"}
!51 = !{!"air.compile.denorms_disable"}
!52 = !{!"air.compile.fast_math_enable"}
!53 = !{!"air.compile.framebuffer_fetch_enable"}
!54 = !{!"Apple metal version 32023.864 (metalfe-32023.864)"}
!55 = !{i32 2, i32 8, i32 0}
!56 = !{!"Metal", i32 4, i32 0, i32 0}
!57 = !{!"tensor_types.metal"}
!58 = !{!59, !59, i64 0}
!59 = !{!"half", !60, i64 0}
!60 = !{!"omnipotent char", !61, i64 0}
!61 = !{!"Simple C++ TBAA"}
!62 = !{!63}
!63 = distinct !{!63, !64, !"air-alias-scope-arg(1)"}
!64 = distinct !{!64, !"air-alias-scopes(ty_half)"}
!65 = !{!66}
!66 = distinct !{!66, !64, !"air-alias-scope-arg(0)"}
!67 = !{!68, !68, i64 0}
!68 = !{!"int", !60, i64 0}
!69 = !{!70, !70, i64 0}
!70 = !{!"bfloat", !60, i64 0}
!71 = !{!72}
!72 = distinct !{!72, !73, !"air-alias-scope-arg(1)"}
!73 = distinct !{!73, !"air-alias-scopes(ty_bfloat)"}
!74 = !{!75}
!75 = distinct !{!75, !73, !"air-alias-scope-arg(0)"}
!76 = !{!77, !77, i64 0}
!77 = !{!"float", !60, i64 0}
!78 = !{!79}
!79 = distinct !{!79, !80, !"air-alias-scope-arg(1)"}
!80 = distinct !{!80, !"air-alias-scopes(ty_float)"}
!81 = !{!82}
!82 = distinct !{!82, !80, !"air-alias-scope-arg(0)"}
!83 = !{!60, !60, i64 0}
!84 = !{!85}
!85 = distinct !{!85, !86, !"air-alias-scope-arg(1)"}
!86 = distinct !{!86, !"air-alias-scopes(ty_int8)"}
!87 = !{!88}
!88 = distinct !{!88, !86, !"air-alias-scope-arg(0)"}
!89 = !{!90}
!90 = distinct !{!90, !91, !"air-alias-scope-arg(1)"}
!91 = distinct !{!91, !"air-alias-scopes(ty_uint8)"}
!92 = !{!93}
!93 = distinct !{!93, !91, !"air-alias-scope-arg(0)"}
!94 = !{!95, !95, i64 0}
!95 = !{!"short", !60, i64 0}
!96 = !{!97}
!97 = distinct !{!97, !98, !"air-alias-scope-arg(1)"}
!98 = distinct !{!98, !"air-alias-scopes(ty_int16)"}
!99 = !{!100}
!100 = distinct !{!100, !98, !"air-alias-scope-arg(0)"}
!101 = !{!102}
!102 = distinct !{!102, !103, !"air-alias-scope-arg(1)"}
!103 = distinct !{!103, !"air-alias-scopes(ty_uint16)"}
!104 = !{!105}
!105 = distinct !{!105, !103, !"air-alias-scope-arg(0)"}
!106 = !{!107}
!107 = distinct !{!107, !108, !"air-alias-scope-arg(1)"}
!108 = distinct !{!108, !"air-alias-scopes(ty_int32)"}
!109 = !{!110}
!110 = distinct !{!110, !108, !"air-alias-scope-arg(0)"}
!111 = !{!112}
!112 = distinct !{!112, !113, !"air-alias-scope-arg(1)"}
!113 = distinct !{!113, !"air-alias-scopes(ty_uint32)"}
!114 = !{!115}
!115 = distinct !{!115, !113, !"air-alias-scope-arg(0)"}
!116 = !{!117}
!117 = distinct !{!117, !118, !"air-alias-scope-arg(0)"}
!118 = distinct !{!118, !"air-alias-scopes(ty_float_threadgroup)"}
!119 = !{!120}
!120 = distinct !{!120, !118, !"air-alias-scope-arg(1)"}
