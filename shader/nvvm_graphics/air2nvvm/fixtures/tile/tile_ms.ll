; Test input copied from the driver of reference (translator/src/native/tile_imageblock.rs, commit 9b26f25, GPL-3.0-only).
; Copyright (C) NullMoth Systems.
%"struct.metal::_imageblock_base" = type { ptr addrspace(4) }
define void @tile_ms(%"struct.metal::_imageblock_base" %0, <2 x i16> noundef %1) local_unnamed_addr #0 {
entry:
  %n = tail call i16 @air.get_imageblock_samples() #4
  br label %loop
loop:
  %s = phi i16 [ 0, %entry ], [ %s2, %loop ]
  %v = tail call fast <4 x half> @air.load.implicit_imageblock.v4f16(i32 0, <2 x i16> %1, i32 2, i16 %s) #5
  %x = extractelement <4 x half> %v, i64 0
  %f = uitofp i16 %s to half
  %m = fmul half %f, 0xH3000
  %y = fadd half %x, %m
  %w = insertelement <4 x half> %v, half %y, i64 0
  tail call void @air.store.implicit_imageblock.v4f16(<4 x half> %w, i32 0, <2 x i16> %1, i32 2, i16 %s) #6
  %s2 = add i16 %s, 1
  %c = icmp ult i16 %s2, %n
  br i1 %c, label %loop, label %done
done:
  ret void
}
declare i16 @air.get_imageblock_samples() local_unnamed_addr #1
declare <4 x half> @air.load.implicit_imageblock.v4f16(i32, <2 x i16>, i32, i16) local_unnamed_addr #2
declare void @air.store.implicit_imageblock.v4f16(<4 x half>, i32, <2 x i16>, i32, i16) local_unnamed_addr #3
!air.kernel = !{!9}
!9 = !{ptr @tile_ms, !10, !11}
!10 = !{}
!11 = !{!12, !14}
!12 = !{i32 0, !"air.imageblock", !"implicit", !"air.struct_type_info", !13, !"air.arg_type_align_size", i32 8, !"air.arg_type_name", !"imageblock<Pm, layout_implicit>", !"air.arg_name", !"ib"}
!13 = !{i32 0, i32 8, i32 0, !"half4", !"c", !"air.render_target", i32 0}
!14 = !{i32 1, !"air.thread_position_in_threadgroup", !"air.arg_type_name", !"ushort2", !"air.arg_name", !"tid"}
