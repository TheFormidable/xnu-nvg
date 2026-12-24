; Our own reproducer, in the form the driver of reference describes for MPS's Lanczos kernels (TileCoordinates in
; translator/src/native/ir/mod.rs): each thread writes U x U cells at k * threads_per_threadgroup + tid, k < U (U = 2),
; reads the imageblock's width and height, then reads its neighbour's cell after a barrier.
%"struct.metal::_imageblock_base" = type { ptr addrspace(4) }

define void @k(%"struct.metal::_imageblock_base" %img_blk, ptr addrspace(1) %dst, <2 x i16> %tid, <2 x i16> %tptg) {
entry:
  br label %loop
loop:
  %k = phi i16 [ 0, %entry ], [ %k1, %loop ]
  %kv = insertelement <2 x i16> undef, i16 %k, i32 0
  %kk = shufflevector <2 x i16> %kv, <2 x i16> undef, <2 x i32> zeroinitializer
  %off = mul <2 x i16> %kk, %tptg
  %c = add <2 x i16> %off, %tid
  %p = tail call ptr addrspace(4) @air.imageblock_data(<2 x i16> %c, i32 0, i16 0)
  %f = getelementptr inbounds i8, ptr addrspace(4) %p, i64 4
  store float 1.0, ptr addrspace(4) %f, align 4
  %k1 = add nuw i16 %k, 1
  %done = icmp eq i16 %k1, 2
  br i1 %done, label %out, label %loop
out:
  tail call void @air.wg.barrier(i32 8, i32 1)
  %w = tail call i16 @air.get_imageblock_width()
  %h = tail call i16 @air.get_imageblock_height()
  %q = tail call ptr addrspace(4) @air.imageblock_data(<2 x i16> %tid, i32 0, i16 0)
  %qf = getelementptr inbounds i8, ptr addrspace(4) %q, i64 4
  %v = load float, ptr addrspace(4) %qf, align 4
  %wh = mul i16 %w, %h
  %whf = uitofp i16 %wh to float
  %r = fadd float %v, %whf
  store float %r, ptr addrspace(1) %dst, align 4
  ret void
}

declare ptr addrspace(4) @air.imageblock_data(<2 x i16>, i32, i16)
declare i16 @air.get_imageblock_width()
declare i16 @air.get_imageblock_height()
declare void @air.wg.barrier(i32, i32)

!air.kernel = !{!0}
!0 = !{ptr @k, !1, !2}
!1 = !{}
!2 = !{!3, !5, !6, !7}
!3 = !{i32 0, !"air.imageblock", !"explicit", !"air.imageblock_data_size", i32 8, !"air.struct_type_info", !4, !"air.arg_type_align_size", i32 4, !"air.arg_type_name", !"imageblock<Cell, layout_explicit>", !"air.arg_name", !"ib"}
!4 = !{i32 0, i32 4, i32 0, !"float", !"a", i32 4, i32 4, i32 0, !"float", !"b"}
!5 = !{i32 1, !"air.buffer", !"air.location_index", i32 0, i32 1, !"air.write", !"air.address_space", i32 1, !"air.arg_type_name", !"float*", !"air.arg_name", !"dst"}
!6 = !{i32 2, !"air.thread_position_in_threadgroup", !"air.arg_type_name", !"ushort2", !"air.arg_name", !"tid"}
!7 = !{i32 3, !"air.threads_per_threadgroup", !"air.arg_type_name", !"ushort2", !"air.arg_name", !"tptg"}
