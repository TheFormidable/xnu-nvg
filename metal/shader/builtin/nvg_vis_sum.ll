; SPDX-License-Identifier: GPL-3.0-only
; NVGMetal: the sum of a visibility offset used more than once in a pass, when the result buffer is Private (no CPU view).
; Each thread adds one group's query results (ulong) into the result buffer (gen_vis_sum.sh). As Metal source:
;   kernel void nvg_vis_sum(device const ulong *src [[buffer(0)]], device ulong *dst [[buffer(1)]],
;                           device const uint *desc [[buffer(2)]], uint i [[thread_position_in_grid]])
;   { if (i >= desc[0]) return; uint w = desc[1+3*i], f = desc[2+3*i], n = desc[3+3*i]; ulong s = 0;
;     for (uint k = 0; k < n; k++) s += src[f+k]; dst[w] = s; }
source_filename = "nvg_vis_sum.metal"
target datalayout = "e-p:64:64:64-i1:8:8-i8:8:8-i16:16:16-i32:32:32-i64:64:64-f32:32:32-f64:64:64-v16:16:16-v24:32:32-v32:32:32-v48:64:64-v64:64:64-v96:128:128-v128:128:128-v192:256:256-v256:256:256-v512:512:512-v1024:1024:1024-n8:16:32"
target triple = "air64_v28-apple-macosx26.0.0"

define void @nvg_vis_sum(ptr addrspace(1) noundef "air-buffer-no-alias" %src, ptr addrspace(1) noundef "air-buffer-no-alias" %dst,
                         ptr addrspace(1) noundef "air-buffer-no-alias" %desc, i32 noundef %i) local_unnamed_addr #0 {
entry:
  %n = load i32, ptr addrspace(1) %desc, align 4
  %in = icmp ult i32 %i, %n
  br i1 %in, label %head, label %done

head:
  %b = mul i32 %i, 3
  %bw = add i32 %b, 1
  %pw = getelementptr inbounds i32, ptr addrspace(1) %desc, i32 %bw
  %w = load i32, ptr addrspace(1) %pw, align 4
  %pf = getelementptr inbounds i32, ptr addrspace(1) %pw, i32 1
  %f = load i32, ptr addrspace(1) %pf, align 4
  %pc = getelementptr inbounds i32, ptr addrspace(1) %pw, i32 2
  %c = load i32, ptr addrspace(1) %pc, align 4
  %any = icmp ne i32 %c, 0
  br i1 %any, label %loop, label %store

loop:
  %k = phi i32 [ 0, %head ], [ %k1, %loop ]
  %s = phi i64 [ 0, %head ], [ %s1, %loop ]
  %j = add i32 %f, %k
  %ps = getelementptr inbounds i64, ptr addrspace(1) %src, i32 %j
  %v = load i64, ptr addrspace(1) %ps, align 8
  %s1 = add i64 %s, %v
  %k1 = add i32 %k, 1
  %more = icmp ult i32 %k1, %c
  br i1 %more, label %loop, label %store

store:
  %sum = phi i64 [ 0, %head ], [ %s1, %loop ]
  %pd = getelementptr inbounds i64, ptr addrspace(1) %dst, i32 %w
  store i64 %sum, ptr addrspace(1) %pd, align 8
  br label %done

done:
  ret void
}

attributes #0 = { mustprogress nofree nosync nounwind "frame-pointer"="all" "min-legal-vector-width"="0" "no-builtins" "no-trapping-math"="true" "stack-protector-buffer-size"="8" }

!llvm.module.flags = !{!0, !1, !2, !3, !4, !5, !6, !7, !8}
!air.kernel = !{!9}
!air.compile_options = !{!16, !17}
!llvm.ident = !{!18}
!air.version = !{!19}
!air.language_version = !{!20}

!0 = !{i32 2, !"SDK Version", [2 x i32] [i32 26, i32 5]}
!1 = !{i32 1, !"wchar_size", i32 4}
!2 = !{i32 7, !"frame-pointer", i32 2}
!3 = !{i32 7, !"air.max_device_buffers", i32 31}
!4 = !{i32 7, !"air.max_constant_buffers", i32 31}
!5 = !{i32 7, !"air.max_threadgroup_buffers", i32 31}
!6 = !{i32 7, !"air.max_textures", i32 128}
!7 = !{i32 7, !"air.max_read_write_textures", i32 8}
!8 = !{i32 7, !"air.max_samplers", i32 16}
!9 = !{ptr @nvg_vis_sum, !10, !11}
!10 = !{}
!11 = !{!12, !13, !14, !15}
!12 = !{i32 0, !"air.buffer", !"air.location_index", i32 0, i32 1, !"air.read", !"air.address_space", i32 1, !"air.arg_type_size", i32 8, !"air.arg_type_align_size", i32 8, !"air.arg_type_name", !"ulong", !"air.arg_name", !"src"}
!13 = !{i32 1, !"air.buffer", !"air.location_index", i32 1, i32 1, !"air.read_write", !"air.address_space", i32 1, !"air.arg_type_size", i32 8, !"air.arg_type_align_size", i32 8, !"air.arg_type_name", !"ulong", !"air.arg_name", !"dst"}
!14 = !{i32 2, !"air.buffer", !"air.location_index", i32 2, i32 1, !"air.read", !"air.address_space", i32 1, !"air.arg_type_size", i32 4, !"air.arg_type_align_size", i32 4, !"air.arg_type_name", !"uint", !"air.arg_name", !"desc"}
!15 = !{i32 3, !"air.thread_position_in_grid", !"air.arg_type_name", !"uint", !"air.arg_name", !"i"}
!16 = !{!"air.compile.denorms_disable"}
!17 = !{!"air.compile.fast_math_disable"}
!18 = !{!"NVGMetal: visibility sum for a Private result buffer"}
!19 = !{i32 2, i32 8, i32 0}
!20 = !{!"Metal", i32 3, i32 2, i32 0}
