; A function pointer from a visible function table passed to another function, which calls it (RenderBox's
; uber_fragment). Two visible functions of the signature, in the same module.
; SPDX-License-Identifier: GPL-3.0-only
; Copyright (C) 2026 TheFormidable

define void @k(ptr addrspace(1) %table, ptr addrspace(1) %dst, i32 %i) {
  %f = call ptr @air.get_function_pointer_visible_function_table(ptr addrspace(1) %table, i32 %i)
  call fastcc void @apply(ptr %f, ptr addrspace(1) %dst, i32 %i)
  ret void
}

define internal fastcc void @apply(ptr %f, ptr addrspace(1) %dst, i32 %i) noinline {
  %r = call float %f(float 2.0)
  %p = getelementptr inbounds float, ptr addrspace(1) %dst, i32 %i
  store float %r, ptr addrspace(1) %p, align 4
  ret void
}

define float @twice(float %x) {
  %r = fmul float %x, 2.0
  ret float %r
}

define float @less(float %x) {
  %r = fadd float %x, -1.0
  ret float %r
}

declare ptr @air.get_function_pointer_visible_function_table(ptr addrspace(1), i32)

!air.kernel = !{!0}
!air.visible = !{!7, !8}
!0 = !{ptr @k, !1, !2}
!1 = !{}
!2 = !{!3, !4, !5}
!3 = !{i32 0, !"air.visible_function_table", !"air.location_index", i32 0, i32 1, !"air.read", !"air.arg_type_name", !"visible_function_table", !"air.arg_name", !"table"}
!4 = !{i32 1, !"air.buffer", !"air.location_index", i32 1, i32 1, !"air.write", !"air.address_space", i32 1, !"air.arg_type_name", !"float", !"air.arg_name", !"dst"}
!5 = !{i32 2, !"air.thread_position_in_grid", !"air.arg_type_name", !"uint", !"air.arg_name", !"i"}
!7 = !{ptr @twice, !1, !1}
!8 = !{ptr @less, !1, !1}
