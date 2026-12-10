; tg_atomics: a threadgroup array of atomic_uint (Metal's [[threadgroup(0)]] atomic_uint*), the shape of CoreImage's
; fpr_slm_calc/slm_calc: relaxed atomic stores clear it, atomic_fetch_add (and sub) counts into it, a barrier, then relaxed
; atomic loads read it back. Written for check_tg_atomics.sh; air2nvvm must turn them into NVIDIA's own threadgroup
; atomic form (nv.glv.atomic_p3_i) and word loads/stores.
source_filename = "tg_atomics.metal"
target datalayout = "e-p:64:64:64-i1:8:8-i8:8:8-i16:16:16-i32:32:32-i64:64:64-f32:32:32-f64:64:64-v16:16:16-v24:32:32-v32:32:32-v48:64:64-v64:64:64-v96:128:128-v128:128:128-v192:256:256-v256:256:256-v512:512:512-v1024:1024:1024-n8:16:32"
target triple = "air64-apple-macosx15.8.0"

%"struct.metal::_atomic.14" = type { i32 }

define void @tgatomic(ptr addrspace(1) nocapture noundef writeonly align 4 "air-buffer-no-alias" %0, ptr addrspace(3) nocapture noundef "air-buffer-no-alias" %1, i32 noundef %2) local_unnamed_addr #0 {
  %4 = zext i32 %2 to i64
  %5 = getelementptr inbounds %"struct.metal::_atomic.14", ptr addrspace(3) %1, i64 %4, i32 0
  tail call void @air.atomic.local.store.i32(ptr addrspace(3) nocapture %5, i32 0, i32 0, i32 1, i1 true)
  tail call void @air.wg.barrier(i32 2, i32 1)
  %6 = and i32 %2, 3
  %7 = zext i32 %6 to i64
  %8 = getelementptr inbounds %"struct.metal::_atomic.14", ptr addrspace(3) %1, i64 %7, i32 0
  %9 = tail call i32 @air.atomic.local.add.u.i32(ptr addrspace(3) nocapture %8, i32 1, i32 0, i32 1, i1 true)
  %10 = tail call i32 @air.atomic.local.sub.u.i32(ptr addrspace(3) nocapture %8, i32 2, i32 0, i32 1, i1 true)
  tail call void @air.wg.barrier(i32 2, i32 1)
  %11 = tail call i32 @air.atomic.local.load.i32(ptr addrspace(3) nocapture %8, i32 0, i32 1, i1 true)
  %12 = add i32 %11, %9
  %13 = add i32 %12, %10
  %14 = getelementptr inbounds i32, ptr addrspace(1) %0, i64 %4
  store i32 %13, ptr addrspace(1) %14, align 4
  ret void
}

declare void @air.atomic.local.store.i32(ptr addrspace(3) nocapture, i32, i32, i32, i1) local_unnamed_addr
declare i32 @air.atomic.local.add.u.i32(ptr addrspace(3) nocapture, i32, i32, i32, i1) local_unnamed_addr
declare i32 @air.atomic.local.sub.u.i32(ptr addrspace(3) nocapture, i32, i32, i32, i1) local_unnamed_addr
declare i32 @air.atomic.local.load.i32(ptr addrspace(3) nocapture, i32, i32, i1) local_unnamed_addr
declare void @air.wg.barrier(i32, i32) local_unnamed_addr

attributes #0 = { convergent mustprogress nounwind }

!air.kernel = !{!1}
!1 = !{ptr @tgatomic, !2, !3}
!2 = !{}
!3 = !{!4, !5, !6}
!4 = !{i32 0, !"air.buffer", !"air.location_index", i32 0, i32 1, !"air.read_write", !"air.address_space", i32 1, !"air.arg_type_size", i32 4, !"air.arg_type_align_size", i32 4, !"air.arg_type_name", !"uint", !"air.arg_name", !"out"}
!5 = !{i32 1, !"air.buffer", !"air.location_index", i32 0, i32 1, !"air.read_write", !"air.address_space", i32 3, !"air.struct_type_info", !7, !"air.arg_type_size", i32 4, !"air.arg_type_align_size", i32 4, !"air.arg_type_name", !"metal::_atomic", !"air.arg_name", !"hist"}
!6 = !{i32 2, !"air.thread_position_in_threadgroup", !"air.arg_type_name", !"uint", !"air.arg_name", !"tid"}
!7 = !{i32 0, i32 4, i32 0, !"uint", !"__s"}
