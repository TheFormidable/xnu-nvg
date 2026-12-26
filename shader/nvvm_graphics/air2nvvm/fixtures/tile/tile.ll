; Kernel de tile con imageblock implícito (docs/reescritura/fixtures_ll.md): suma el valor del buffer al color 1
; y devuelve los dos colores a su sitio.
; SPDX-License-Identifier: GPL-3.0-only
; Copyright (C) 2026 TheFormidable
%"struct.metal::_imageblock_base" = type { ptr addrspace(4) }

define void @tile_k(%"struct.metal::_imageblock_base" %ib, <2 x i16> %xy, ptr addrspace(2) %extra) {
entry:
  %color = call <4 x half> @air.load.implicit_imageblock.v4f16(i32 0, <2 x i16> %xy, i32 0, i16 0)
  %depth = call float @air.load.implicit_imageblock.f32(i32 1, <2 x i16> %xy, i32 0, i16 0)
  %add = load float, ptr addrspace(2) %extra, align 4
  %sum = fadd float %depth, %add
  call void @air.store.implicit_imageblock.v4f16(<4 x half> %color, i32 0, <2 x i16> %xy, i32 0, i16 0)
  call void @air.store.implicit_imageblock.f32(float %sum, i32 1, <2 x i16> %xy, i32 0, i16 0)
  ret void
}

declare <4 x half> @air.load.implicit_imageblock.v4f16(i32, <2 x i16>, i32, i16)
declare float @air.load.implicit_imageblock.f32(i32, <2 x i16>, i32, i16)
declare void @air.store.implicit_imageblock.v4f16(<4 x half>, i32, <2 x i16>, i32, i16)
declare void @air.store.implicit_imageblock.f32(float, i32, <2 x i16>, i32, i16)

!air.kernel = !{!0}
!0 = !{ptr @tile_k, !1, !2}
!1 = !{}
!2 = !{!3, !5, !6}
!3 = !{i32 0, !"air.imageblock", !"implicit", !"air.imageblock_data_size", i32 16, !"air.struct_type_info", !4, !"air.arg_type_name", !"imageblock<Pixel, layout_implicit>", !"air.arg_name", !"ib"}
!4 = !{i32 0, i32 8, i32 0, !"half4", !"color", !"air.render_target", i32 0, i32 8, i32 4, i32 0, !"float", !"depth", !"air.render_target", i32 1}
!5 = !{i32 1, !"air.thread_position_in_threadgroup", !"air.arg_type_name", !"ushort2", !"air.arg_name", !"xy"}
!6 = !{i32 2, !"air.buffer", !"air.location_index", i32 0, i32 1, !"air.read", !"air.address_space", i32 2, !"air.arg_type_name", !"float", !"air.arg_name", !"extra"}
