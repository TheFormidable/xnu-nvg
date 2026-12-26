; Kernel de tile por muestra (docs/reescritura/fixtures_ll.md): a cada muestra le suma su número al rojo.
; SPDX-License-Identifier: GPL-3.0-only
; Copyright (C) 2026 TheFormidable
%"struct.metal::_imageblock_base" = type { ptr addrspace(4) }

define void @tile_ms(%"struct.metal::_imageblock_base" %ib, <2 x i16> %xy) {
entry:
  %count = call i16 @air.get_imageblock_samples()
  br label %loop
loop:
  %sample = phi i16 [ 0, %entry ], [ %next, %loop ]
  %color = call <4 x half> @air.load.implicit_imageblock.v4f16(i32 0, <2 x i16> %xy, i32 2, i16 %sample)
  %red = extractelement <4 x half> %color, i32 0
  %bias = uitofp i16 %sample to half
  %more = fadd half %red, %bias
  %out = insertelement <4 x half> %color, half %more, i32 0
  call void @air.store.implicit_imageblock.v4f16(<4 x half> %out, i32 0, <2 x i16> %xy, i32 2, i16 %sample)
  %next = add nuw i16 %sample, 1
  %more_left = icmp ult i16 %next, %count
  br i1 %more_left, label %loop, label %done
done:
  ret void
}

declare i16 @air.get_imageblock_samples()
declare <4 x half> @air.load.implicit_imageblock.v4f16(i32, <2 x i16>, i32, i16)
declare void @air.store.implicit_imageblock.v4f16(<4 x half>, i32, <2 x i16>, i32, i16)

!air.kernel = !{!0}
!0 = !{ptr @tile_ms, !1, !2}
!1 = !{}
!2 = !{!3, !5}
!3 = !{i32 0, !"air.imageblock", !"implicit", !"air.imageblock_data_size", i32 8, !"air.struct_type_info", !4, !"air.arg_type_name", !"imageblock<Sample, layout_implicit>", !"air.arg_name", !"ib"}
!4 = !{i32 0, i32 8, i32 0, !"half4", !"color", !"air.render_target", i32 0}
!5 = !{i32 1, !"air.thread_position_in_threadgroup", !"air.arg_type_name", !"ushort2", !"air.arg_name", !"xy"}
