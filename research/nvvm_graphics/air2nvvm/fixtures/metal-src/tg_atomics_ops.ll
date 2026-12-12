; tg_atomics_ops: a threadgroup array of atomic_uint (Metal's [[threadgroup(0)]] atomic_uint*), the shape of CoreImage's
; fpr_slm_calc/slm_calc: relaxed atomic stores clear it, atomic_fetch_add (and sub) counts into it, a barrier, then relaxed
; atomic loads read it back. Written for check_tg_atomics.sh; air2nvvm must turn them into NVIDIA's own threadgroup
; atomic form (nv.glv.atomic_p3_i) and word loads/stores.
source_filename = "tg_atomics.metal"
target datalayout = "e-p:64:64:64-i1:8:8-i8:8:8-i16:16:16-i32:32:32-i64:64:64-f32:32:32-f64:64:64-v16:16:16-v24:32:32-v32:32:32-v48:64:64-v64:64:64-v96:128:128-v128:128:128-v192:256:256-v256:256:256-v512:512:512-v1024:1024:1024-n8:16:32"
target triple = "air64-apple-macosx15.8.0"

%"struct.metal::_atomic.14" = type { i32 }


define void @tgops(ptr addrspace(1) nocapture noundef writeonly align 4 "air-buffer-no-alias" %0, ptr addrspace(3) nocapture noundef "air-buffer-no-alias" %1, i32 noundef %2) local_unnamed_addr #0 {
  %e = alloca i32, align 4
  %4 = zext i32 %2 to i64
  %5 = getelementptr inbounds %"struct.metal::_atomic.14", ptr addrspace(3) %1, i64 %4, i32 0
  %a0 = tail call i32 @air.atomic.local.xchg.u.i32(ptr addrspace(3) nocapture %5, i32 7, i32 0, i32 1, i1 true)
  %a1 = tail call i32 @air.atomic.local.and.u.i32(ptr addrspace(3) nocapture %5, i32 15, i32 0, i32 1, i1 true)
  %a2 = tail call i32 @air.atomic.local.or.u.i32(ptr addrspace(3) nocapture %5, i32 16, i32 0, i32 1, i1 true)
  %a3 = tail call i32 @air.atomic.local.xor.u.i32(ptr addrspace(3) nocapture %5, i32 5, i32 0, i32 1, i1 true)
  %a4 = tail call i32 @air.atomic.local.max.s.i32(ptr addrspace(3) nocapture %5, i32 -3, i32 0, i32 1, i1 true)
  %a5 = tail call i32 @air.atomic.local.min.s.i32(ptr addrspace(3) nocapture %5, i32 -4, i32 0, i32 1, i1 true)
  %a6 = tail call i32 @air.atomic.local.max.u.i32(ptr addrspace(3) nocapture %5, i32 9, i32 0, i32 1, i1 true)
  %a7 = tail call i32 @air.atomic.local.min.u.i32(ptr addrspace(3) nocapture %5, i32 11, i32 0, i32 1, i1 true)
  store i32 21, ptr %e, align 4
  %c = tail call i1 @air.atomic.local.cmpxchg.weak.i32(ptr addrspace(3) nocapture %5, ptr %e, i32 42, i32 1, i32 1, i32 1, i1 true)
  %ev = load i32, ptr %e, align 4
  %cz = zext i1 %c to i32
  %s1 = add i32 %a0, %a1
  %s2 = add i32 %s1, %a2
  %s3 = add i32 %s2, %a3
  %s4 = add i32 %s3, %a4
  %s5 = add i32 %s4, %a5
  %s6 = add i32 %s5, %a6
  %s7 = add i32 %s6, %a7
  %s8 = add i32 %s7, %ev
  %s9 = add i32 %s8, %cz
  %14 = getelementptr inbounds i32, ptr addrspace(1) %0, i64 %4
  store i32 %s9, ptr addrspace(1) %14, align 4
  ret void
}

declare i32 @air.atomic.local.xchg.u.i32(ptr addrspace(3) nocapture, i32, i32, i32, i1) local_unnamed_addr
declare i32 @air.atomic.local.and.u.i32(ptr addrspace(3) nocapture, i32, i32, i32, i1) local_unnamed_addr
declare i32 @air.atomic.local.or.u.i32(ptr addrspace(3) nocapture, i32, i32, i32, i1) local_unnamed_addr
declare i32 @air.atomic.local.xor.u.i32(ptr addrspace(3) nocapture, i32, i32, i32, i1) local_unnamed_addr
declare i32 @air.atomic.local.max.s.i32(ptr addrspace(3) nocapture, i32, i32, i32, i1) local_unnamed_addr
declare i32 @air.atomic.local.min.s.i32(ptr addrspace(3) nocapture, i32, i32, i32, i1) local_unnamed_addr
declare i32 @air.atomic.local.max.u.i32(ptr addrspace(3) nocapture, i32, i32, i32, i1) local_unnamed_addr
declare i32 @air.atomic.local.min.u.i32(ptr addrspace(3) nocapture, i32, i32, i32, i1) local_unnamed_addr
declare i1 @air.atomic.local.cmpxchg.weak.i32(ptr addrspace(3) nocapture, ptr nocapture, i32, i32, i32, i32, i1) local_unnamed_addr

attributes #0 = { convergent mustprogress nounwind }

!air.kernel = !{!1}
!1 = !{ptr @tgops, !2, !3}
!2 = !{}
!3 = !{!4, !5, !6}
!4 = !{i32 0, !"air.buffer", !"air.location_index", i32 0, i32 1, !"air.read_write", !"air.address_space", i32 1, !"air.arg_type_size", i32 4, !"air.arg_type_align_size", i32 4, !"air.arg_type_name", !"uint", !"air.arg_name", !"out"}
!5 = !{i32 1, !"air.buffer", !"air.location_index", i32 0, i32 1, !"air.read_write", !"air.address_space", i32 3, !"air.struct_type_info", !7, !"air.arg_type_size", i32 4, !"air.arg_type_align_size", i32 4, !"air.arg_type_name", !"metal::_atomic", !"air.arg_name", !"hist"}
!6 = !{i32 2, !"air.thread_position_in_threadgroup", !"air.arg_type_name", !"uint", !"air.arg_name", !"tid"}
!7 = !{i32 0, i32 4, i32 0, !"uint", !"__s"}
