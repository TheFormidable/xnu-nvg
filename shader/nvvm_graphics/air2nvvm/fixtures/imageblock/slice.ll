; A texture write from an imageblock slice: each thread stores its cell, and thread (0,0) writes the second member of
; an 8x4 region to the texture at %at. %whole copies the whole imageblock instead (no region).
; SPDX-License-Identifier: GPL-3.0-only
; Copyright (C) 2026 TheFormidable
%"struct.metal::_imageblock_base" = type { ptr addrspace(4) }

define void @k(%"struct.metal::_imageblock_base" %ib, ptr addrspace(1) %tex, <2 x i16> %tid, <2 x i16> %group) {
entry:
  %mine = call ptr addrspace(4) @air.imageblock_data(<2 x i16> %tid, i32 0, i16 0)
  %second = getelementptr inbounds i8, ptr addrspace(4) %mine, i64 8
  store <2 x half> <half 0.5, half 0.25>, ptr addrspace(4) %second, align 4
  call void @air.wg.barrier(i32 8, i32 5, i32 1)
  %x = extractelement <2 x i16> %tid, i64 0
  %y = extractelement <2 x i16> %tid, i64 1
  %any = or i16 %x, %y
  %first = icmp eq i16 %any, 0
  br i1 %first, label %copy, label %done

copy:
  %at = mul <2 x i16> %group, <i16 8, i16 4>
  call void @air.write_imageblock_slice_to_texture_2d.i16.v2f16(ptr addrspace(1) %tex, ptr addrspace(4) %second, i1 true, <2 x i16> zeroinitializer, <2 x i16> <i16 8, i16 4>, <2 x i16> %at, i16 0, i1 false, i32 2)
  br label %done

done:
  ret void
}

declare ptr addrspace(4) @air.imageblock_data(<2 x i16>, i32, i16)
declare void @air.write_imageblock_slice_to_texture_2d.i16.v2f16(ptr addrspace(1), ptr addrspace(4), i1, <2 x i16>, <2 x i16>, <2 x i16>, i16, i1, i32)
declare void @air.wg.barrier(i32, i32, i32)

!air.kernel = !{!0}
!0 = !{ptr @k, !1, !2}
!1 = !{}
!2 = !{!3, !5, !6, !7}
!3 = !{i32 0, !"air.imageblock", !"explicit", !"air.imageblock_data_size", i32 16, !"air.struct_type_info", !4, !"air.arg_type_align_size", i32 8, !"air.arg_type_name", !"imageblock<Cell, layout_explicit>", !"air.arg_name", !"ib"}
!4 = !{i32 0, i32 8, i32 0, !"half4", !"a", i32 8, i32 4, i32 0, !"half2", !"b"}
!5 = !{i32 1, !"air.texture", !"air.location_index", i32 0, i32 1, !"air.write", !"air.arg_type_name", !"texture2d<half, write>", !"air.arg_name", !"tex"}
!6 = !{i32 2, !"air.thread_position_in_threadgroup", !"air.arg_type_name", !"ushort2", !"air.arg_name", !"tid"}
!7 = !{i32 3, !"air.threadgroup_position_in_grid", !"air.arg_type_name", !"ushort2", !"air.arg_name", !"group"}
