; ModuleID = 'src/metaltest/ray.metal'
source_filename = "src/metaltest/ray.metal"
target datalayout = "e-p:64:64:64-i1:8:8-i8:8:8-i16:16:16-i32:32:32-i64:64:64-f32:32:32-f64:64:64-v16:16:16-v24:32:32-v32:32:32-v48:64:64-v64:64:64-v96:128:128-v128:128:128-v192:256:256-v256:256:256-v512:512:512-v1024:1024:1024-n8:16:32"
target triple = "air64_v28-apple-macosx26.0.0"

%struct._primitive_acceleration_structure_t = type opaque
%struct._intersection_function_table_t = type opaque

; Function Attrs: mustprogress nounwind willreturn
define void @rayOracle(%struct._primitive_acceleration_structure_t addrspace(1)* %0, i32 addrspace(1)* nocapture noundef writeonly "air-buffer-no-alias" %1, i32 noundef %2) local_unnamed_addr #0 {
  %4 = and i32 %2, 1
  %5 = icmp eq i32 %4, 0
  %6 = select i1 %5, float 0.000000e+00, float 3.000000e+00
  %7 = insertelement <3 x float> <float poison, float 0.000000e+00, float 1.000000e+00>, float %6, i64 0
  %8 = tail call %struct._intersection_function_table_t addrspace(1)* @air.get_null_intersection_function_table() #4
  %9 = tail call { i32, float, i32, i32, i8 addrspace(1)*, <2 x float>, i1 } @air.intersect.triangle_data(<3 x float> %7, <3 x float> <float 0.000000e+00, float 0.000000e+00, float -1.000000e+00>, float 0x3F50624DE0000000, float 1.000000e+01, %struct._primitive_acceleration_structure_t addrspace(1)* readonly %0, %struct._intersection_function_table_t addrspace(1)* readonly %8, i8* null, i64 0, i32 0, i32 0, i32 0, i32 0, i32 0, i32 1, i32 -1, i32 -1, i32 0, i1 false) #5
  %10 = extractvalue { i32, float, i32, i32, i8 addrspace(1)*, <2 x float>, i1 } %9, 0
  %11 = icmp eq i32 %10, 1
  br i1 %11, label %12, label %18

12:                                               ; preds = %3
  %13 = extractvalue { i32, float, i32, i32, i8 addrspace(1)*, <2 x float>, i1 } %9, 1
  %14 = fadd float %13, -1.000000e+00
  %15 = tail call float @air.fabs.f32(float %14) #6
  %16 = fcmp olt float %15, 0x3F50624DE0000000
  %17 = zext i1 %16 to i32
  br label %18

18:                                               ; preds = %12, %3
  %19 = phi i32 [ 0, %3 ], [ %17, %12 ]
  %20 = zext i32 %2 to i64
  %21 = getelementptr inbounds i32, i32 addrspace(1)* %1, i64 %20
  store i32 %19, i32 addrspace(1)* %21, align 4, !tbaa !22, !alias.scope !26, !noalias !29
  ret void
}

; Function Attrs: mustprogress nofree nosync nounwind readnone willreturn
declare float @air.fabs.f32(float) local_unnamed_addr #1

; Function Attrs: inaccessiblememonly mustprogress nofree nounwind readonly willreturn
declare %struct._intersection_function_table_t addrspace(1)* @air.get_null_intersection_function_table() local_unnamed_addr #2

; Function Attrs: mustprogress nounwind willreturn
declare { i32, float, i32, i32, i8 addrspace(1)*, <2 x float>, i1 } @air.intersect.triangle_data(<3 x float>, <3 x float>, float, float, %struct._primitive_acceleration_structure_t addrspace(1)* readonly, %struct._intersection_function_table_t addrspace(1)* readonly, i8*, i64, i32, i32, i32, i32, i32, i32, i32, i32, i32, i1) local_unnamed_addr #3

attributes #0 = { mustprogress nounwind willreturn "frame-pointer"="all" "min-legal-vector-width"="96" "no-builtins" "no-trapping-math"="true" "stack-protector-buffer-size"="8" }
attributes #1 = { mustprogress nofree nosync nounwind readnone willreturn }
attributes #2 = { inaccessiblememonly mustprogress nofree nounwind readonly willreturn }
attributes #3 = { mustprogress nounwind willreturn }
attributes #4 = { inaccessiblememonly nounwind readonly willreturn }
attributes #5 = { nounwind willreturn }
attributes #6 = { nounwind readnone willreturn }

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
!9 = !{void (%struct._primitive_acceleration_structure_t addrspace(1)*, i32 addrspace(1)*, i32)* @rayOracle, !10, !11}
!10 = !{}
!11 = !{!12, !13, !14}
!12 = !{i32 0, !"air.primitive_acceleration_structure", !"air.location_index", i32 0, i32 1, !"air.read", !"air.arg_type_name", !"acceleration_structure<>", !"air.arg_name", !"accel"}
!13 = !{i32 1, !"air.buffer", !"air.location_index", i32 1, i32 1, !"air.read_write", !"air.address_space", i32 1, !"air.arg_type_size", i32 4, !"air.arg_type_align_size", i32 4, !"air.arg_type_name", !"uint", !"air.arg_name", !"out"}
!14 = !{i32 2, !"air.thread_position_in_grid", !"air.arg_type_name", !"uint", !"air.arg_name", !"i"}
!15 = !{!"air.compile.denorms_disable"}
!16 = !{!"air.compile.fast_math_disable"}
!17 = !{!"air.compile.framebuffer_fetch_enable"}
!18 = !{!"Apple metal version 32023.883 (metalfe-32023.883)"}
!19 = !{i32 2, i32 8, i32 0}
!20 = !{!"Metal", i32 3, i32 2, i32 0}
!21 = !{!"/Users/ike/Downloads/air-corpus-r3/src/metaltest/ray.metal"}
!22 = !{!23, !23, i64 0}
!23 = !{!"int", !24, i64 0}
!24 = !{!"omnipotent char", !25, i64 0}
!25 = !{!"Simple C++ TBAA"}
!26 = !{!27}
!27 = distinct !{!27, !28, !"air-alias-scope-arg(1)"}
!28 = distinct !{!28, !"air-alias-scopes(rayOracle)"}
!29 = !{!30}
!30 = distinct !{!30, !28, !"air-alias-scope-arg(0)"}
