; ModuleID = 'src/metaltest/simd2.metal'
source_filename = "src/metaltest/simd2.metal"
target datalayout = "e-p:64:64:64-i1:8:8-i8:8:8-i16:16:16-i32:32:32-i64:64:64-f32:32:32-f64:64:64-v16:16:16-v24:32:32-v32:32:32-v48:64:64-v64:64:64-v96:128:128-v128:128:128-v192:256:256-v256:256:256-v512:512:512-v1024:1024:1024-n8:16:32"
target triple = "air64_v28-apple-macosx26.0.0"

; Function Attrs: convergent mustprogress nounwind willreturn
define void @simdOps(i32 addrspace(1)* nocapture noundef writeonly "air-buffer-no-alias" %0, i32 noundef %1, i32 noundef %2) local_unnamed_addr #0 {
  %4 = mul i32 %1, 3
  %5 = add i32 %4, 1
  %6 = shl i32 %2, 4
  %7 = zext i32 %6 to i64
  %8 = getelementptr inbounds i32, i32 addrspace(1)* %0, i64 %7
  %9 = tail call i32 @air.simd_prefix_exclusive_sum.u.i32(i32 %5) #2
  store i32 %9, i32 addrspace(1)* %8, align 4, !tbaa !22, !alias.scope !26
  %10 = tail call i32 @air.simd_prefix_inclusive_sum.u.i32(i32 %5) #2
  %11 = getelementptr inbounds i32, i32 addrspace(1)* %8, i64 1
  store i32 %10, i32 addrspace(1)* %11, align 4, !tbaa !22, !alias.scope !26
  %12 = tail call i32 @air.simd_shuffle_xor.u.i32(i32 %5, i16 5) #2
  %13 = getelementptr inbounds i32, i32 addrspace(1)* %8, i64 2
  store i32 %12, i32 addrspace(1)* %13, align 4, !tbaa !22, !alias.scope !26
  %14 = tail call i32 @air.simd_shuffle_down.u.i32(i32 %5, i16 3) #2
  %15 = getelementptr inbounds i32, i32 addrspace(1)* %8, i64 3
  store i32 %14, i32 addrspace(1)* %15, align 4, !tbaa !22, !alias.scope !26
  %16 = tail call i32 @air.simd_shuffle_up.u.i32(i32 %5, i16 2) #2
  %17 = getelementptr inbounds i32, i32 addrspace(1)* %8, i64 4
  store i32 %16, i32 addrspace(1)* %17, align 4, !tbaa !22, !alias.scope !26
  %18 = tail call i32 @air.simd_broadcast.u.i32(i32 %5, i16 7) #2
  %19 = getelementptr inbounds i32, i32 addrspace(1)* %8, i64 5
  store i32 %18, i32 addrspace(1)* %19, align 4, !tbaa !22, !alias.scope !26
  %20 = tail call i32 @air.simd_max.u.i32(i32 %5) #2
  %21 = getelementptr inbounds i32, i32 addrspace(1)* %8, i64 6
  store i32 %20, i32 addrspace(1)* %21, align 4, !tbaa !22, !alias.scope !26
  %22 = xor i32 %5, 85
  %23 = tail call i32 @air.simd_min.u.i32(i32 %22) #2
  %24 = getelementptr inbounds i32, i32 addrspace(1)* %8, i64 7
  store i32 %23, i32 addrspace(1)* %24, align 4, !tbaa !22, !alias.scope !26
  %25 = or i32 %5, -268435456
  %26 = tail call i32 @air.simd_and.u.i32(i32 %25) #2
  %27 = getelementptr inbounds i32, i32 addrspace(1)* %8, i64 8
  store i32 %26, i32 addrspace(1)* %27, align 4, !tbaa !22, !alias.scope !26
  %28 = and i32 %1, 31
  %29 = shl nuw i32 1, %28
  %30 = tail call i32 @air.simd_or.u.i32(i32 %29) #2
  %31 = getelementptr inbounds i32, i32 addrspace(1)* %8, i64 9
  store i32 %30, i32 addrspace(1)* %31, align 4, !tbaa !22, !alias.scope !26
  %32 = tail call i32 @air.simd_xor.u.i32(i32 %5) #2
  %33 = getelementptr inbounds i32, i32 addrspace(1)* %8, i64 10
  store i32 %32, i32 addrspace(1)* %33, align 4, !tbaa !22, !alias.scope !26
  %34 = urem i32 %1, 3
  %35 = icmp eq i32 %34, 0
  %36 = tail call i64 @air.simd_ballot.i64(i1 %35) #2
  %37 = trunc i64 %36 to i32
  %38 = getelementptr inbounds i32, i32 addrspace(1)* %8, i64 11
  store i32 %37, i32 addrspace(1)* %38, align 4, !tbaa !22, !alias.scope !26
  %39 = lshr i64 %36, 32
  %40 = trunc i64 %39 to i32
  %41 = getelementptr inbounds i32, i32 addrspace(1)* %8, i64 12
  store i32 %40, i32 addrspace(1)* %41, align 4, !tbaa !22, !alias.scope !26
  %42 = icmp ne i32 %5, 0
  %43 = tail call i1 @air.simd_all(i1 %42) #2
  %44 = zext i1 %43 to i32
  %45 = icmp eq i32 %1, 5
  %46 = tail call i1 @air.simd_any(i1 %45) #2
  %47 = select i1 %46, i32 2, i32 0
  %48 = or i32 %47, %44
  %49 = icmp ult i32 %1, 4
  %50 = tail call i1 @air.simd_all(i1 %49) #2
  %51 = select i1 %50, i32 4, i32 0
  %52 = or i32 %48, %51
  %53 = getelementptr inbounds i32, i32 addrspace(1)* %8, i64 13
  store i32 %52, i32 addrspace(1)* %53, align 4, !tbaa !22, !alias.scope !26
  %54 = tail call i32 @air.quad_sum.u.i32(i32 %5) #2
  %55 = getelementptr inbounds i32, i32 addrspace(1)* %8, i64 14
  store i32 %54, i32 addrspace(1)* %55, align 4, !tbaa !22, !alias.scope !26
  %56 = tail call i32 @air.quad_shuffle.u.i32(i32 %5, i16 2) #2
  %57 = getelementptr inbounds i32, i32 addrspace(1)* %8, i64 15
  store i32 %56, i32 addrspace(1)* %57, align 4, !tbaa !22, !alias.scope !26
  ret void
}

; Function Attrs: convergent mustprogress nounwind willreturn
declare i64 @air.simd_ballot.i64(i1) local_unnamed_addr #1

; Function Attrs: convergent mustprogress nounwind willreturn
declare i1 @air.simd_all(i1) local_unnamed_addr #1

; Function Attrs: convergent mustprogress nounwind willreturn
declare i1 @air.simd_any(i1) local_unnamed_addr #1

; Function Attrs: convergent mustprogress nounwind willreturn
declare i32 @air.simd_prefix_exclusive_sum.u.i32(i32) local_unnamed_addr #1

; Function Attrs: convergent mustprogress nounwind willreturn
declare i32 @air.simd_prefix_inclusive_sum.u.i32(i32) local_unnamed_addr #1

; Function Attrs: convergent mustprogress nounwind willreturn
declare i32 @air.simd_shuffle_xor.u.i32(i32, i16) local_unnamed_addr #1

; Function Attrs: convergent mustprogress nounwind willreturn
declare i32 @air.simd_shuffle_down.u.i32(i32, i16) local_unnamed_addr #1

; Function Attrs: convergent mustprogress nounwind willreturn
declare i32 @air.simd_shuffle_up.u.i32(i32, i16) local_unnamed_addr #1

; Function Attrs: convergent mustprogress nounwind willreturn
declare i32 @air.simd_broadcast.u.i32(i32, i16) local_unnamed_addr #1

; Function Attrs: convergent mustprogress nounwind willreturn
declare i32 @air.simd_max.u.i32(i32) local_unnamed_addr #1

; Function Attrs: convergent mustprogress nounwind willreturn
declare i32 @air.simd_min.u.i32(i32) local_unnamed_addr #1

; Function Attrs: convergent mustprogress nounwind willreturn
declare i32 @air.simd_and.u.i32(i32) local_unnamed_addr #1

; Function Attrs: convergent mustprogress nounwind willreturn
declare i32 @air.simd_or.u.i32(i32) local_unnamed_addr #1

; Function Attrs: convergent mustprogress nounwind willreturn
declare i32 @air.simd_xor.u.i32(i32) local_unnamed_addr #1

; Function Attrs: convergent mustprogress nounwind willreturn
declare i32 @air.quad_sum.u.i32(i32) local_unnamed_addr #1

; Function Attrs: convergent mustprogress nounwind willreturn
declare i32 @air.quad_shuffle.u.i32(i32, i16) local_unnamed_addr #1

attributes #0 = { convergent mustprogress nounwind willreturn "frame-pointer"="all" "min-legal-vector-width"="0" "no-builtins" "no-trapping-math"="true" "stack-protector-buffer-size"="8" }
attributes #1 = { convergent mustprogress nounwind willreturn }
attributes #2 = { convergent nounwind willreturn }

!llvm.module.flags = !{!0, !1, !2, !3, !4, !5, !6, !7, !8}
!air.kernel = !{!9}
!air.compile_options = !{!15, !16, !17}
!llvm.ident = !{!18}
!air.version = !{!19}
!air.language_version = !{!20}
!air.source_file_name = !{!21}

!0 = !{i32 2, !"SDK Version", [2 x i32] [i32 26, i32 5]}
!1 = !{i32 1, !"wchar_size", i32 4}
!2 = !{i32 7, !"frame-pointer", i32 2}
!3 = !{i32 7, !"air.max_device_buffers", i32 31}
!4 = !{i32 7, !"air.max_constant_buffers", i32 31}
!5 = !{i32 7, !"air.max_threadgroup_buffers", i32 31}
!6 = !{i32 7, !"air.max_textures", i32 128}
!7 = !{i32 7, !"air.max_read_write_textures", i32 8}
!8 = !{i32 7, !"air.max_samplers", i32 16}
!9 = !{void (i32 addrspace(1)*, i32, i32)* @simdOps, !10, !11}
!10 = !{}
!11 = !{!12, !13, !14}
!12 = !{i32 0, !"air.buffer", !"air.location_index", i32 0, i32 1, !"air.read_write", !"air.address_space", i32 1, !"air.arg_type_size", i32 4, !"air.arg_type_align_size", i32 4, !"air.arg_type_name", !"uint", !"air.arg_name", !"out"}
!13 = !{i32 1, !"air.thread_index_in_simdgroup", !"air.arg_type_name", !"uint", !"air.arg_name", !"lane"}
!14 = !{i32 2, !"air.thread_position_in_grid", !"air.arg_type_name", !"uint", !"air.arg_name", !"i"}
!15 = !{!"air.compile.denorms_disable"}
!16 = !{!"air.compile.fast_math_disable"}
!17 = !{!"air.compile.framebuffer_fetch_enable"}
!18 = !{!"Apple metal version 32023.883 (metalfe-32023.883)"}
!19 = !{i32 2, i32 8, i32 0}
!20 = !{!"Metal", i32 3, i32 2, i32 0}
!21 = !{!"/Users/ike/Downloads/air-corpus-r3/src/metaltest/simd2.metal"}
!22 = !{!23, !23, i64 0}
!23 = !{!"int", !24, i64 0}
!24 = !{!"omnipotent char", !25, i64 0}
!25 = !{!"Simple C++ TBAA"}
!26 = !{!27}
!27 = distinct !{!27, !28, !"air-alias-scope-arg(0)"}
!28 = distinct !{!28, !"air-alias-scopes(simdOps)"}
