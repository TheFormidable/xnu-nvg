; ModuleID = 'src/metaltest/visible.metal'
source_filename = "src/metaltest/visible.metal"
target datalayout = "e-p:64:64:64-i1:8:8-i8:8:8-i16:16:16-i32:32:32-i64:64:64-f32:32:32-f64:64:64-v16:16:16-v24:32:32-v32:32:32-v48:64:64-v64:64:64-v96:128:128-v128:128:128-v192:256:256-v256:256:256-v512:512:512-v1024:1024:1024-n8:16:32"
target triple = "air64_v28-apple-macosx26.0.0"

%struct._visible_function_table_t = type opaque

; Function Attrs: mustprogress nofree norecurse nosync nounwind readnone willreturn
define float @visDouble(float noundef %0) local_unnamed_addr #0 {
  %2 = fmul float %0, 2.000000e+00
  ret float %2
}

; Function Attrs: mustprogress nofree nosync nounwind readnone willreturn
define float @visSquarePlusOne(float noundef %0) local_unnamed_addr #1 {
  %2 = tail call float @llvm.fmuladd.f32(float %0, float %0, float 1.000000e+00)
  ret float %2
}

; Function Attrs: mustprogress nocallback nofree nosync nounwind readnone speculatable willreturn
declare float @llvm.fmuladd.f32(float, float, float) #2

; Function Attrs: convergent mustprogress nounwind
define void @visibleCaller(float addrspace(1)* nocapture noundef readonly "air-buffer-no-alias" %0, float addrspace(1)* nocapture noundef writeonly "air-buffer-no-alias" %1, %struct._visible_function_table_t addrspace(1)* nocapture readonly %2, i32 noundef %3) local_unnamed_addr #3 {
  %5 = and i32 %3, 1
  %6 = tail call i8* @air.get_function_pointer_visible_function_table(%struct._visible_function_table_t addrspace(1)* nocapture readonly %2, i32 %5) #5, !alias.scope !29, !noalias !32
  %7 = bitcast i8* %6 to float (float)*
  %8 = zext i32 %3 to i64
  %9 = getelementptr inbounds float, float addrspace(1)* %0, i64 %8
  %10 = load float, float addrspace(1)* %9, align 4, !tbaa !35, !alias.scope !39, !noalias !40
  %11 = tail call float %7(float noundef %10) #6
  %12 = getelementptr inbounds float, float addrspace(1)* %1, i64 %8
  store float %11, float addrspace(1)* %12, align 4, !tbaa !35, !alias.scope !41, !noalias !42
  ret void
}

; Function Attrs: argmemonly mustprogress nofree nounwind readonly willreturn
declare i8* @air.get_function_pointer_visible_function_table(%struct._visible_function_table_t addrspace(1)* nocapture readonly, i32) local_unnamed_addr #4

attributes #0 = { mustprogress nofree norecurse nosync nounwind readnone willreturn "frame-pointer"="all" "min-legal-vector-width"="0" "no-builtins" "no-trapping-math"="true" "stack-protector-buffer-size"="8" }
attributes #1 = { mustprogress nofree nosync nounwind readnone willreturn "frame-pointer"="all" "min-legal-vector-width"="0" "no-builtins" "no-trapping-math"="true" "stack-protector-buffer-size"="8" }
attributes #2 = { mustprogress nocallback nofree nosync nounwind readnone speculatable willreturn }
attributes #3 = { convergent mustprogress nounwind "frame-pointer"="all" "min-legal-vector-width"="0" "no-builtins" "no-trapping-math"="true" "stack-protector-buffer-size"="8" }
attributes #4 = { argmemonly mustprogress nofree nounwind readonly willreturn }
attributes #5 = { argmemonly nounwind readonly willreturn }
attributes #6 = { convergent nobuiltin nounwind "no-builtins" }

!llvm.module.flags = !{!0, !1, !2, !3, !4, !5, !6, !7, !8}
!air.visible = !{!9, !14}
!air.kernel = !{!15}
!air.compile_options = !{!22, !23, !24}
!llvm.ident = !{!25}
!air.version = !{!26}
!air.language_version = !{!27}
!air.source_file_name = !{!28}

!0 = !{i32 2, !"SDK Version", [2 x i32] [i32 26, i32 5]}
!1 = !{i32 1, !"wchar_size", i32 4}
!2 = !{i32 7, !"frame-pointer", i32 2}
!3 = !{i32 7, !"air.max_device_buffers", i32 31}
!4 = !{i32 7, !"air.max_constant_buffers", i32 31}
!5 = !{i32 7, !"air.max_threadgroup_buffers", i32 31}
!6 = !{i32 7, !"air.max_textures", i32 128}
!7 = !{i32 7, !"air.max_read_write_textures", i32 8}
!8 = !{i32 7, !"air.max_samplers", i32 16}
!9 = !{float (float)* @visDouble, !10, !12}
!10 = !{!11}
!11 = !{!"air.visible_output", !"air.arg_type_name", !"float"}
!12 = !{!13}
!13 = !{i32 0, !"air.visible_input", !"air.arg_type_name", !"float", !"air.arg_name", !"x"}
!14 = !{float (float)* @visSquarePlusOne, !10, !12}
!15 = !{void (float addrspace(1)*, float addrspace(1)*, %struct._visible_function_table_t addrspace(1)*, i32)* @visibleCaller, !16, !17}
!16 = !{}
!17 = !{!18, !19, !20, !21}
!18 = !{i32 0, !"air.buffer", !"air.location_index", i32 0, i32 1, !"air.read", !"air.address_space", i32 1, !"air.arg_type_size", i32 4, !"air.arg_type_align_size", i32 4, !"air.arg_type_name", !"float", !"air.arg_name", !"in"}
!19 = !{i32 1, !"air.buffer", !"air.location_index", i32 1, i32 1, !"air.read_write", !"air.address_space", i32 1, !"air.arg_type_size", i32 4, !"air.arg_type_align_size", i32 4, !"air.arg_type_name", !"float", !"air.arg_name", !"out"}
!20 = !{i32 2, !"air.visible_function_table", !"air.location_index", i32 2, i32 1, !"air.read", !"air.arg_type_name", !"visible_function_table", !"air.arg_name", !"table"}
!21 = !{i32 3, !"air.thread_position_in_grid", !"air.arg_type_name", !"uint", !"air.arg_name", !"i"}
!22 = !{!"air.compile.denorms_disable"}
!23 = !{!"air.compile.fast_math_disable"}
!24 = !{!"air.compile.framebuffer_fetch_enable"}
!25 = !{!"Apple metal version 32023.883 (metalfe-32023.883)"}
!26 = !{i32 2, i32 8, i32 0}
!27 = !{!"Metal", i32 3, i32 2, i32 0}
!28 = !{!"/Users/ike/Downloads/air-corpus-r3/src/metaltest/visible.metal"}
!29 = !{!30}
!30 = distinct !{!30, !31, !"air-alias-scope-arg(2)"}
!31 = distinct !{!31, !"air-alias-scopes(visibleCaller)"}
!32 = !{!33, !34}
!33 = distinct !{!33, !31, !"air-alias-scope-arg(0)"}
!34 = distinct !{!34, !31, !"air-alias-scope-arg(1)"}
!35 = !{!36, !36, i64 0}
!36 = !{!"float", !37, i64 0}
!37 = !{!"omnipotent char", !38, i64 0}
!38 = !{!"Simple C++ TBAA"}
!39 = !{!33}
!40 = !{!34, !30}
!41 = !{!34}
!42 = !{!33, !30}
