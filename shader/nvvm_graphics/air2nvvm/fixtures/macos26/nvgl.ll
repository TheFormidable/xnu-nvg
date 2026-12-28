source_filename = "nvgl.metal"
target datalayout = "e-p:64:64:64-i1:8:8-i8:8:8-i16:16:16-i32:32:32-i64:64:64-f32:32:32-f64:64:64-v16:16:16-v24:32:32-v32:32:32-v48:64:64-v64:64:64-v96:128:128-v128:128:128-v192:256:256-v256:256:256-v512:512:512-v1024:1024:1024-n8:16:32"
target triple = "air64_v28-apple-macosx26.0.0"

@_ZZ15nvglTableSharedPU9MTLdeviceKjPU9MTLdevicejRU11MTLconstantKDv2_jjjE1s = internal unnamed_addr addrspace(3) global [64 x i32] undef, align 4

; Function Attrs: mustprogress nofree norecurse nosync nounwind willreturn memory(argmem: readwrite)
define void @nvglTable(ptr addrspace(1) nocapture noundef readonly "air-buffer-no-alias" %0, ptr addrspace(1) nocapture noundef writeonly "air-buffer-no-alias" %1, ptr addrspace(2) nocapture noundef readonly align 8 dereferenceable(8) "air-buffer-no-alias" %2, i32 noundef %3) local_unnamed_addr #0 {
  %5 = zext i32 %3 to i64
  %6 = getelementptr inbounds i32, ptr addrspace(1) %0, i64 %5
  %7 = load i32, ptr addrspace(1) %6, align 4, !tbaa !26, !alias.scope !30, !noalias !33
  %8 = load <2 x i32>, ptr addrspace(2) %2, align 8, !alias.scope !36, !noalias !37
  %9 = extractelement <2 x i32> %8, i64 0
  %10 = mul i32 %9, %7
  %11 = extractelement <2 x i32> %8, i64 1
  %12 = add i32 %10, %11
  %13 = getelementptr inbounds i32, ptr addrspace(1) %1, i64 %5
  store i32 %12, ptr addrspace(1) %13, align 4, !tbaa !26, !alias.scope !38, !noalias !39
  ret void
}

; Function Attrs: convergent mustprogress nounwind willreturn
define void @nvglTableShared(ptr addrspace(1) nocapture noundef readonly "air-buffer-no-alias" %0, ptr addrspace(1) nocapture noundef writeonly "air-buffer-no-alias" %1, ptr addrspace(2) nocapture noundef readonly align 8 dereferenceable(8) "air-buffer-no-alias" %2, i32 noundef %3, i32 noundef %4) local_unnamed_addr #1 {
  %6 = zext i32 %3 to i64
  %7 = getelementptr inbounds i32, ptr addrspace(1) %0, i64 %6
  %8 = load i32, ptr addrspace(1) %7, align 4, !tbaa !26, !alias.scope !40, !noalias !43
  %9 = zext i32 %4 to i64
  %10 = getelementptr inbounds [64 x i32], ptr addrspace(3) @_ZZ15nvglTableSharedPU9MTLdeviceKjPU9MTLdevicejRU11MTLconstantKDv2_jjjE1s, i64 0, i64 %9
  store i32 %8, ptr addrspace(3) %10, align 4, !tbaa !26
  tail call void @air.wg.barrier(i32 2, i32 1) #3
  %11 = sub i32 63, %4
  %12 = zext i32 %11 to i64
  %13 = getelementptr inbounds [64 x i32], ptr addrspace(3) @_ZZ15nvglTableSharedPU9MTLdeviceKjPU9MTLdevicejRU11MTLconstantKDv2_jjjE1s, i64 0, i64 %12
  %14 = load i32, ptr addrspace(3) %13, align 4, !tbaa !26
  %15 = load <2 x i32>, ptr addrspace(2) %2, align 8, !alias.scope !46, !noalias !47
  %16 = extractelement <2 x i32> %15, i64 0
  %17 = mul i32 %16, %14
  %18 = extractelement <2 x i32> %15, i64 1
  %19 = add i32 %17, %18
  %20 = getelementptr inbounds i32, ptr addrspace(1) %1, i64 %6
  store i32 %19, ptr addrspace(1) %20, align 4, !tbaa !26, !alias.scope !48, !noalias !49
  ret void
}

; Function Attrs: convergent mustprogress nounwind willreturn
declare void @air.wg.barrier(i32, i32) local_unnamed_addr #2

attributes #0 = { mustprogress nofree norecurse nosync nounwind willreturn memory(argmem: readwrite) "approx-func-fp-math"="true" "frame-pointer"="all" "min-legal-vector-width"="0" "no-builtins" "no-infs-fp-math"="true" "no-nans-fp-math"="true" "no-signed-zeros-fp-math"="true" "no-trapping-math"="true" "stack-protector-buffer-size"="8" "unsafe-fp-math"="true" }
attributes #1 = { convergent mustprogress nounwind willreturn "approx-func-fp-math"="true" "frame-pointer"="all" "min-legal-vector-width"="0" "no-builtins" "no-infs-fp-math"="true" "no-nans-fp-math"="true" "no-signed-zeros-fp-math"="true" "no-trapping-math"="true" "stack-protector-buffer-size"="8" "unsafe-fp-math"="true" }
attributes #2 = { convergent mustprogress nounwind willreturn }
attributes #3 = { convergent nounwind willreturn }

!llvm.module.flags = !{!0, !1, !2, !3, !4, !5, !6, !7, !8}
!air.kernel = !{!9, !16}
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
!9 = !{ptr @nvglTable, !10, !11}
!10 = !{}
!11 = !{!12, !13, !14, !15}
!12 = !{i32 0, !"air.buffer", !"air.location_index", i32 0, i32 1, !"air.read", !"air.address_space", i32 1, !"air.arg_type_size", i32 4, !"air.arg_type_align_size", i32 4, !"air.arg_type_name", !"uint", !"air.arg_name", !"i"}
!13 = !{i32 1, !"air.buffer", !"air.location_index", i32 1, i32 1, !"air.read_write", !"air.address_space", i32 1, !"air.arg_type_size", i32 4, !"air.arg_type_align_size", i32 4, !"air.arg_type_name", !"uint", !"air.arg_name", !"o"}
!14 = !{i32 2, !"air.buffer", !"air.buffer_size", i32 8, !"air.location_index", i32 2, i32 1, !"air.read", !"air.address_space", i32 2, !"air.arg_type_size", i32 8, !"air.arg_type_align_size", i32 8, !"air.arg_type_name", !"uint2", !"air.arg_name", !"p"}
!15 = !{i32 3, !"air.thread_position_in_grid", !"air.arg_type_name", !"uint", !"air.arg_name", !"g"}
!16 = !{ptr @nvglTableShared, !10, !17}
!17 = !{!12, !13, !14, !15, !18}
!18 = !{i32 4, !"air.thread_position_in_threadgroup", !"air.arg_type_name", !"uint", !"air.arg_name", !"l"}
!19 = !{!"air.compile.denorms_disable"}
!20 = !{!"air.compile.fast_math_enable"}
!21 = !{!"air.compile.framebuffer_fetch_enable"}
!22 = !{!"Apple metal version 32023.864 (metalfe-32023.864)"}
!23 = !{i32 2, i32 8, i32 0}
!24 = !{!"Metal", i32 3, i32 2, i32 0}
!25 = !{!"nvgl.metal"}
!26 = !{!27, !27, i64 0}
!27 = !{!"int", !28, i64 0}
!28 = !{!"omnipotent char", !29, i64 0}
!29 = !{!"Simple C++ TBAA"}
!30 = !{!31}
!31 = distinct !{!31, !32, !"air-alias-scope-arg(0)"}
!32 = distinct !{!32, !"air-alias-scopes(nvglTable)"}
!33 = !{!34, !35}
!34 = distinct !{!34, !32, !"air-alias-scope-arg(1)"}
!35 = distinct !{!35, !32, !"air-alias-scope-arg(2)"}
!36 = !{!35}
!37 = !{!31, !34}
!38 = !{!34}
!39 = !{!31, !35}
!40 = !{!41}
!41 = distinct !{!41, !42, !"air-alias-scope-arg(0)"}
!42 = distinct !{!42, !"air-alias-scopes(nvglTableShared)"}
!43 = !{!44, !45}
!44 = distinct !{!44, !42, !"air-alias-scope-arg(1)"}
!45 = distinct !{!45, !42, !"air-alias-scope-arg(2)"}
!46 = !{!45}
!47 = !{!41, !44}
!48 = !{!44}
!49 = !{!41, !45}
