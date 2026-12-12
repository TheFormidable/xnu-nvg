; ModuleID = '/Users/ike/xnu-nvg-work/rt-air/rt_intersect.air'
source_filename = "rt-src/rt_intersect.metal"
target datalayout = "e-p:64:64:64-i1:8:8-i8:8:8-i16:16:16-i32:32:32-i64:64:64-f32:32:32-f64:64:64-v16:16:16-v24:32:32-v32:32:32-v48:64:64-v64:64:64-v96:128:128-v128:128:128-v192:256:256-v256:256:256-v512:512:512-v1024:1024:1024-n8:16:32"
target triple = "air64_v27-apple-macosx15.0.0"

%struct.R = type { <3 x float>, float, <3 x float>, float, [12 x i8] }

; Function Attrs: mustprogress nounwind willreturn
define void @isect_default(ptr addrspace(1) %0, ptr addrspace(1) nocapture noundef readonly "air-buffer-no-alias" %1, ptr addrspace(1) nocapture noundef writeonly "air-buffer-no-alias" %2, i32 noundef %3) local_unnamed_addr #0 {
  %5 = zext i32 %3 to i64
  %6 = getelementptr inbounds %struct.R, ptr addrspace(1) %1, i64 %5, i32 0
  %7 = load <3 x float>, ptr addrspace(1) %6, align 16, !tbaa !55, !alias.scope !58, !noalias !61
  %8 = getelementptr inbounds %struct.R, ptr addrspace(1) %1, i64 %5, i32 2
  %9 = load <3 x float>, ptr addrspace(1) %8, align 16, !tbaa !55, !alias.scope !58, !noalias !61
  %10 = getelementptr inbounds %struct.R, ptr addrspace(1) %1, i64 %5, i32 1
  %11 = load float, ptr addrspace(1) %10, align 16, !tbaa !64, !alias.scope !58, !noalias !61
  %12 = getelementptr inbounds %struct.R, ptr addrspace(1) %1, i64 %5, i32 3
  %13 = load float, ptr addrspace(1) %12, align 16, !tbaa !67, !alias.scope !58, !noalias !61
  %14 = tail call ptr addrspace(1) @air.get_null_intersection_function_table() #5
  %15 = tail call { i32, float, i32, i32, ptr addrspace(1), <2 x float>, i1 } @air.intersect.triangle_data(<3 x float> %7, <3 x float> %9, float %11, float %13, ptr addrspace(1) readonly %0, ptr addrspace(1) readonly %14, ptr null, i64 0, i32 0, i32 0, i32 0, i32 0, i32 0, i32 3, i32 -1, i32 -1, i32 0, i1 false) #6
  %16 = extractvalue { i32, float, i32, i32, ptr addrspace(1), <2 x float>, i1 } %15, 0
  %17 = extractvalue { i32, float, i32, i32, ptr addrspace(1), <2 x float>, i1 } %15, 1
  %18 = extractvalue { i32, float, i32, i32, ptr addrspace(1), <2 x float>, i1 } %15, 2
  %19 = bitcast float %17 to i32
  %20 = insertelement <4 x i32> <i32 poison, i32 poison, i32 poison, i32 0>, i32 %16, i64 0
  %21 = insertelement <4 x i32> %20, i32 %19, i64 1
  %22 = insertelement <4 x i32> %21, i32 %18, i64 2
  %23 = getelementptr inbounds <4 x i32>, ptr addrspace(1) %2, i64 %5
  store <4 x i32> %22, ptr addrspace(1) %23, align 16, !tbaa !55, !alias.scope !68, !noalias !69
  ret void
}

; Function Attrs: mustprogress nounwind willreturn
define void @isect_bary(ptr addrspace(1) %0, ptr addrspace(1) nocapture noundef readonly "air-buffer-no-alias" %1, ptr addrspace(1) nocapture noundef writeonly "air-buffer-no-alias" %2, i32 noundef %3) local_unnamed_addr #0 {
  %5 = zext i32 %3 to i64
  %6 = getelementptr inbounds %struct.R, ptr addrspace(1) %1, i64 %5, i32 0
  %7 = load <3 x float>, ptr addrspace(1) %6, align 16, !tbaa !55, !alias.scope !70, !noalias !73
  %8 = getelementptr inbounds %struct.R, ptr addrspace(1) %1, i64 %5, i32 2
  %9 = load <3 x float>, ptr addrspace(1) %8, align 16, !tbaa !55, !alias.scope !70, !noalias !73
  %10 = getelementptr inbounds %struct.R, ptr addrspace(1) %1, i64 %5, i32 1
  %11 = load float, ptr addrspace(1) %10, align 16, !tbaa !64, !alias.scope !70, !noalias !73
  %12 = getelementptr inbounds %struct.R, ptr addrspace(1) %1, i64 %5, i32 3
  %13 = load float, ptr addrspace(1) %12, align 16, !tbaa !67, !alias.scope !70, !noalias !73
  %14 = tail call ptr addrspace(1) @air.get_null_intersection_function_table() #5
  %15 = tail call { i32, float, i32, i32, ptr addrspace(1), <2 x float>, i1 } @air.intersect.triangle_data(<3 x float> %7, <3 x float> %9, float %11, float %13, ptr addrspace(1) readonly %0, ptr addrspace(1) readonly %14, ptr null, i64 0, i32 0, i32 0, i32 0, i32 0, i32 0, i32 3, i32 -1, i32 -1, i32 0, i1 false) #6
  %16 = extractvalue { i32, float, i32, i32, ptr addrspace(1), <2 x float>, i1 } %15, 5
  %17 = shufflevector <2 x float> %16, <2 x float> poison, <4 x i32> <i32 0, i32 1, i32 poison, i32 poison>
  %18 = shufflevector <4 x float> %17, <4 x float> <float poison, float poison, float 0.000000e+00, float 0.000000e+00>, <4 x i32> <i32 0, i32 1, i32 6, i32 7>
  %19 = getelementptr inbounds <4 x float>, ptr addrspace(1) %2, i64 %5
  store <4 x float> %18, ptr addrspace(1) %19, align 16, !tbaa !55, !alias.scope !76, !noalias !77
  ret void
}

; Function Attrs: mustprogress nounwind willreturn
define void @isect_geomid(ptr addrspace(1) %0, ptr addrspace(1) nocapture noundef readonly "air-buffer-no-alias" %1, ptr addrspace(1) nocapture noundef writeonly "air-buffer-no-alias" %2, i32 noundef %3) local_unnamed_addr #0 {
  %5 = zext i32 %3 to i64
  %6 = getelementptr inbounds %struct.R, ptr addrspace(1) %1, i64 %5, i32 0
  %7 = load <3 x float>, ptr addrspace(1) %6, align 16, !tbaa !55, !alias.scope !78, !noalias !81
  %8 = getelementptr inbounds %struct.R, ptr addrspace(1) %1, i64 %5, i32 2
  %9 = load <3 x float>, ptr addrspace(1) %8, align 16, !tbaa !55, !alias.scope !78, !noalias !81
  %10 = getelementptr inbounds %struct.R, ptr addrspace(1) %1, i64 %5, i32 1
  %11 = load float, ptr addrspace(1) %10, align 16, !tbaa !64, !alias.scope !78, !noalias !81
  %12 = getelementptr inbounds %struct.R, ptr addrspace(1) %1, i64 %5, i32 3
  %13 = load float, ptr addrspace(1) %12, align 16, !tbaa !67, !alias.scope !78, !noalias !81
  %14 = tail call ptr addrspace(1) @air.get_null_intersection_function_table() #5
  %15 = tail call { i32, float, i32, i32, ptr addrspace(1), <2 x float>, i1 } @air.intersect.triangle_data(<3 x float> %7, <3 x float> %9, float %11, float %13, ptr addrspace(1) readonly %0, ptr addrspace(1) readonly %14, ptr null, i64 0, i32 0, i32 0, i32 0, i32 0, i32 0, i32 3, i32 -1, i32 -1, i32 0, i1 false) #6
  %16 = extractvalue { i32, float, i32, i32, ptr addrspace(1), <2 x float>, i1 } %15, 2
  %17 = extractvalue { i32, float, i32, i32, ptr addrspace(1), <2 x float>, i1 } %15, 3
  %18 = insertelement <4 x i32> <i32 poison, i32 poison, i32 0, i32 0>, i32 %17, i64 0
  %19 = insertelement <4 x i32> %18, i32 %16, i64 1
  %20 = getelementptr inbounds <4 x i32>, ptr addrspace(1) %2, i64 %5
  store <4 x i32> %19, ptr addrspace(1) %20, align 16, !tbaa !55, !alias.scope !84, !noalias !85
  ret void
}

; Function Attrs: mustprogress nounwind willreturn
define void @isect_frontface(ptr addrspace(1) %0, ptr addrspace(1) nocapture noundef readonly "air-buffer-no-alias" %1, ptr addrspace(1) nocapture noundef writeonly "air-buffer-no-alias" %2, i32 noundef %3) local_unnamed_addr #0 {
  %5 = zext i32 %3 to i64
  %6 = getelementptr inbounds %struct.R, ptr addrspace(1) %1, i64 %5, i32 0
  %7 = load <3 x float>, ptr addrspace(1) %6, align 16, !tbaa !55, !alias.scope !86, !noalias !89
  %8 = getelementptr inbounds %struct.R, ptr addrspace(1) %1, i64 %5, i32 2
  %9 = load <3 x float>, ptr addrspace(1) %8, align 16, !tbaa !55, !alias.scope !86, !noalias !89
  %10 = getelementptr inbounds %struct.R, ptr addrspace(1) %1, i64 %5, i32 1
  %11 = load float, ptr addrspace(1) %10, align 16, !tbaa !64, !alias.scope !86, !noalias !89
  %12 = getelementptr inbounds %struct.R, ptr addrspace(1) %1, i64 %5, i32 3
  %13 = load float, ptr addrspace(1) %12, align 16, !tbaa !67, !alias.scope !86, !noalias !89
  %14 = tail call ptr addrspace(1) @air.get_null_intersection_function_table() #5
  %15 = tail call { i32, float, i32, i32, ptr addrspace(1), <2 x float>, i1 } @air.intersect.triangle_data(<3 x float> %7, <3 x float> %9, float %11, float %13, ptr addrspace(1) readonly %0, ptr addrspace(1) readonly %14, ptr null, i64 0, i32 0, i32 0, i32 0, i32 0, i32 0, i32 3, i32 -1, i32 -1, i32 0, i1 false) #6
  %16 = extractvalue { i32, float, i32, i32, ptr addrspace(1), <2 x float>, i1 } %15, 6
  %17 = zext i1 %16 to i32
  %18 = getelementptr inbounds i32, ptr addrspace(1) %2, i64 %5
  store i32 %17, ptr addrspace(1) %18, align 4, !tbaa !92, !alias.scope !94, !noalias !95
  ret void
}

; Function Attrs: mustprogress nounwind willreturn
define void @isect_instancing(ptr addrspace(1) %0, ptr addrspace(1) nocapture noundef readonly "air-buffer-no-alias" %1, ptr addrspace(1) nocapture noundef writeonly "air-buffer-no-alias" %2, i32 noundef %3) local_unnamed_addr #0 {
  %5 = zext i32 %3 to i64
  %6 = getelementptr inbounds %struct.R, ptr addrspace(1) %1, i64 %5, i32 0
  %7 = load <3 x float>, ptr addrspace(1) %6, align 16, !tbaa !55, !alias.scope !96, !noalias !99
  %8 = getelementptr inbounds %struct.R, ptr addrspace(1) %1, i64 %5, i32 2
  %9 = load <3 x float>, ptr addrspace(1) %8, align 16, !tbaa !55, !alias.scope !96, !noalias !99
  %10 = getelementptr inbounds %struct.R, ptr addrspace(1) %1, i64 %5, i32 1
  %11 = load float, ptr addrspace(1) %10, align 16, !tbaa !64, !alias.scope !96, !noalias !99
  %12 = getelementptr inbounds %struct.R, ptr addrspace(1) %1, i64 %5, i32 3
  %13 = load float, ptr addrspace(1) %12, align 16, !tbaa !67, !alias.scope !96, !noalias !99
  %14 = tail call ptr addrspace(1) @air.get_null_intersection_function_table() #5
  %15 = tail call { i32, float, i32, i32, ptr addrspace(1), i32, i32, <2 x float>, i1 } @air.intersect.instancing.triangle_data(<3 x float> %7, <3 x float> %9, float %11, float %13, ptr addrspace(1) readonly %0, i32 -1, ptr addrspace(1) readonly %14, ptr null, i64 0, i32 0, i32 0, i32 0, i32 0, i32 0, i32 3, i32 -1, i32 -1, i32 0, i1 false, i1 false) #6
  %16 = extractvalue { i32, float, i32, i32, ptr addrspace(1), i32, i32, <2 x float>, i1 } %15, 2
  %17 = extractvalue { i32, float, i32, i32, ptr addrspace(1), i32, i32, <2 x float>, i1 } %15, 3
  %18 = extractvalue { i32, float, i32, i32, ptr addrspace(1), i32, i32, <2 x float>, i1 } %15, 5
  %19 = extractvalue { i32, float, i32, i32, ptr addrspace(1), i32, i32, <2 x float>, i1 } %15, 6
  %20 = insertelement <4 x i32> undef, i32 %18, i64 0
  %21 = insertelement <4 x i32> %20, i32 %19, i64 1
  %22 = insertelement <4 x i32> %21, i32 %16, i64 2
  %23 = insertelement <4 x i32> %22, i32 %17, i64 3
  %24 = getelementptr inbounds <4 x i32>, ptr addrspace(1) %2, i64 %5
  store <4 x i32> %23, ptr addrspace(1) %24, align 16, !tbaa !55, !alias.scope !102, !noalias !103
  ret void
}

; Function Attrs: mustprogress nounwind willreturn
define void @isect_instancing_mask(ptr addrspace(1) %0, ptr addrspace(1) nocapture noundef readonly "air-buffer-no-alias" %1, ptr addrspace(1) nocapture noundef writeonly "air-buffer-no-alias" %2, i32 noundef %3) local_unnamed_addr #0 {
  %5 = zext i32 %3 to i64
  %6 = getelementptr inbounds %struct.R, ptr addrspace(1) %1, i64 %5, i32 0
  %7 = load <3 x float>, ptr addrspace(1) %6, align 16, !tbaa !55, !alias.scope !104, !noalias !107
  %8 = getelementptr inbounds %struct.R, ptr addrspace(1) %1, i64 %5, i32 2
  %9 = load <3 x float>, ptr addrspace(1) %8, align 16, !tbaa !55, !alias.scope !104, !noalias !107
  %10 = getelementptr inbounds %struct.R, ptr addrspace(1) %1, i64 %5, i32 1
  %11 = load float, ptr addrspace(1) %10, align 16, !tbaa !64, !alias.scope !104, !noalias !107
  %12 = getelementptr inbounds %struct.R, ptr addrspace(1) %1, i64 %5, i32 3
  %13 = load float, ptr addrspace(1) %12, align 16, !tbaa !67, !alias.scope !104, !noalias !107
  %14 = and i32 %3, 255
  %15 = tail call ptr addrspace(1) @air.get_null_intersection_function_table() #5
  %16 = tail call { i32, float, i32, i32, ptr addrspace(1), i32, i32, <2 x float>, i1 } @air.intersect.instancing.triangle_data(<3 x float> %7, <3 x float> %9, float %11, float %13, ptr addrspace(1) readonly %0, i32 %14, ptr addrspace(1) readonly %15, ptr null, i64 0, i32 0, i32 0, i32 0, i32 0, i32 0, i32 3, i32 -1, i32 -1, i32 0, i1 false, i1 false) #6
  %17 = extractvalue { i32, float, i32, i32, ptr addrspace(1), i32, i32, <2 x float>, i1 } %16, 0
  %18 = getelementptr inbounds i32, ptr addrspace(1) %2, i64 %5
  store i32 %17, ptr addrspace(1) %18, align 4, !tbaa !92, !alias.scope !110, !noalias !111
  ret void
}

; Function Attrs: mustprogress nounwind willreturn
define void @isect_instancing_xform(ptr addrspace(1) %0, ptr addrspace(1) nocapture noundef readonly "air-buffer-no-alias" %1, ptr addrspace(1) nocapture noundef writeonly "air-buffer-no-alias" %2, i32 noundef %3) local_unnamed_addr #0 {
  %5 = zext i32 %3 to i64
  %6 = getelementptr inbounds %struct.R, ptr addrspace(1) %1, i64 %5, i32 0
  %7 = load <3 x float>, ptr addrspace(1) %6, align 16, !tbaa !55, !alias.scope !112, !noalias !115
  %8 = getelementptr inbounds %struct.R, ptr addrspace(1) %1, i64 %5, i32 2
  %9 = load <3 x float>, ptr addrspace(1) %8, align 16, !tbaa !55, !alias.scope !112, !noalias !115
  %10 = getelementptr inbounds %struct.R, ptr addrspace(1) %1, i64 %5, i32 1
  %11 = load float, ptr addrspace(1) %10, align 16, !tbaa !64, !alias.scope !112, !noalias !115
  %12 = getelementptr inbounds %struct.R, ptr addrspace(1) %1, i64 %5, i32 3
  %13 = load float, ptr addrspace(1) %12, align 16, !tbaa !67, !alias.scope !112, !noalias !115
  %14 = tail call ptr addrspace(1) @air.get_null_intersection_function_table() #5
  %15 = tail call { i32, float, i32, i32, ptr addrspace(1), i32, i32, <2 x float>, i1, <3 x float>, <3 x float>, <3 x float>, <3 x float>, <3 x float>, <3 x float>, <3 x float>, <3 x float> } @air.intersect.instancing.triangle_data.world_space_data(<3 x float> %7, <3 x float> %9, float %11, float %13, ptr addrspace(1) readonly %0, i32 -1, ptr addrspace(1) readonly %14, ptr null, i64 0, i32 0, i32 0, i32 0, i32 0, i32 0, i32 3, i32 -1, i32 -1, i32 0, i1 false, i1 false) #6
  %16 = extractvalue { i32, float, i32, i32, ptr addrspace(1), i32, i32, <2 x float>, i1, <3 x float>, <3 x float>, <3 x float>, <3 x float>, <3 x float>, <3 x float>, <3 x float>, <3 x float> } %15, 12
  %17 = shufflevector <3 x float> %16, <3 x float> poison, <4 x i32> <i32 0, i32 1, i32 2, i32 poison>
  %18 = insertelement <4 x float> %17, float 0.000000e+00, i64 3
  %19 = getelementptr inbounds <4 x float>, ptr addrspace(1) %2, i64 %5
  store <4 x float> %18, ptr addrspace(1) %19, align 16, !tbaa !55, !alias.scope !118, !noalias !119
  ret void
}

; Function Attrs: mustprogress nounwind willreturn
define void @isect_any(ptr addrspace(1) %0, ptr addrspace(1) nocapture noundef readonly "air-buffer-no-alias" %1, ptr addrspace(1) nocapture noundef writeonly "air-buffer-no-alias" %2, i32 noundef %3) local_unnamed_addr #0 {
  %5 = zext i32 %3 to i64
  %6 = getelementptr inbounds %struct.R, ptr addrspace(1) %1, i64 %5, i32 0
  %7 = load <3 x float>, ptr addrspace(1) %6, align 16, !tbaa !55, !alias.scope !120, !noalias !123
  %8 = getelementptr inbounds %struct.R, ptr addrspace(1) %1, i64 %5, i32 2
  %9 = load <3 x float>, ptr addrspace(1) %8, align 16, !tbaa !55, !alias.scope !120, !noalias !123
  %10 = getelementptr inbounds %struct.R, ptr addrspace(1) %1, i64 %5, i32 1
  %11 = load float, ptr addrspace(1) %10, align 16, !tbaa !64, !alias.scope !120, !noalias !123
  %12 = getelementptr inbounds %struct.R, ptr addrspace(1) %1, i64 %5, i32 3
  %13 = load float, ptr addrspace(1) %12, align 16, !tbaa !67, !alias.scope !120, !noalias !123
  %14 = tail call ptr addrspace(1) @air.get_null_intersection_function_table() #5
  %15 = tail call { i32, float, i32, i32, ptr addrspace(1), <2 x float>, i1 } @air.intersect.triangle_data(<3 x float> %7, <3 x float> %9, float %11, float %13, ptr addrspace(1) readonly %0, ptr addrspace(1) readonly %14, ptr null, i64 0, i32 0, i32 0, i32 0, i32 0, i32 0, i32 3, i32 -1, i32 -1, i32 0, i1 true) #6
  %16 = extractvalue { i32, float, i32, i32, ptr addrspace(1), <2 x float>, i1 } %15, 0
  %17 = getelementptr inbounds i32, ptr addrspace(1) %2, i64 %5
  store i32 %16, ptr addrspace(1) %17, align 4, !tbaa !92, !alias.scope !126, !noalias !127
  ret void
}

; Function Attrs: mustprogress nounwind willreturn
define void @isect_cull_back(ptr addrspace(1) %0, ptr addrspace(1) nocapture noundef readonly "air-buffer-no-alias" %1, ptr addrspace(1) nocapture noundef writeonly "air-buffer-no-alias" %2, i32 noundef %3) local_unnamed_addr #0 {
  %5 = zext i32 %3 to i64
  %6 = getelementptr inbounds %struct.R, ptr addrspace(1) %1, i64 %5, i32 0
  %7 = load <3 x float>, ptr addrspace(1) %6, align 16, !tbaa !55, !alias.scope !128, !noalias !131
  %8 = getelementptr inbounds %struct.R, ptr addrspace(1) %1, i64 %5, i32 2
  %9 = load <3 x float>, ptr addrspace(1) %8, align 16, !tbaa !55, !alias.scope !128, !noalias !131
  %10 = getelementptr inbounds %struct.R, ptr addrspace(1) %1, i64 %5, i32 1
  %11 = load float, ptr addrspace(1) %10, align 16, !tbaa !64, !alias.scope !128, !noalias !131
  %12 = getelementptr inbounds %struct.R, ptr addrspace(1) %1, i64 %5, i32 3
  %13 = load float, ptr addrspace(1) %12, align 16, !tbaa !67, !alias.scope !128, !noalias !131
  %14 = tail call ptr addrspace(1) @air.get_null_intersection_function_table() #5
  %15 = tail call { i32, float, i32, i32, ptr addrspace(1), <2 x float>, i1 } @air.intersect.triangle_data(<3 x float> %7, <3 x float> %9, float %11, float %13, ptr addrspace(1) readonly %0, ptr addrspace(1) readonly %14, ptr null, i64 0, i32 0, i32 2, i32 0, i32 0, i32 0, i32 3, i32 -1, i32 -1, i32 0, i1 false) #6
  %16 = extractvalue { i32, float, i32, i32, ptr addrspace(1), <2 x float>, i1 } %15, 0
  %17 = getelementptr inbounds i32, ptr addrspace(1) %2, i64 %5
  store i32 %16, ptr addrspace(1) %17, align 4, !tbaa !92, !alias.scope !134, !noalias !135
  ret void
}

; Function Attrs: mustprogress nounwind willreturn
define void @isect_cull_front(ptr addrspace(1) %0, ptr addrspace(1) nocapture noundef readonly "air-buffer-no-alias" %1, ptr addrspace(1) nocapture noundef writeonly "air-buffer-no-alias" %2, i32 noundef %3) local_unnamed_addr #0 {
  %5 = zext i32 %3 to i64
  %6 = getelementptr inbounds %struct.R, ptr addrspace(1) %1, i64 %5, i32 0
  %7 = load <3 x float>, ptr addrspace(1) %6, align 16, !tbaa !55, !alias.scope !136, !noalias !139
  %8 = getelementptr inbounds %struct.R, ptr addrspace(1) %1, i64 %5, i32 2
  %9 = load <3 x float>, ptr addrspace(1) %8, align 16, !tbaa !55, !alias.scope !136, !noalias !139
  %10 = getelementptr inbounds %struct.R, ptr addrspace(1) %1, i64 %5, i32 1
  %11 = load float, ptr addrspace(1) %10, align 16, !tbaa !64, !alias.scope !136, !noalias !139
  %12 = getelementptr inbounds %struct.R, ptr addrspace(1) %1, i64 %5, i32 3
  %13 = load float, ptr addrspace(1) %12, align 16, !tbaa !67, !alias.scope !136, !noalias !139
  %14 = tail call ptr addrspace(1) @air.get_null_intersection_function_table() #5
  %15 = tail call { i32, float, i32, i32, ptr addrspace(1), <2 x float>, i1 } @air.intersect.triangle_data(<3 x float> %7, <3 x float> %9, float %11, float %13, ptr addrspace(1) readonly %0, ptr addrspace(1) readonly %14, ptr null, i64 0, i32 0, i32 1, i32 0, i32 0, i32 0, i32 3, i32 -1, i32 -1, i32 0, i1 false) #6
  %16 = extractvalue { i32, float, i32, i32, ptr addrspace(1), <2 x float>, i1 } %15, 0
  %17 = getelementptr inbounds i32, ptr addrspace(1) %2, i64 %5
  store i32 %16, ptr addrspace(1) %17, align 4, !tbaa !92, !alias.scope !142, !noalias !143
  ret void
}

; Function Attrs: mustprogress nounwind willreturn
define void @isect_ccw(ptr addrspace(1) %0, ptr addrspace(1) nocapture noundef readonly "air-buffer-no-alias" %1, ptr addrspace(1) nocapture noundef writeonly "air-buffer-no-alias" %2, i32 noundef %3) local_unnamed_addr #0 {
  %5 = zext i32 %3 to i64
  %6 = getelementptr inbounds %struct.R, ptr addrspace(1) %1, i64 %5, i32 0
  %7 = load <3 x float>, ptr addrspace(1) %6, align 16, !tbaa !55, !alias.scope !144, !noalias !147
  %8 = getelementptr inbounds %struct.R, ptr addrspace(1) %1, i64 %5, i32 2
  %9 = load <3 x float>, ptr addrspace(1) %8, align 16, !tbaa !55, !alias.scope !144, !noalias !147
  %10 = getelementptr inbounds %struct.R, ptr addrspace(1) %1, i64 %5, i32 1
  %11 = load float, ptr addrspace(1) %10, align 16, !tbaa !64, !alias.scope !144, !noalias !147
  %12 = getelementptr inbounds %struct.R, ptr addrspace(1) %1, i64 %5, i32 3
  %13 = load float, ptr addrspace(1) %12, align 16, !tbaa !67, !alias.scope !144, !noalias !147
  %14 = tail call ptr addrspace(1) @air.get_null_intersection_function_table() #5
  %15 = tail call { i32, float, i32, i32, ptr addrspace(1), <2 x float>, i1 } @air.intersect.triangle_data(<3 x float> %7, <3 x float> %9, float %11, float %13, ptr addrspace(1) readonly %0, ptr addrspace(1) readonly %14, ptr null, i64 0, i32 1, i32 0, i32 0, i32 0, i32 0, i32 3, i32 -1, i32 -1, i32 0, i1 false) #6
  %16 = extractvalue { i32, float, i32, i32, ptr addrspace(1), <2 x float>, i1 } %15, 0
  %17 = getelementptr inbounds i32, ptr addrspace(1) %2, i64 %5
  store i32 %16, ptr addrspace(1) %17, align 4, !tbaa !92, !alias.scope !150, !noalias !151
  ret void
}

; Function Attrs: mustprogress nounwind willreturn
define void @isect_opaque(ptr addrspace(1) %0, ptr addrspace(1) nocapture noundef readonly "air-buffer-no-alias" %1, ptr addrspace(1) nocapture noundef writeonly "air-buffer-no-alias" %2, i32 noundef %3) local_unnamed_addr #0 {
  %5 = zext i32 %3 to i64
  %6 = getelementptr inbounds %struct.R, ptr addrspace(1) %1, i64 %5, i32 0
  %7 = load <3 x float>, ptr addrspace(1) %6, align 16, !tbaa !55, !alias.scope !152, !noalias !155
  %8 = getelementptr inbounds %struct.R, ptr addrspace(1) %1, i64 %5, i32 2
  %9 = load <3 x float>, ptr addrspace(1) %8, align 16, !tbaa !55, !alias.scope !152, !noalias !155
  %10 = getelementptr inbounds %struct.R, ptr addrspace(1) %1, i64 %5, i32 1
  %11 = load float, ptr addrspace(1) %10, align 16, !tbaa !64, !alias.scope !152, !noalias !155
  %12 = getelementptr inbounds %struct.R, ptr addrspace(1) %1, i64 %5, i32 3
  %13 = load float, ptr addrspace(1) %12, align 16, !tbaa !67, !alias.scope !152, !noalias !155
  %14 = tail call ptr addrspace(1) @air.get_null_intersection_function_table() #5
  %15 = tail call { i32, float, i32, i32, ptr addrspace(1), <2 x float>, i1 } @air.intersect.triangle_data(<3 x float> %7, <3 x float> %9, float %11, float %13, ptr addrspace(1) readonly %0, ptr addrspace(1) readonly %14, ptr null, i64 0, i32 0, i32 0, i32 0, i32 0, i32 1, i32 3, i32 -1, i32 -1, i32 0, i1 false) #6
  %16 = extractvalue { i32, float, i32, i32, ptr addrspace(1), <2 x float>, i1 } %15, 0
  %17 = getelementptr inbounds i32, ptr addrspace(1) %2, i64 %5
  store i32 %16, ptr addrspace(1) %17, align 4, !tbaa !92, !alias.scope !158, !noalias !159
  ret void
}

; Function Attrs: mustprogress nounwind willreturn
define void @isect_nonopaque(ptr addrspace(1) %0, ptr addrspace(1) nocapture noundef readonly "air-buffer-no-alias" %1, ptr addrspace(1) nocapture noundef writeonly "air-buffer-no-alias" %2, i32 noundef %3) local_unnamed_addr #0 {
  %5 = zext i32 %3 to i64
  %6 = getelementptr inbounds %struct.R, ptr addrspace(1) %1, i64 %5, i32 0
  %7 = load <3 x float>, ptr addrspace(1) %6, align 16, !tbaa !55, !alias.scope !160, !noalias !163
  %8 = getelementptr inbounds %struct.R, ptr addrspace(1) %1, i64 %5, i32 2
  %9 = load <3 x float>, ptr addrspace(1) %8, align 16, !tbaa !55, !alias.scope !160, !noalias !163
  %10 = getelementptr inbounds %struct.R, ptr addrspace(1) %1, i64 %5, i32 1
  %11 = load float, ptr addrspace(1) %10, align 16, !tbaa !64, !alias.scope !160, !noalias !163
  %12 = getelementptr inbounds %struct.R, ptr addrspace(1) %1, i64 %5, i32 3
  %13 = load float, ptr addrspace(1) %12, align 16, !tbaa !67, !alias.scope !160, !noalias !163
  %14 = tail call ptr addrspace(1) @air.get_null_intersection_function_table() #5
  %15 = tail call { i32, float, i32, i32, ptr addrspace(1), <2 x float>, i1 } @air.intersect.triangle_data(<3 x float> %7, <3 x float> %9, float %11, float %13, ptr addrspace(1) readonly %0, ptr addrspace(1) readonly %14, ptr null, i64 0, i32 0, i32 0, i32 0, i32 0, i32 2, i32 3, i32 -1, i32 -1, i32 0, i1 false) #6
  %16 = extractvalue { i32, float, i32, i32, ptr addrspace(1), <2 x float>, i1 } %15, 0
  %17 = getelementptr inbounds i32, ptr addrspace(1) %2, i64 %5
  store i32 %16, ptr addrspace(1) %17, align 4, !tbaa !92, !alias.scope !166, !noalias !167
  ret void
}

; Function Attrs: mustprogress nounwind willreturn
define void @isect_geom_tri(ptr addrspace(1) %0, ptr addrspace(1) nocapture noundef readonly "air-buffer-no-alias" %1, ptr addrspace(1) nocapture noundef writeonly "air-buffer-no-alias" %2, i32 noundef %3) local_unnamed_addr #0 {
  %5 = zext i32 %3 to i64
  %6 = getelementptr inbounds %struct.R, ptr addrspace(1) %1, i64 %5, i32 0
  %7 = load <3 x float>, ptr addrspace(1) %6, align 16, !tbaa !55, !alias.scope !168, !noalias !171
  %8 = getelementptr inbounds %struct.R, ptr addrspace(1) %1, i64 %5, i32 2
  %9 = load <3 x float>, ptr addrspace(1) %8, align 16, !tbaa !55, !alias.scope !168, !noalias !171
  %10 = getelementptr inbounds %struct.R, ptr addrspace(1) %1, i64 %5, i32 1
  %11 = load float, ptr addrspace(1) %10, align 16, !tbaa !64, !alias.scope !168, !noalias !171
  %12 = getelementptr inbounds %struct.R, ptr addrspace(1) %1, i64 %5, i32 3
  %13 = load float, ptr addrspace(1) %12, align 16, !tbaa !67, !alias.scope !168, !noalias !171
  %14 = tail call ptr addrspace(1) @air.get_null_intersection_function_table() #5
  %15 = tail call { i32, float, i32, i32, ptr addrspace(1), <2 x float>, i1 } @air.intersect.triangle_data(<3 x float> %7, <3 x float> %9, float %11, float %13, ptr addrspace(1) readonly %0, ptr addrspace(1) readonly %14, ptr null, i64 0, i32 0, i32 0, i32 0, i32 0, i32 0, i32 1, i32 -1, i32 -1, i32 0, i1 false) #6
  %16 = extractvalue { i32, float, i32, i32, ptr addrspace(1), <2 x float>, i1 } %15, 0
  %17 = getelementptr inbounds i32, ptr addrspace(1) %2, i64 %5
  store i32 %16, ptr addrspace(1) %17, align 4, !tbaa !92, !alias.scope !174, !noalias !175
  ret void
}

; Function Attrs: mustprogress nounwind willreturn
define void @isect_geom_bbox(ptr addrspace(1) %0, ptr addrspace(1) nocapture noundef readonly "air-buffer-no-alias" %1, ptr addrspace(1) nocapture noundef writeonly "air-buffer-no-alias" %2, i32 noundef %3) local_unnamed_addr #0 {
  %5 = zext i32 %3 to i64
  %6 = getelementptr inbounds %struct.R, ptr addrspace(1) %1, i64 %5, i32 0
  %7 = load <3 x float>, ptr addrspace(1) %6, align 16, !tbaa !55, !alias.scope !176, !noalias !179
  %8 = getelementptr inbounds %struct.R, ptr addrspace(1) %1, i64 %5, i32 2
  %9 = load <3 x float>, ptr addrspace(1) %8, align 16, !tbaa !55, !alias.scope !176, !noalias !179
  %10 = getelementptr inbounds %struct.R, ptr addrspace(1) %1, i64 %5, i32 1
  %11 = load float, ptr addrspace(1) %10, align 16, !tbaa !64, !alias.scope !176, !noalias !179
  %12 = getelementptr inbounds %struct.R, ptr addrspace(1) %1, i64 %5, i32 3
  %13 = load float, ptr addrspace(1) %12, align 16, !tbaa !67, !alias.scope !176, !noalias !179
  %14 = tail call ptr addrspace(1) @air.get_null_intersection_function_table() #5
  %15 = tail call { i32, float, i32, i32, ptr addrspace(1) } @air.intersect(<3 x float> %7, <3 x float> %9, float %11, float %13, ptr addrspace(1) readonly %0, ptr addrspace(1) readonly %14, ptr null, i64 0, i32 0, i32 0, i32 0, i32 0, i32 0, i32 2, i32 -1, i32 -1, i32 0, i1 false) #6
  %16 = extractvalue { i32, float, i32, i32, ptr addrspace(1) } %15, 0
  %17 = getelementptr inbounds i32, ptr addrspace(1) %2, i64 %5
  store i32 %16, ptr addrspace(1) %17, align 4, !tbaa !92, !alias.scope !182, !noalias !183
  ret void
}

; Function Attrs: mustprogress nounwind willreturn
define void @isect_cullgeom_tri(ptr addrspace(1) %0, ptr addrspace(1) nocapture noundef readonly "air-buffer-no-alias" %1, ptr addrspace(1) nocapture noundef writeonly "air-buffer-no-alias" %2, i32 noundef %3) local_unnamed_addr #0 {
  %5 = zext i32 %3 to i64
  %6 = getelementptr inbounds %struct.R, ptr addrspace(1) %1, i64 %5, i32 0
  %7 = load <3 x float>, ptr addrspace(1) %6, align 16, !tbaa !55, !alias.scope !184, !noalias !187
  %8 = getelementptr inbounds %struct.R, ptr addrspace(1) %1, i64 %5, i32 2
  %9 = load <3 x float>, ptr addrspace(1) %8, align 16, !tbaa !55, !alias.scope !184, !noalias !187
  %10 = getelementptr inbounds %struct.R, ptr addrspace(1) %1, i64 %5, i32 1
  %11 = load float, ptr addrspace(1) %10, align 16, !tbaa !64, !alias.scope !184, !noalias !187
  %12 = getelementptr inbounds %struct.R, ptr addrspace(1) %1, i64 %5, i32 3
  %13 = load float, ptr addrspace(1) %12, align 16, !tbaa !67, !alias.scope !184, !noalias !187
  %14 = tail call ptr addrspace(1) @air.get_null_intersection_function_table() #5
  %15 = tail call { i32, float, i32, i32, ptr addrspace(1), <2 x float>, i1 } @air.intersect.triangle_data(<3 x float> %7, <3 x float> %9, float %11, float %13, ptr addrspace(1) readonly %0, ptr addrspace(1) readonly %14, ptr null, i64 0, i32 0, i32 0, i32 1, i32 0, i32 0, i32 3, i32 -1, i32 -1, i32 0, i1 false) #6
  %16 = extractvalue { i32, float, i32, i32, ptr addrspace(1), <2 x float>, i1 } %15, 0
  %17 = getelementptr inbounds i32, ptr addrspace(1) %2, i64 %5
  store i32 %16, ptr addrspace(1) %17, align 4, !tbaa !92, !alias.scope !190, !noalias !191
  ret void
}

; Function Attrs: mustprogress nounwind willreturn
define void @isect_cullgeom_bbox(ptr addrspace(1) %0, ptr addrspace(1) nocapture noundef readonly "air-buffer-no-alias" %1, ptr addrspace(1) nocapture noundef writeonly "air-buffer-no-alias" %2, i32 noundef %3) local_unnamed_addr #0 {
  %5 = zext i32 %3 to i64
  %6 = getelementptr inbounds %struct.R, ptr addrspace(1) %1, i64 %5, i32 0
  %7 = load <3 x float>, ptr addrspace(1) %6, align 16, !tbaa !55, !alias.scope !192, !noalias !195
  %8 = getelementptr inbounds %struct.R, ptr addrspace(1) %1, i64 %5, i32 2
  %9 = load <3 x float>, ptr addrspace(1) %8, align 16, !tbaa !55, !alias.scope !192, !noalias !195
  %10 = getelementptr inbounds %struct.R, ptr addrspace(1) %1, i64 %5, i32 1
  %11 = load float, ptr addrspace(1) %10, align 16, !tbaa !64, !alias.scope !192, !noalias !195
  %12 = getelementptr inbounds %struct.R, ptr addrspace(1) %1, i64 %5, i32 3
  %13 = load float, ptr addrspace(1) %12, align 16, !tbaa !67, !alias.scope !192, !noalias !195
  %14 = tail call ptr addrspace(1) @air.get_null_intersection_function_table() #5
  %15 = tail call { i32, float, i32, i32, ptr addrspace(1), <2 x float>, i1 } @air.intersect.triangle_data(<3 x float> %7, <3 x float> %9, float %11, float %13, ptr addrspace(1) readonly %0, ptr addrspace(1) readonly %14, ptr null, i64 0, i32 0, i32 0, i32 2, i32 0, i32 0, i32 3, i32 -1, i32 -1, i32 0, i1 false) #6
  %16 = extractvalue { i32, float, i32, i32, ptr addrspace(1), <2 x float>, i1 } %15, 0
  %17 = getelementptr inbounds i32, ptr addrspace(1) %2, i64 %5
  store i32 %16, ptr addrspace(1) %17, align 4, !tbaa !92, !alias.scope !198, !noalias !199
  ret void
}

; Function Attrs: mustprogress nounwind willreturn
define void @isect_bbox_default(ptr addrspace(1) %0, ptr addrspace(1) nocapture noundef readonly "air-buffer-no-alias" %1, ptr addrspace(1) nocapture noundef writeonly "air-buffer-no-alias" %2, i32 noundef %3) local_unnamed_addr #0 {
  %5 = zext i32 %3 to i64
  %6 = getelementptr inbounds %struct.R, ptr addrspace(1) %1, i64 %5, i32 0
  %7 = load <3 x float>, ptr addrspace(1) %6, align 16, !tbaa !55, !alias.scope !200, !noalias !203
  %8 = getelementptr inbounds %struct.R, ptr addrspace(1) %1, i64 %5, i32 2
  %9 = load <3 x float>, ptr addrspace(1) %8, align 16, !tbaa !55, !alias.scope !200, !noalias !203
  %10 = getelementptr inbounds %struct.R, ptr addrspace(1) %1, i64 %5, i32 1
  %11 = load float, ptr addrspace(1) %10, align 16, !tbaa !64, !alias.scope !200, !noalias !203
  %12 = getelementptr inbounds %struct.R, ptr addrspace(1) %1, i64 %5, i32 3
  %13 = load float, ptr addrspace(1) %12, align 16, !tbaa !67, !alias.scope !200, !noalias !203
  %14 = tail call ptr addrspace(1) @air.get_null_intersection_function_table() #5
  %15 = tail call { i32, float, i32, i32, ptr addrspace(1) } @air.intersect(<3 x float> %7, <3 x float> %9, float %11, float %13, ptr addrspace(1) readonly %0, ptr addrspace(1) readonly %14, ptr null, i64 0, i32 0, i32 0, i32 0, i32 0, i32 0, i32 3, i32 -1, i32 -1, i32 0, i1 false) #6
  %16 = extractvalue { i32, float, i32, i32, ptr addrspace(1) } %15, 0
  %17 = extractvalue { i32, float, i32, i32, ptr addrspace(1) } %15, 1
  %18 = bitcast float %17 to i32
  %19 = insertelement <2 x i32> undef, i32 %16, i64 0
  %20 = insertelement <2 x i32> %19, i32 %18, i64 1
  %21 = getelementptr inbounds <2 x i32>, ptr addrspace(1) %2, i64 %5
  store <2 x i32> %20, ptr addrspace(1) %21, align 8, !tbaa !55, !alias.scope !206, !noalias !207
  ret void
}

; Function Attrs: nounwind
define void @query_committed(ptr addrspace(1) %0, ptr addrspace(1) nocapture noundef readonly "air-buffer-no-alias" %1, ptr addrspace(1) nocapture noundef writeonly "air-buffer-no-alias" %2, i32 noundef %3) local_unnamed_addr #1 {
  %5 = tail call ptr @air.allocate_intersection_query.triangle_data() #6
  %6 = zext i32 %3 to i64
  %7 = getelementptr inbounds %struct.R, ptr addrspace(1) %1, i64 %6, i32 0
  %8 = load <3 x float>, ptr addrspace(1) %7, align 16, !tbaa !55, !alias.scope !208, !noalias !211
  %9 = getelementptr inbounds %struct.R, ptr addrspace(1) %1, i64 %6, i32 2
  %10 = load <3 x float>, ptr addrspace(1) %9, align 16, !tbaa !55, !alias.scope !208, !noalias !211
  %11 = getelementptr inbounds %struct.R, ptr addrspace(1) %1, i64 %6, i32 1
  %12 = load float, ptr addrspace(1) %11, align 16, !tbaa !64, !alias.scope !208, !noalias !211
  %13 = getelementptr inbounds %struct.R, ptr addrspace(1) %1, i64 %6, i32 3
  %14 = load float, ptr addrspace(1) %13, align 16, !tbaa !67, !alias.scope !208, !noalias !211
  tail call void @air.reset_intersection_query.triangle_data(ptr %5, <3 x float> %8, <3 x float> %10, float %12, float %14, ptr addrspace(1) readonly %0, i32 0, i32 0, i32 0, i32 0, i32 0, i32 3, i32 -1, i32 -1, i32 0, i1 false) #6
  br label %15

15:                                               ; preds = %15, %4
  %16 = tail call i1 @air.next_intersection_query.triangle_data(ptr %5) #6
  br i1 %16, label %15, label %17, !llvm.loop !214

17:                                               ; preds = %15
  %18 = tail call i32 @air.get_committed_intersection_type_intersection_query.triangle_data(ptr nocapture readonly %5) #7
  %19 = insertelement <4 x i32> undef, i32 %18, i64 0
  %20 = tail call fast float @air.get_committed_distance_intersection_query.triangle_data(ptr nocapture readonly %5) #7
  %21 = bitcast float %20 to i32
  %22 = insertelement <4 x i32> %19, i32 %21, i64 1
  %23 = tail call i32 @air.get_committed_primitive_id_intersection_query.triangle_data(ptr nocapture readonly %5) #7
  %24 = insertelement <4 x i32> %22, i32 %23, i64 2
  %25 = tail call i1 @air.is_committed_triangle_front_facing_intersection_query.triangle_data(ptr nocapture readonly %5) #7
  %26 = zext i1 %25 to i32
  %27 = insertelement <4 x i32> %24, i32 %26, i64 3
  %28 = getelementptr inbounds <4 x i32>, ptr addrspace(1) %2, i64 %6
  store <4 x i32> %27, ptr addrspace(1) %28, align 16, !tbaa !55, !alias.scope !216, !noalias !217
  tail call void @air.deallocate_intersection_query.triangle_data(ptr %5) #6
  ret void
}

; Function Attrs: mustprogress nounwind willreturn
declare ptr @air.allocate_intersection_query.triangle_data() local_unnamed_addr #2

; Function Attrs: mustprogress nounwind willreturn
declare void @air.deallocate_intersection_query.triangle_data(ptr) local_unnamed_addr #2

; Function Attrs: nounwind
define void @query_candidate(ptr addrspace(1) %0, ptr addrspace(1) nocapture noundef readonly "air-buffer-no-alias" %1, ptr addrspace(1) nocapture noundef writeonly "air-buffer-no-alias" %2, i32 noundef %3) local_unnamed_addr #1 {
  %5 = tail call ptr @air.allocate_intersection_query.triangle_data() #6
  %6 = zext i32 %3 to i64
  %7 = getelementptr inbounds %struct.R, ptr addrspace(1) %1, i64 %6, i32 0
  %8 = load <3 x float>, ptr addrspace(1) %7, align 16, !tbaa !55, !alias.scope !218, !noalias !221
  %9 = getelementptr inbounds %struct.R, ptr addrspace(1) %1, i64 %6, i32 2
  %10 = load <3 x float>, ptr addrspace(1) %9, align 16, !tbaa !55, !alias.scope !218, !noalias !221
  %11 = getelementptr inbounds %struct.R, ptr addrspace(1) %1, i64 %6, i32 1
  %12 = load float, ptr addrspace(1) %11, align 16, !tbaa !64, !alias.scope !218, !noalias !221
  %13 = getelementptr inbounds %struct.R, ptr addrspace(1) %1, i64 %6, i32 3
  %14 = load float, ptr addrspace(1) %13, align 16, !tbaa !67, !alias.scope !218, !noalias !221
  tail call void @air.reset_intersection_query.triangle_data(ptr %5, <3 x float> %8, <3 x float> %10, float %12, float %14, ptr addrspace(1) readonly %0, i32 0, i32 0, i32 0, i32 0, i32 0, i32 3, i32 -1, i32 -1, i32 0, i1 false) #6
  %15 = tail call i1 @air.next_intersection_query.triangle_data(ptr %5) #6
  br i1 %15, label %16, label %34

16:                                               ; preds = %32, %4
  %17 = phi i32 [ %29, %32 ], [ 0, %4 ]
  %18 = phi i32 [ %28, %32 ], [ 0, %4 ]
  %19 = phi i32 [ %20, %32 ], [ 0, %4 ]
  %20 = add i32 %19, 1
  %21 = tail call i32 @air.get_candidate_intersection_type_intersection_query.triangle_data(ptr nocapture readonly %5) #7
  %22 = icmp eq i32 %21, 1
  br i1 %22, label %23, label %25

23:                                               ; preds = %16
  %24 = add i32 %18, 1
  tail call void @air.commit_triangle_intersection_intersection_query.triangle_data(ptr %5) #6
  br label %27

25:                                               ; preds = %16
  %26 = add i32 %17, 1
  tail call void @air.commit_bounding_box_intersection_intersection_query.triangle_data(ptr %5, float 5.000000e-01) #6
  br label %27

27:                                               ; preds = %25, %23
  %28 = phi i32 [ %24, %23 ], [ %18, %25 ]
  %29 = phi i32 [ %17, %23 ], [ %26, %25 ]
  %30 = icmp ugt i32 %20, 8
  br i1 %30, label %31, label %32

31:                                               ; preds = %27
  tail call void @air.abort_intersection_query.triangle_data(ptr %5) #6
  br label %32

32:                                               ; preds = %31, %27
  %33 = tail call i1 @air.next_intersection_query.triangle_data(ptr %5) #6
  br i1 %33, label %16, label %34, !llvm.loop !224

34:                                               ; preds = %32, %4
  %35 = phi i32 [ 0, %4 ], [ %20, %32 ]
  %36 = phi i32 [ 0, %4 ], [ %28, %32 ]
  %37 = phi i32 [ 0, %4 ], [ %29, %32 ]
  %38 = insertelement <4 x i32> <i32 poison, i32 poison, i32 poison, i32 0>, i32 %35, i64 0
  %39 = insertelement <4 x i32> %38, i32 %36, i64 1
  %40 = insertelement <4 x i32> %39, i32 %37, i64 2
  %41 = getelementptr inbounds <4 x i32>, ptr addrspace(1) %2, i64 %6
  store <4 x i32> %40, ptr addrspace(1) %41, align 16, !tbaa !55, !alias.scope !225, !noalias !226
  tail call void @air.deallocate_intersection_query.triangle_data(ptr %5) #6
  ret void
}

; Function Attrs: nounwind
define void @query_flags(ptr addrspace(1) %0, ptr addrspace(1) nocapture noundef readonly "air-buffer-no-alias" %1, ptr addrspace(1) nocapture noundef writeonly "air-buffer-no-alias" %2, i32 noundef %3) local_unnamed_addr #1 {
  %5 = tail call ptr @air.allocate_intersection_query.triangle_data() #6
  %6 = zext i32 %3 to i64
  %7 = getelementptr inbounds %struct.R, ptr addrspace(1) %1, i64 %6, i32 0
  %8 = load <3 x float>, ptr addrspace(1) %7, align 16, !tbaa !55, !alias.scope !227, !noalias !230
  %9 = getelementptr inbounds %struct.R, ptr addrspace(1) %1, i64 %6, i32 2
  %10 = load <3 x float>, ptr addrspace(1) %9, align 16, !tbaa !55, !alias.scope !227, !noalias !230
  %11 = getelementptr inbounds %struct.R, ptr addrspace(1) %1, i64 %6, i32 1
  %12 = load float, ptr addrspace(1) %11, align 16, !tbaa !64, !alias.scope !227, !noalias !230
  %13 = getelementptr inbounds %struct.R, ptr addrspace(1) %1, i64 %6, i32 3
  %14 = load float, ptr addrspace(1) %13, align 16, !tbaa !67, !alias.scope !227, !noalias !230
  tail call void @air.reset_intersection_query.triangle_data(ptr %5, <3 x float> %8, <3 x float> %10, float %12, float %14, ptr addrspace(1) readonly %0, i32 0, i32 2, i32 0, i32 0, i32 0, i32 3, i32 -1, i32 -1, i32 0, i1 true) #6
  br label %15

15:                                               ; preds = %15, %4
  %16 = tail call i1 @air.next_intersection_query.triangle_data(ptr %5) #6
  br i1 %16, label %15, label %17, !llvm.loop !233

17:                                               ; preds = %15
  %18 = tail call i32 @air.get_committed_intersection_type_intersection_query.triangle_data(ptr nocapture readonly %5) #7
  %19 = getelementptr inbounds i32, ptr addrspace(1) %2, i64 %6
  store i32 %18, ptr addrspace(1) %19, align 4, !tbaa !92, !alias.scope !234, !noalias !235
  tail call void @air.deallocate_intersection_query.triangle_data(ptr %5) #6
  ret void
}

; Function Attrs: nounwind
define void @query_instancing(ptr addrspace(1) %0, ptr addrspace(1) nocapture noundef readonly "air-buffer-no-alias" %1, ptr addrspace(1) nocapture noundef writeonly "air-buffer-no-alias" %2, i32 noundef %3) local_unnamed_addr #1 {
  %5 = tail call ptr @air.allocate_intersection_query.instancing.triangle_data() #6
  %6 = zext i32 %3 to i64
  %7 = getelementptr inbounds %struct.R, ptr addrspace(1) %1, i64 %6, i32 0
  %8 = load <3 x float>, ptr addrspace(1) %7, align 16, !tbaa !55, !alias.scope !236, !noalias !239
  %9 = getelementptr inbounds %struct.R, ptr addrspace(1) %1, i64 %6, i32 2
  %10 = load <3 x float>, ptr addrspace(1) %9, align 16, !tbaa !55, !alias.scope !236, !noalias !239
  %11 = getelementptr inbounds %struct.R, ptr addrspace(1) %1, i64 %6, i32 1
  %12 = load float, ptr addrspace(1) %11, align 16, !tbaa !64, !alias.scope !236, !noalias !239
  %13 = getelementptr inbounds %struct.R, ptr addrspace(1) %1, i64 %6, i32 3
  %14 = load float, ptr addrspace(1) %13, align 16, !tbaa !67, !alias.scope !236, !noalias !239
  %15 = and i32 %3, 255
  tail call void @air.reset_intersection_query.instancing.triangle_data(ptr %5, <3 x float> %8, <3 x float> %10, float %12, float %14, ptr addrspace(1) readonly %0, i32 %15, i32 0, i32 0, i32 0, i32 0, i32 0, i32 3, i32 -1, i32 -1, i32 0, i1 false, i1 false) #6
  br label %16

16:                                               ; preds = %16, %4
  %17 = tail call i1 @air.next_intersection_query.instancing.triangle_data(ptr %5) #6
  br i1 %17, label %16, label %18, !llvm.loop !242

18:                                               ; preds = %16
  %19 = tail call i32 @air.get_committed_instance_id_intersection_query.instancing.triangle_data(ptr nocapture readonly %5) #7
  %20 = insertelement <4 x i32> undef, i32 %19, i64 0
  %21 = tail call i32 @air.get_committed_user_instance_id_intersection_query.instancing.triangle_data(ptr nocapture readonly %5) #7
  %22 = insertelement <4 x i32> %20, i32 %21, i64 1
  %23 = tail call i32 @air.get_committed_geometry_id_intersection_query.instancing.triangle_data(ptr nocapture readonly %5) #7
  %24 = insertelement <4 x i32> %22, i32 %23, i64 2
  %25 = tail call i32 @air.get_committed_primitive_id_intersection_query.instancing.triangle_data(ptr nocapture readonly %5) #7
  %26 = insertelement <4 x i32> %24, i32 %25, i64 3
  %27 = getelementptr inbounds <4 x i32>, ptr addrspace(1) %2, i64 %6
  store <4 x i32> %26, ptr addrspace(1) %27, align 16, !tbaa !55, !alias.scope !243, !noalias !244
  tail call void @air.deallocate_intersection_query.instancing.triangle_data(ptr %5) #6
  ret void
}

; Function Attrs: mustprogress nounwind willreturn
declare ptr @air.allocate_intersection_query.instancing.triangle_data() local_unnamed_addr #2

; Function Attrs: mustprogress nounwind willreturn
declare void @air.deallocate_intersection_query.instancing.triangle_data(ptr) local_unnamed_addr #2

; Function Attrs: mustprogress nofree nounwind willreturn memory(inaccessiblemem: read)
declare ptr addrspace(1) @air.get_null_intersection_function_table() local_unnamed_addr #3

; Function Attrs: mustprogress nounwind willreturn
declare { i32, float, i32, i32, ptr addrspace(1), <2 x float>, i1 } @air.intersect.triangle_data(<3 x float>, <3 x float>, float, float, ptr addrspace(1) readonly, ptr addrspace(1) readonly, ptr, i64, i32, i32, i32, i32, i32, i32, i32, i32, i32, i1) local_unnamed_addr #2

; Function Attrs: mustprogress nounwind willreturn
declare { i32, float, i32, i32, ptr addrspace(1), i32, i32, <2 x float>, i1 } @air.intersect.instancing.triangle_data(<3 x float>, <3 x float>, float, float, ptr addrspace(1) readonly, i32, ptr addrspace(1) readonly, ptr, i64, i32, i32, i32, i32, i32, i32, i32, i32, i32, i1, i1) local_unnamed_addr #2

; Function Attrs: mustprogress nounwind willreturn
declare { i32, float, i32, i32, ptr addrspace(1), i32, i32, <2 x float>, i1, <3 x float>, <3 x float>, <3 x float>, <3 x float>, <3 x float>, <3 x float>, <3 x float>, <3 x float> } @air.intersect.instancing.triangle_data.world_space_data(<3 x float>, <3 x float>, float, float, ptr addrspace(1) readonly, i32, ptr addrspace(1) readonly, ptr, i64, i32, i32, i32, i32, i32, i32, i32, i32, i32, i1, i1) local_unnamed_addr #2

; Function Attrs: mustprogress nounwind willreturn
declare { i32, float, i32, i32, ptr addrspace(1) } @air.intersect(<3 x float>, <3 x float>, float, float, ptr addrspace(1) readonly, ptr addrspace(1) readonly, ptr, i64, i32, i32, i32, i32, i32, i32, i32, i32, i32, i1) local_unnamed_addr #2

; Function Attrs: mustprogress nounwind willreturn
declare void @air.reset_intersection_query.triangle_data(ptr, <3 x float>, <3 x float>, float, float, ptr addrspace(1) readonly, i32, i32, i32, i32, i32, i32, i32, i32, i32, i1) local_unnamed_addr #2

; Function Attrs: mustprogress nounwind willreturn
declare i1 @air.next_intersection_query.triangle_data(ptr) local_unnamed_addr #2

; Function Attrs: mustprogress nofree nounwind willreturn memory(argmem: read)
declare i32 @air.get_committed_intersection_type_intersection_query.triangle_data(ptr nocapture readonly) local_unnamed_addr #4

; Function Attrs: mustprogress nofree nounwind willreturn memory(argmem: read)
declare float @air.get_committed_distance_intersection_query.triangle_data(ptr nocapture readonly) local_unnamed_addr #4

; Function Attrs: mustprogress nofree nounwind willreturn memory(argmem: read)
declare i32 @air.get_committed_primitive_id_intersection_query.triangle_data(ptr nocapture readonly) local_unnamed_addr #4

; Function Attrs: mustprogress nofree nounwind willreturn memory(argmem: read)
declare i1 @air.is_committed_triangle_front_facing_intersection_query.triangle_data(ptr nocapture readonly) local_unnamed_addr #4

; Function Attrs: mustprogress nofree nounwind willreturn memory(argmem: read)
declare i32 @air.get_candidate_intersection_type_intersection_query.triangle_data(ptr nocapture readonly) local_unnamed_addr #4

; Function Attrs: mustprogress nounwind willreturn
declare void @air.commit_triangle_intersection_intersection_query.triangle_data(ptr) local_unnamed_addr #2

; Function Attrs: mustprogress nounwind willreturn
declare void @air.commit_bounding_box_intersection_intersection_query.triangle_data(ptr, float) local_unnamed_addr #2

; Function Attrs: mustprogress nounwind willreturn
declare void @air.abort_intersection_query.triangle_data(ptr) local_unnamed_addr #2

; Function Attrs: mustprogress nounwind willreturn
declare void @air.reset_intersection_query.instancing.triangle_data(ptr, <3 x float>, <3 x float>, float, float, ptr addrspace(1) readonly, i32, i32, i32, i32, i32, i32, i32, i32, i32, i32, i1, i1) local_unnamed_addr #2

; Function Attrs: mustprogress nounwind willreturn
declare i1 @air.next_intersection_query.instancing.triangle_data(ptr) local_unnamed_addr #2

; Function Attrs: mustprogress nofree nounwind willreturn memory(argmem: read)
declare i32 @air.get_committed_instance_id_intersection_query.instancing.triangle_data(ptr nocapture readonly) local_unnamed_addr #4

; Function Attrs: mustprogress nofree nounwind willreturn memory(argmem: read)
declare i32 @air.get_committed_user_instance_id_intersection_query.instancing.triangle_data(ptr nocapture readonly) local_unnamed_addr #4

; Function Attrs: mustprogress nofree nounwind willreturn memory(argmem: read)
declare i32 @air.get_committed_geometry_id_intersection_query.instancing.triangle_data(ptr nocapture readonly) local_unnamed_addr #4

; Function Attrs: mustprogress nofree nounwind willreturn memory(argmem: read)
declare i32 @air.get_committed_primitive_id_intersection_query.instancing.triangle_data(ptr nocapture readonly) local_unnamed_addr #4

attributes #0 = { mustprogress nounwind willreturn "approx-func-fp-math"="true" "frame-pointer"="all" "min-legal-vector-width"="96" "no-builtins" "no-infs-fp-math"="true" "no-nans-fp-math"="true" "no-signed-zeros-fp-math"="true" "no-trapping-math"="true" "stack-protector-buffer-size"="8" "unsafe-fp-math"="true" }
attributes #1 = { nounwind "approx-func-fp-math"="true" "frame-pointer"="all" "min-legal-vector-width"="96" "no-builtins" "no-infs-fp-math"="true" "no-nans-fp-math"="true" "no-signed-zeros-fp-math"="true" "no-trapping-math"="true" "stack-protector-buffer-size"="8" "unsafe-fp-math"="true" }
attributes #2 = { mustprogress nounwind willreturn }
attributes #3 = { mustprogress nofree nounwind willreturn memory(inaccessiblemem: read) }
attributes #4 = { mustprogress nofree nounwind willreturn memory(argmem: read) }
attributes #5 = { nounwind willreturn memory(inaccessiblemem: read) }
attributes #6 = { nounwind willreturn }
attributes #7 = { nounwind willreturn memory(argmem: read) }

!llvm.module.flags = !{!0, !1, !2, !3, !4, !5, !6, !7, !8}
!air.kernel = !{!9, !17, !20, !21, !24, !27, !29, !31, !32, !33, !34, !35, !36, !37, !38, !39, !40, !41, !44, !45, !46, !47}
!air.compile_options = !{!48, !49, !50}
!llvm.ident = !{!51}
!air.version = !{!52}
!air.language_version = !{!53}
!air.source_file_name = !{!54}

!0 = !{i32 2, !"SDK Version", [2 x i32] [i32 26, i32 2]}
!1 = !{i32 1, !"wchar_size", i32 4}
!2 = !{i32 7, !"frame-pointer", i32 2}
!3 = !{i32 7, !"air.max_device_buffers", i32 31}
!4 = !{i32 7, !"air.max_constant_buffers", i32 31}
!5 = !{i32 7, !"air.max_threadgroup_buffers", i32 31}
!6 = !{i32 7, !"air.max_textures", i32 128}
!7 = !{i32 7, !"air.max_read_write_textures", i32 8}
!8 = !{i32 7, !"air.max_samplers", i32 16}
!9 = !{ptr @isect_default, !10, !11}
!10 = !{}
!11 = !{!12, !13, !15, !16}
!12 = !{i32 0, !"air.primitive_acceleration_structure", !"air.location_index", i32 0, i32 1, !"air.read", !"air.arg_type_name", !"acceleration_structure<>", !"air.arg_name", !"as"}
!13 = !{i32 1, !"air.buffer", !"air.location_index", i32 1, i32 1, !"air.read", !"air.address_space", i32 1, !"air.struct_type_info", !14, !"air.arg_type_size", i32 64, !"air.arg_type_align_size", i32 16, !"air.arg_type_name", !"R", !"air.arg_name", !"rays"}
!14 = !{i32 0, i32 16, i32 0, !"float3", !"o", i32 16, i32 4, i32 0, !"float", !"tmin", i32 32, i32 16, i32 0, !"float3", !"d", i32 48, i32 4, i32 0, !"float", !"tmax"}
!15 = !{i32 2, !"air.buffer", !"air.location_index", i32 2, i32 1, !"air.read_write", !"air.address_space", i32 1, !"air.arg_type_size", i32 16, !"air.arg_type_align_size", i32 16, !"air.arg_type_name", !"uint4", !"air.arg_name", !"out"}
!16 = !{i32 3, !"air.thread_position_in_grid", !"air.arg_type_name", !"uint", !"air.arg_name", !"i"}
!17 = !{ptr @isect_bary, !10, !18}
!18 = !{!12, !13, !19, !16}
!19 = !{i32 2, !"air.buffer", !"air.location_index", i32 2, i32 1, !"air.read_write", !"air.address_space", i32 1, !"air.arg_type_size", i32 16, !"air.arg_type_align_size", i32 16, !"air.arg_type_name", !"float4", !"air.arg_name", !"out"}
!20 = !{ptr @isect_geomid, !10, !11}
!21 = !{ptr @isect_frontface, !10, !22}
!22 = !{!12, !13, !23, !16}
!23 = !{i32 2, !"air.buffer", !"air.location_index", i32 2, i32 1, !"air.read_write", !"air.address_space", i32 1, !"air.arg_type_size", i32 4, !"air.arg_type_align_size", i32 4, !"air.arg_type_name", !"uint", !"air.arg_name", !"out"}
!24 = !{ptr @isect_instancing, !10, !25}
!25 = !{!26, !13, !15, !16}
!26 = !{i32 0, !"air.instance_acceleration_structure", !"air.location_index", i32 0, i32 1, !"air.read", !"air.arg_type_name", !"acceleration_structure<instancing>", !"air.arg_name", !"as"}
!27 = !{ptr @isect_instancing_mask, !10, !28}
!28 = !{!26, !13, !23, !16}
!29 = !{ptr @isect_instancing_xform, !10, !30}
!30 = !{!26, !13, !19, !16}
!31 = !{ptr @isect_any, !10, !22}
!32 = !{ptr @isect_cull_back, !10, !22}
!33 = !{ptr @isect_cull_front, !10, !22}
!34 = !{ptr @isect_ccw, !10, !22}
!35 = !{ptr @isect_opaque, !10, !22}
!36 = !{ptr @isect_nonopaque, !10, !22}
!37 = !{ptr @isect_geom_tri, !10, !22}
!38 = !{ptr @isect_geom_bbox, !10, !22}
!39 = !{ptr @isect_cullgeom_tri, !10, !22}
!40 = !{ptr @isect_cullgeom_bbox, !10, !22}
!41 = !{ptr @isect_bbox_default, !10, !42}
!42 = !{!12, !13, !43, !16}
!43 = !{i32 2, !"air.buffer", !"air.location_index", i32 2, i32 1, !"air.read_write", !"air.address_space", i32 1, !"air.arg_type_size", i32 8, !"air.arg_type_align_size", i32 8, !"air.arg_type_name", !"uint2", !"air.arg_name", !"out"}
!44 = !{ptr @query_committed, !10, !11}
!45 = !{ptr @query_candidate, !10, !11}
!46 = !{ptr @query_flags, !10, !22}
!47 = !{ptr @query_instancing, !10, !25}
!48 = !{!"air.compile.denorms_disable"}
!49 = !{!"air.compile.fast_math_enable"}
!50 = !{!"air.compile.framebuffer_fetch_enable"}
!51 = !{!"Apple metal version 32023.864 (metalfe-32023.864)"}
!52 = !{i32 2, i32 7, i32 0}
!53 = !{!"Metal", i32 3, i32 1, i32 0}
!54 = !{!"/Users/ike/xnu-nvg-work/wt-rt/research/nvvm_graphics/air2nvvm/fixtures/rt-src/rt_intersect.metal"}
!55 = !{!56, !56, i64 0}
!56 = !{!"omnipotent char", !57, i64 0}
!57 = !{!"Simple C++ TBAA"}
!58 = !{!59}
!59 = distinct !{!59, !60, !"air-alias-scope-arg(1)"}
!60 = distinct !{!60, !"air-alias-scopes(isect_default)"}
!61 = !{!62, !63}
!62 = distinct !{!62, !60, !"air-alias-scope-arg(0)"}
!63 = distinct !{!63, !60, !"air-alias-scope-arg(2)"}
!64 = !{!65, !66, i64 16}
!65 = !{!"_ZTS1R", !56, i64 0, !66, i64 16, !56, i64 32, !66, i64 48}
!66 = !{!"float", !56, i64 0}
!67 = !{!65, !66, i64 48}
!68 = !{!63}
!69 = !{!62, !59}
!70 = !{!71}
!71 = distinct !{!71, !72, !"air-alias-scope-arg(1)"}
!72 = distinct !{!72, !"air-alias-scopes(isect_bary)"}
!73 = !{!74, !75}
!74 = distinct !{!74, !72, !"air-alias-scope-arg(0)"}
!75 = distinct !{!75, !72, !"air-alias-scope-arg(2)"}
!76 = !{!75}
!77 = !{!74, !71}
!78 = !{!79}
!79 = distinct !{!79, !80, !"air-alias-scope-arg(1)"}
!80 = distinct !{!80, !"air-alias-scopes(isect_geomid)"}
!81 = !{!82, !83}
!82 = distinct !{!82, !80, !"air-alias-scope-arg(0)"}
!83 = distinct !{!83, !80, !"air-alias-scope-arg(2)"}
!84 = !{!83}
!85 = !{!82, !79}
!86 = !{!87}
!87 = distinct !{!87, !88, !"air-alias-scope-arg(1)"}
!88 = distinct !{!88, !"air-alias-scopes(isect_frontface)"}
!89 = !{!90, !91}
!90 = distinct !{!90, !88, !"air-alias-scope-arg(0)"}
!91 = distinct !{!91, !88, !"air-alias-scope-arg(2)"}
!92 = !{!93, !93, i64 0}
!93 = !{!"int", !56, i64 0}
!94 = !{!91}
!95 = !{!90, !87}
!96 = !{!97}
!97 = distinct !{!97, !98, !"air-alias-scope-arg(1)"}
!98 = distinct !{!98, !"air-alias-scopes(isect_instancing)"}
!99 = !{!100, !101}
!100 = distinct !{!100, !98, !"air-alias-scope-arg(0)"}
!101 = distinct !{!101, !98, !"air-alias-scope-arg(2)"}
!102 = !{!101}
!103 = !{!100, !97}
!104 = !{!105}
!105 = distinct !{!105, !106, !"air-alias-scope-arg(1)"}
!106 = distinct !{!106, !"air-alias-scopes(isect_instancing_mask)"}
!107 = !{!108, !109}
!108 = distinct !{!108, !106, !"air-alias-scope-arg(0)"}
!109 = distinct !{!109, !106, !"air-alias-scope-arg(2)"}
!110 = !{!109}
!111 = !{!108, !105}
!112 = !{!113}
!113 = distinct !{!113, !114, !"air-alias-scope-arg(1)"}
!114 = distinct !{!114, !"air-alias-scopes(isect_instancing_xform)"}
!115 = !{!116, !117}
!116 = distinct !{!116, !114, !"air-alias-scope-arg(0)"}
!117 = distinct !{!117, !114, !"air-alias-scope-arg(2)"}
!118 = !{!117}
!119 = !{!116, !113}
!120 = !{!121}
!121 = distinct !{!121, !122, !"air-alias-scope-arg(1)"}
!122 = distinct !{!122, !"air-alias-scopes(isect_any)"}
!123 = !{!124, !125}
!124 = distinct !{!124, !122, !"air-alias-scope-arg(0)"}
!125 = distinct !{!125, !122, !"air-alias-scope-arg(2)"}
!126 = !{!125}
!127 = !{!124, !121}
!128 = !{!129}
!129 = distinct !{!129, !130, !"air-alias-scope-arg(1)"}
!130 = distinct !{!130, !"air-alias-scopes(isect_cull_back)"}
!131 = !{!132, !133}
!132 = distinct !{!132, !130, !"air-alias-scope-arg(0)"}
!133 = distinct !{!133, !130, !"air-alias-scope-arg(2)"}
!134 = !{!133}
!135 = !{!132, !129}
!136 = !{!137}
!137 = distinct !{!137, !138, !"air-alias-scope-arg(1)"}
!138 = distinct !{!138, !"air-alias-scopes(isect_cull_front)"}
!139 = !{!140, !141}
!140 = distinct !{!140, !138, !"air-alias-scope-arg(0)"}
!141 = distinct !{!141, !138, !"air-alias-scope-arg(2)"}
!142 = !{!141}
!143 = !{!140, !137}
!144 = !{!145}
!145 = distinct !{!145, !146, !"air-alias-scope-arg(1)"}
!146 = distinct !{!146, !"air-alias-scopes(isect_ccw)"}
!147 = !{!148, !149}
!148 = distinct !{!148, !146, !"air-alias-scope-arg(0)"}
!149 = distinct !{!149, !146, !"air-alias-scope-arg(2)"}
!150 = !{!149}
!151 = !{!148, !145}
!152 = !{!153}
!153 = distinct !{!153, !154, !"air-alias-scope-arg(1)"}
!154 = distinct !{!154, !"air-alias-scopes(isect_opaque)"}
!155 = !{!156, !157}
!156 = distinct !{!156, !154, !"air-alias-scope-arg(0)"}
!157 = distinct !{!157, !154, !"air-alias-scope-arg(2)"}
!158 = !{!157}
!159 = !{!156, !153}
!160 = !{!161}
!161 = distinct !{!161, !162, !"air-alias-scope-arg(1)"}
!162 = distinct !{!162, !"air-alias-scopes(isect_nonopaque)"}
!163 = !{!164, !165}
!164 = distinct !{!164, !162, !"air-alias-scope-arg(0)"}
!165 = distinct !{!165, !162, !"air-alias-scope-arg(2)"}
!166 = !{!165}
!167 = !{!164, !161}
!168 = !{!169}
!169 = distinct !{!169, !170, !"air-alias-scope-arg(1)"}
!170 = distinct !{!170, !"air-alias-scopes(isect_geom_tri)"}
!171 = !{!172, !173}
!172 = distinct !{!172, !170, !"air-alias-scope-arg(0)"}
!173 = distinct !{!173, !170, !"air-alias-scope-arg(2)"}
!174 = !{!173}
!175 = !{!172, !169}
!176 = !{!177}
!177 = distinct !{!177, !178, !"air-alias-scope-arg(1)"}
!178 = distinct !{!178, !"air-alias-scopes(isect_geom_bbox)"}
!179 = !{!180, !181}
!180 = distinct !{!180, !178, !"air-alias-scope-arg(0)"}
!181 = distinct !{!181, !178, !"air-alias-scope-arg(2)"}
!182 = !{!181}
!183 = !{!180, !177}
!184 = !{!185}
!185 = distinct !{!185, !186, !"air-alias-scope-arg(1)"}
!186 = distinct !{!186, !"air-alias-scopes(isect_cullgeom_tri)"}
!187 = !{!188, !189}
!188 = distinct !{!188, !186, !"air-alias-scope-arg(0)"}
!189 = distinct !{!189, !186, !"air-alias-scope-arg(2)"}
!190 = !{!189}
!191 = !{!188, !185}
!192 = !{!193}
!193 = distinct !{!193, !194, !"air-alias-scope-arg(1)"}
!194 = distinct !{!194, !"air-alias-scopes(isect_cullgeom_bbox)"}
!195 = !{!196, !197}
!196 = distinct !{!196, !194, !"air-alias-scope-arg(0)"}
!197 = distinct !{!197, !194, !"air-alias-scope-arg(2)"}
!198 = !{!197}
!199 = !{!196, !193}
!200 = !{!201}
!201 = distinct !{!201, !202, !"air-alias-scope-arg(1)"}
!202 = distinct !{!202, !"air-alias-scopes(isect_bbox_default)"}
!203 = !{!204, !205}
!204 = distinct !{!204, !202, !"air-alias-scope-arg(0)"}
!205 = distinct !{!205, !202, !"air-alias-scope-arg(2)"}
!206 = !{!205}
!207 = !{!204, !201}
!208 = !{!209}
!209 = distinct !{!209, !210, !"air-alias-scope-arg(1)"}
!210 = distinct !{!210, !"air-alias-scopes(query_committed)"}
!211 = !{!212, !213}
!212 = distinct !{!212, !210, !"air-alias-scope-arg(0)"}
!213 = distinct !{!213, !210, !"air-alias-scope-arg(2)"}
!214 = distinct !{!214, !215}
!215 = !{!"llvm.loop.mustprogress"}
!216 = !{!213}
!217 = !{!212, !209}
!218 = !{!219}
!219 = distinct !{!219, !220, !"air-alias-scope-arg(1)"}
!220 = distinct !{!220, !"air-alias-scopes(query_candidate)"}
!221 = !{!222, !223}
!222 = distinct !{!222, !220, !"air-alias-scope-arg(0)"}
!223 = distinct !{!223, !220, !"air-alias-scope-arg(2)"}
!224 = distinct !{!224, !215}
!225 = !{!223}
!226 = !{!222, !219}
!227 = !{!228}
!228 = distinct !{!228, !229, !"air-alias-scope-arg(1)"}
!229 = distinct !{!229, !"air-alias-scopes(query_flags)"}
!230 = !{!231, !232}
!231 = distinct !{!231, !229, !"air-alias-scope-arg(0)"}
!232 = distinct !{!232, !229, !"air-alias-scope-arg(2)"}
!233 = distinct !{!233, !215}
!234 = !{!232}
!235 = !{!231, !228}
!236 = !{!237}
!237 = distinct !{!237, !238, !"air-alias-scope-arg(1)"}
!238 = distinct !{!238, !"air-alias-scopes(query_instancing)"}
!239 = !{!240, !241}
!240 = distinct !{!240, !238, !"air-alias-scope-arg(0)"}
!241 = distinct !{!241, !238, !"air-alias-scope-arg(2)"}
!242 = distinct !{!242, !215}
!243 = !{!241}
!244 = !{!240, !237}
