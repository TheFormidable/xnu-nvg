; Test input copied from the driver of reference (translator/src/native/tile_imageblock.rs, commit 9b26f25, GPL-3.0-only).
; Copyright (C) NullMoth Systems.
%"struct.metal::_imageblock_base" = type { ptr addrspace(4) }
define void @tile_k(%"struct.metal::_imageblock_base" %0, <2 x i16> noundef %1, ptr addrspace(2) nocapture noundef readonly align 4 dereferenceable(4) "air-buffer-no-alias" %2) local_unnamed_addr #0 {
  %4 = tail call fast <4 x half> @air.load.implicit_imageblock.v4f16(i32 0, <2 x i16> %1, i32 0, i16 0) #3
  %5 = tail call fast float @air.load.implicit_imageblock.f32(i32 1, <2 x i16> %1, i32 0, i16 0) #3
  %6 = load float, ptr addrspace(2) %2, align 4
  %7 = fadd float %5, %6
  tail call void @air.store.implicit_imageblock.v4f16(<4 x half> %4, i32 0, <2 x i16> %1, i32 0, i16 0) #4
  tail call void @air.store.implicit_imageblock.f32(float %7, i32 1, <2 x i16> %1, i32 0, i16 0) #4
  ret void
}
declare <4 x half> @air.load.implicit_imageblock.v4f16(i32, <2 x i16>, i32, i16) local_unnamed_addr #1
declare float @air.load.implicit_imageblock.f32(i32, <2 x i16>, i32, i16) local_unnamed_addr #1
declare void @air.store.implicit_imageblock.v4f16(<4 x half>, i32, <2 x i16>, i32, i16) local_unnamed_addr #2
declare void @air.store.implicit_imageblock.f32(float, i32, <2 x i16>, i32, i16) local_unnamed_addr #2
!air.kernel = !{!9}
!9 = !{ptr @tile_k, !10, !11}
!10 = !{}
!11 = !{!12, !14, !15}
!12 = !{i32 0, !"air.imageblock", !"implicit", !"air.struct_type_info", !13, !"air.arg_type_align_size", i32 8, !"air.arg_type_name", !"imageblock<Px, layout_implicit>", !"air.arg_name", !"ib"}
!13 = !{i32 0, i32 8, i32 0, !"half4", !"c", !"air.render_target", i32 0, i32 8, i32 4, i32 0, !"float", !"d", !"air.render_target", i32 1}
!14 = !{i32 1, !"air.thread_position_in_threadgroup", !"air.arg_type_name", !"ushort2", !"air.arg_name", !"tid"}
!15 = !{i32 2, !"air.buffer", !"air.buffer_size", i32 4, !"air.location_index", i32 0, i32 1, !"air.read", !"air.address_space", i32 2, !"air.arg_type_size", i32 4, !"air.arg_type_align_size", i32 4, !"air.arg_type_name", !"float", !"air.arg_name", !"g"}
