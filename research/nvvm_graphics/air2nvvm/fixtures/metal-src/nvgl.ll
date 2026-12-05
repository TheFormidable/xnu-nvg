; pb40: nvgl.metal's two kernels as AIR, written by hand in the form of Apple's compute2.air (see nvgl.metal)
source_filename = "nvgl.metal"
target datalayout = "e-p:64:64:64-i1:8:8-i8:8:8-i16:16:16-i32:32:32-i64:64:64-f32:32:32-f64:64:64-v16:16:16-v24:32:32-v32:32:32-v48:64:64-v64:64:64-v96:128:128-v128:128:128-v192:256:256-v256:256:256-v512:512:512-v1024:1024:1024-n8:16:32"
target triple = "air64_v28-apple-macosx26.0.0"

@_ZZ15nvglTableSharedE1s = internal unnamed_addr addrspace(3) global [64 x i32] undef, align 4

define void @nvglTable(ptr addrspace(1) noundef readonly "air-buffer-no-alias" %i, ptr addrspace(1) noundef "air-buffer-no-alias" %o, ptr addrspace(2) noundef readonly align 8 dereferenceable(8) %p, i32 noundef %g) local_unnamed_addr #0 {
  %gi = zext i32 %g to i64
  %ip = getelementptr inbounds i32, ptr addrspace(1) %i, i64 %gi
  %iv = load i32, ptr addrspace(1) %ip, align 4
  %mul = load i32, ptr addrspace(2) %p, align 8
  %pa = getelementptr inbounds i8, ptr addrspace(2) %p, i64 4
  %add = load i32, ptr addrspace(2) %pa, align 4
  %m = mul i32 %iv, %mul
  %r = add i32 %m, %add
  %op = getelementptr inbounds i32, ptr addrspace(1) %o, i64 %gi
  store i32 %r, ptr addrspace(1) %op, align 4
  ret void
}

define void @nvglTableShared(ptr addrspace(1) noundef readonly "air-buffer-no-alias" %i, ptr addrspace(1) noundef "air-buffer-no-alias" %o, ptr addrspace(2) noundef readonly align 8 dereferenceable(8) %p, i32 noundef %g, i32 noundef %l) local_unnamed_addr #1 {
  %gi = zext i32 %g to i64
  %li = zext i32 %l to i64
  %ip = getelementptr inbounds i32, ptr addrspace(1) %i, i64 %gi
  %iv = load i32, ptr addrspace(1) %ip, align 4
  %sp = getelementptr inbounds [64 x i32], ptr addrspace(3) @_ZZ15nvglTableSharedE1s, i64 0, i64 %li
  store i32 %iv, ptr addrspace(3) %sp, align 4
  tail call void @air.wg.barrier(i32 2, i32 1) #2
  %rl = sub i32 63, %l
  %ri = zext i32 %rl to i64
  %rp = getelementptr inbounds [64 x i32], ptr addrspace(3) @_ZZ15nvglTableSharedE1s, i64 0, i64 %ri
  %sv = load i32, ptr addrspace(3) %rp, align 4
  %mul = load i32, ptr addrspace(2) %p, align 8
  %pa = getelementptr inbounds i8, ptr addrspace(2) %p, i64 4
  %add = load i32, ptr addrspace(2) %pa, align 4
  %m = mul i32 %sv, %mul
  %r = add i32 %m, %add
  %op = getelementptr inbounds i32, ptr addrspace(1) %o, i64 %gi
  store i32 %r, ptr addrspace(1) %op, align 4
  ret void
}

declare void @air.wg.barrier(i32, i32) local_unnamed_addr #3

attributes #0 = { mustprogress nofree norecurse nosync nounwind willreturn memory(argmem: readwrite) "frame-pointer"="all" "min-legal-vector-width"="0" "no-builtins" "no-trapping-math"="true" "stack-protector-buffer-size"="8" }
attributes #1 = { convergent mustprogress nounwind willreturn "frame-pointer"="all" "min-legal-vector-width"="0" "no-builtins" "no-trapping-math"="true" "stack-protector-buffer-size"="8" }
attributes #2 = { convergent nounwind willreturn }
attributes #3 = { convergent mustprogress nounwind willreturn }

!llvm.module.flags = !{!0, !1, !2, !3, !4, !5, !6, !7, !8}
!air.kernel = !{!9, !16}
!air.compile_options = !{!20, !21, !22}
!air.version = !{!23}
!air.language_version = !{!24}

!0 = !{i32 2, !"SDK Version", [2 x i32] [i32 26, i32 5]}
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
!20 = !{!"air.compile.denorms_disable"}
!21 = !{!"air.compile.fast_math_disable"}
!22 = !{!"air.compile.framebuffer_fetch_enable"}
!23 = !{i32 2, i32 8, i32 0}
!24 = !{!"Metal", i32 3, i32 2, i32 0}
