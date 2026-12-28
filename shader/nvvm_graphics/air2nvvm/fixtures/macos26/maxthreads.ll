source_filename = "maxthreads.metal"
target datalayout = "e-p:64:64:64-i1:8:8-i8:8:8-i16:16:16-i32:32:32-i64:64:64-f32:32:32-f64:64:64-v16:16:16-v24:32:32-v32:32:32-v48:64:64-v64:64:64-v96:128:128-v128:128:128-v192:256:256-v256:256:256-v512:512:512-v1024:1024:1024-n8:16:32"
target triple = "air64_v28-apple-macosx26.0.0"

@_ZL10multiplier = internal unnamed_addr addrspace(2) global i32 undef, align 4
@_Z10multiplier.MTL_FC_INIT_0_j = linkonce_odr hidden local_unnamed_addr addrspace(2) externally_initialized constant i32 undef, section "air.fc_initializer", align 4
@_ZL10use_offset = internal unnamed_addr addrspace(2) global i8 undef, align 1
@_Z10use_offset.MTL_FC_INIT_1_b = linkonce_odr hidden local_unnamed_addr addrspace(2) externally_initialized constant i8 undef, section "air.fc_initializer", align 1
@_ZZ10maxthreadsPU9MTLdevicejPU14MTLthreadgroupjjjE3own = internal unnamed_addr addrspace(3) global [64 x i32] undef, align 4
@llvm.global_ctors = appending global [1 x { i32, ptr, ptr }] [{ i32, ptr, ptr } { i32 65535, ptr @_GLOBAL__sub_I_maxthreads.metal, ptr null }]

; Function Attrs: convergent mustprogress nounwind willreturn
define void @maxthreads(ptr addrspace(1) nocapture noundef writeonly "air-buffer-no-alias" %0, ptr addrspace(3) nocapture noundef "air-buffer-no-alias" %1, i32 noundef %2, i32 noundef %3) local_unnamed_addr #0 {
  %5 = load i32, ptr addrspace(2) @_ZL10multiplier, align 4, !tbaa !26
  %6 = mul i32 %5, %3
  %7 = zext i32 %2 to i64
  %8 = getelementptr inbounds [64 x i32], ptr addrspace(3) @_ZZ10maxthreadsPU9MTLdevicejPU14MTLthreadgroupjjjE3own, i64 0, i64 %7
  store i32 %6, ptr addrspace(3) %8, align 4, !tbaa !26
  %9 = load i8, ptr addrspace(2) @_ZL10use_offset, align 1, !tbaa !30, !range !32
  %10 = zext i8 %9 to i32
  %11 = getelementptr inbounds i32, ptr addrspace(3) %1, i64 %7
  store i32 %10, ptr addrspace(3) %11, align 4, !tbaa !26, !alias.scope !33, !noalias !36
  tail call void @air.wg.barrier(i32 2, i32 1) #3
  %12 = sub i32 63, %2
  %13 = zext i32 %12 to i64
  %14 = getelementptr inbounds [64 x i32], ptr addrspace(3) @_ZZ10maxthreadsPU9MTLdevicejPU14MTLthreadgroupjjjE3own, i64 0, i64 %13
  %15 = load i32, ptr addrspace(3) %14, align 4, !tbaa !26
  %16 = load i32, ptr addrspace(3) %11, align 4, !tbaa !26, !alias.scope !33, !noalias !36
  %17 = add i32 %16, %15
  %18 = zext i32 %3 to i64
  %19 = getelementptr inbounds i32, ptr addrspace(1) %0, i64 %18
  store i32 %17, ptr addrspace(1) %19, align 4, !tbaa !26, !alias.scope !36, !noalias !33
  ret void
}

; Function Attrs: convergent mustprogress nounwind willreturn
declare void @air.wg.barrier(i32, i32) local_unnamed_addr #1

; Function Attrs: mustprogress nofree norecurse nosync nounwind willreturn memory(write)
define internal void @_GLOBAL__sub_I_maxthreads.metal() #2 section "air.static_init" {
  %1 = load i32, ptr addrspace(2) @_Z10multiplier.MTL_FC_INIT_0_j, align 4, !tbaa !26
  store i32 %1, ptr addrspace(2) @_ZL10multiplier, align 4, !tbaa !26
  %2 = load i8, ptr addrspace(2) @_Z10use_offset.MTL_FC_INIT_1_b, align 1, !tbaa !30, !range !32
  store i8 %2, ptr addrspace(2) @_ZL10use_offset, align 1, !tbaa !30
  ret void
}

attributes #0 = { convergent mustprogress nounwind willreturn "approx-func-fp-math"="true" "frame-pointer"="all" "max-work-group-size"="64" "min-legal-vector-width"="0" "no-builtins" "no-infs-fp-math"="true" "no-nans-fp-math"="true" "no-signed-zeros-fp-math"="true" "no-trapping-math"="true" "stack-protector-buffer-size"="8" "unsafe-fp-math"="true" }
attributes #1 = { convergent mustprogress nounwind willreturn }
attributes #2 = { mustprogress nofree norecurse nosync nounwind willreturn memory(write) "approx-func-fp-math"="true" "frame-pointer"="all" "min-legal-vector-width"="0" "no-builtins" "no-infs-fp-math"="true" "no-nans-fp-math"="true" "no-signed-zeros-fp-math"="true" "no-trapping-math"="true" "stack-protector-buffer-size"="8" "unsafe-fp-math"="true" }
attributes #3 = { convergent nounwind willreturn }

!llvm.module.flags = !{!0, !1, !2, !3, !4, !5, !6, !7, !8}
!air.kernel = !{!9}
!air.compile_options = !{!17, !18, !19}
!air.function_constants = !{!20, !21}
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
!9 = !{ptr @maxthreads, !10, !11, !16}
!10 = !{}
!11 = !{!12, !13, !14, !15}
!12 = !{i32 0, !"air.buffer", !"air.location_index", i32 0, i32 1, !"air.read_write", !"air.address_space", i32 1, !"air.arg_type_size", i32 4, !"air.arg_type_align_size", i32 4, !"air.arg_type_name", !"uint", !"air.arg_name", !"out"}
!13 = !{i32 1, !"air.buffer", !"air.location_index", i32 0, i32 1, !"air.read_write", !"air.address_space", i32 3, !"air.arg_type_size", i32 4, !"air.arg_type_align_size", i32 4, !"air.arg_type_name", !"uint", !"air.arg_name", !"dyn"}
!14 = !{i32 2, !"air.thread_position_in_threadgroup", !"air.arg_type_name", !"uint", !"air.arg_name", !"tid"}
!15 = !{i32 3, !"air.thread_position_in_grid", !"air.arg_type_name", !"uint", !"air.arg_name", !"gid"}
!16 = !{!"air.max_work_group_size", i32 64}
!17 = !{!"air.compile.denorms_disable"}
!18 = !{!"air.compile.fast_math_enable"}
!19 = !{!"air.compile.framebuffer_fetch_enable"}
!20 = !{ptr addrspace(2) @_Z10multiplier.MTL_FC_INIT_0_j, !"uint", !"multiplier", i32 0}
!21 = !{ptr addrspace(2) @_Z10use_offset.MTL_FC_INIT_1_b, !"bool", !"use_offset", i32 1}
!22 = !{!"Apple metal version 32023.864 (metalfe-32023.864)"}
!23 = !{i32 2, i32 8, i32 0}
!24 = !{!"Metal", i32 3, i32 2, i32 0}
!25 = !{!"maxthreads.metal"}
!26 = !{!27, !27, i64 0}
!27 = !{!"int", !28, i64 0}
!28 = !{!"omnipotent char", !29, i64 0}
!29 = !{!"Simple C++ TBAA"}
!30 = !{!31, !31, i64 0}
!31 = !{!"bool", !28, i64 0}
!32 = !{i8 0, i8 2}
!33 = !{!34}
!34 = distinct !{!34, !35, !"air-alias-scope-arg(1)"}
!35 = distinct !{!35, !"air-alias-scopes(maxthreads)"}
!36 = !{!37}
!37 = distinct !{!37, !35, !"air-alias-scope-arg(0)"}
