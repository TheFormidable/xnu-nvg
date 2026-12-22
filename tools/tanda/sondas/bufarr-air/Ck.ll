; ModuleID = 'd.air'
source_filename = "d.metal"
target datalayout = "e-p:64:64:64-i1:8:8-i8:8:8-i16:16:16-i32:32:32-i64:64:64-f32:32:32-f64:64:64-v16:16:16-v24:32:32-v32:32:32-v48:64:64-v64:64:64-v96:128:128-v128:128:128-v192:256:256-v256:256:256-v512:512:512-v1024:1024:1024-n8:16:32"
target triple = "air64_v27-apple-macosx15.0.0"

@cnt = internal addrspace(2) constant i32 3, align 4
%S = type { ptr, i64 }
declare float @rd.MTL_VISIBLE_FN_REF(ptr, i32) section "air.externally_defined"
declare void @wr.MTL_VISIBLE_FN_REF(ptr, i32, float) section "air.externally_defined"
declare void @air.wg.barrier(i32, i32)
define void @kc(ptr %bufs, ptr addrspace(3) %tg, <3 x i32> %tid, <3 x i32> %gid) {
entry:
  %s = alloca %S, align 8
  %s0 = getelementptr inbounds %S, ptr %s, i32 0, i32 0
  store ptr %bufs, ptr %s0, align 8
  %s1 = getelementptr inbounds %S, ptr %s, i32 0, i32 1
  store i64 3, ptr %s1, align 8
  %l = extractelement <3 x i32> %tid, i64 0
  %g = extractelement <3 x i32> %gid, i64 0
  %gb = shl i32 %g, 6
  %i = add i32 %gb, %l
  %lx = xor i32 %l, 1
  %tl = getelementptr inbounds float, ptr addrspace(3) %tg, i32 %l
  %l512 = add i32 %l, 512
  %th = getelementptr inbounds float, ptr addrspace(3) %tg, i32 %l512
  %lx512 = add i32 %lx, 512
  %tx = getelementptr inbounds float, ptr addrspace(3) %tg, i32 %lx512
  br label %loop
loop:
  %k = phi i32 [ 0, %entry ], [ %k1, %loop ]
  %acc = phi float [ 0.0, %entry ], [ %acc1, %loop ]
  %ik = add i32 %i, %k
  %im = and i32 %ik, 255
  %v = call float @rd.MTL_VISIBLE_FN_REF(ptr %s, i32 %im)
  store float %v, ptr addrspace(3) %th, align 4
  store float 1.0, ptr addrspace(3) %tl, align 4
  call void @air.wg.barrier(i32 2, i32 1)
  %r = load float, ptr addrspace(3) %tx, align 4
  %one = load float, ptr addrspace(3) %tl, align 4
  %rr = fmul float %r, %one
  %acc1 = fadd float %acc, %rr
  call void @air.wg.barrier(i32 2, i32 1)
  %k1 = add i32 %k, 1
  %done = icmp eq i32 %k1, 18
  br i1 %done, label %out, label %loop
out:
  call void @wr.MTL_VISIBLE_FN_REF(ptr %s, i32 %i, float %acc1)
  ret void
}
!air.kernel = !{!9}
!air.visible_function_references = !{!30, !32}
!30 = !{!"air.visible_function_reference", ptr @rd.MTL_VISIBLE_FN_REF, !"rd"}
!32 = !{!"air.visible_function_reference", ptr @wr.MTL_VISIBLE_FN_REF, !"wr"}
!9 = !{ptr @kc, !10, !11}
!10 = !{}
!11 = !{!12, !20, !21, !22}
!12 = !{i32 0, !"air.buffer", !"air.location_index", i32 0, ptr addrspace(2) @cnt, !"air.read_write", !"air.address_space", i32 1, !"air.arg_type_name", !"array_ref<void>", !"air.arg_name", !"buffers"}
!20 = !{i32 1, !"air.buffer", !"air.location_index", i32 0, i32 1, !"air.read_write", !"air.address_space", i32 3, !"air.arg_type_size", i32 4, !"air.arg_type_align_size", i32 4, !"air.arg_type_name", !"float", !"air.arg_name", !"tgm"}
!21 = !{i32 2, !"air.thread_position_in_threadgroup", !"air.arg_type_name", !"uint3", !"air.arg_name", !"tid"}
!22 = !{i32 3, !"air.threadgroup_position_in_grid", !"air.arg_type_name", !"uint3", !"air.arg_name", !"gid"}
!llvm.module.flags = !{!0, !1, !2, !3, !4, !5, !6, !7, !8}
!air.compile_options = !{!14, !15}
!air.version = !{!18}
!air.language_version = !{!19}
!0 = !{i32 2, !"SDK Version", [2 x i32] [i32 15, i32 8]}
!1 = !{i32 1, !"wchar_size", i32 4}
!2 = !{i32 7, !"frame-pointer", i32 2}
!3 = !{i32 7, !"air.max_device_buffers", i32 31}
!4 = !{i32 7, !"air.max_constant_buffers", i32 31}
!5 = !{i32 7, !"air.max_threadgroup_buffers", i32 31}
!6 = !{i32 7, !"air.max_textures", i32 128}
!7 = !{i32 7, !"air.max_read_write_textures", i32 8}
!8 = !{i32 7, !"air.max_samplers", i32 16}
!14 = !{!"air.compile.denorms_disable"}
!15 = !{!"air.compile.fast_math_enable"}
!18 = !{i32 2, i32 7, i32 0}
!19 = !{!"Metal", i32 3, i32 2, i32 0}
