; Imageblock explícito sin parámetro de salto (docs/reescritura/fixtures_ll.md): cada hilo escribe su celda y, tras
; la barrera, copia la celda (0,0) al buffer.
; SPDX-License-Identifier: GPL-3.0-only
; Copyright (C) 2026 TheFormidable
%"struct.metal::_imageblock_base" = type { ptr addrspace(4) }

define void @k(%"struct.metal::_imageblock_base" %ib, ptr addrspace(1) %dst, <2 x i16> %tid) {
entry:
  %mine = call ptr addrspace(4) @air.imageblock_data(<2 x i16> %tid, i32 0, i16 0)
  store <4 x half> <half 0.5, half 0.25, half 0.125, half 1.0>, ptr addrspace(4) %mine, align 8
  call void @air.wg.barrier(i32 8, i32 1)
  %first = call ptr addrspace(4) @air.imageblock_data(<2 x i16> zeroinitializer, i32 0, i16 0)
  %value = load <4 x half>, ptr addrspace(4) %first, align 8
  store <4 x half> %value, ptr addrspace(1) %dst, align 8
  ret void
}

declare ptr addrspace(4) @air.imageblock_data(<2 x i16>, i32, i16)
declare void @air.wg.barrier(i32, i32)

!air.kernel = !{!0}
!0 = !{ptr @k, !1, !2}
!1 = !{}
!2 = !{!3, !5, !6}
!3 = !{i32 0, !"air.imageblock", !"explicit", !"air.imageblock_data_size", i32 8, !"air.struct_type_info", !4, !"air.arg_type_align_size", i32 8, !"air.arg_type_name", !"imageblock<Cell, layout_explicit>", !"air.arg_name", !"ib"}
!4 = !{i32 0, i32 8, i32 0, !"half4", !"v"}
!5 = !{i32 1, !"air.buffer", !"air.location_index", i32 0, i32 1, !"air.write", !"air.address_space", i32 1, !"air.arg_type_name", !"half4*", !"air.arg_name", !"dst"}
!6 = !{i32 2, !"air.thread_position_in_threadgroup", !"air.arg_type_name", !"ushort2", !"air.arg_name", !"tid"}
