; own reproducers (1-ene-2027) of two ways of writing an address that NVIDIA's compiler (r620) cannot take, found with the
; kernels llama.cpp ships for Metal. tools/check_address_forms.sh
;  constantTable, localArray: a variable index written from a struct the pointer does not point to, only begins with (what
;    inlining a function that takes `thread T &` over `T a[n]` leaves): the compiler faults (gpucomp+0x176d25c)
;  twoIndices: an address in two steps, each with a variable index, in a loop that carries what it loads: it never ends
target datalayout = "e-p:64:64:64-i1:8:8-i8:8:8-i16:16:16-i32:32:32-i64:64:64-f32:32:32-f64:64:64-v16:16:16-v24:32:32-v32:32:32-v48:64:64-v64:64:64-v96:128:128-v128:128:128-v192:256:256-v256:256:256-v512:512:512-v1024:1024:1024-n8:16:32"
target triple = "air64_v28-apple-macosx26.0.0"
%matrix = type { [4 x <4 x float>] }
%block = type { [16 x i8], [64 x i8], <2 x half> }
@table = internal unnamed_addr addrspace(2) constant [1 x %matrix] [%matrix { [4 x <4 x float>] [<4 x float> <float 1.0, float 2.0, float 3.0, float 4.0>, <4 x float> <float 5.0, float 6.0, float 7.0, float 8.0>, <4 x float> <float 9.0, float 10.0, float 11.0, float 12.0>, <4 x float> <float 13.0, float 14.0, float 15.0, float 16.0>] }], align 16

define void @constantTable(ptr addrspace(1) noundef %out, ptr addrspace(1) noundef %in, i32 noundef %tid) {
  %j = and i32 %tid, 3
  %i = zext i32 %j to i64
  %p = getelementptr inbounds %matrix, ptr addrspace(2) @table, i64 0, i32 0, i64 %i
  %v = load <4 x float>, ptr addrspace(2) %p, align 16
  %o = zext i32 %tid to i64
  %d = getelementptr inbounds <4 x float>, ptr addrspace(1) %out, i64 %o
  store <4 x float> %v, ptr addrspace(1) %d, align 16
  ret void
}

define void @localArray(ptr addrspace(1) noundef %out, ptr addrspace(1) noundef %in, i32 noundef %tid) {
entry:
  %a = alloca [1 x %matrix], align 16
  br label %fill

fill:
  %k = phi i32 [ 0, %entry ], [ %k1, %fill ]
  %kx = zext i32 %k to i64
  %f = getelementptr inbounds %matrix, ptr %a, i64 0, i32 0, i64 %kx
  %s = getelementptr inbounds <4 x float>, ptr addrspace(1) %in, i64 %kx
  %w = load <4 x float>, ptr addrspace(1) %s, align 16
  store <4 x float> %w, ptr %f, align 16
  %k1 = add nuw nsw i32 %k, 1
  %e = icmp eq i32 %k1, 4
  br i1 %e, label %read, label %fill

read:
  %j = and i32 %tid, 3
  %i = zext i32 %j to i64
  %p = getelementptr inbounds %matrix, ptr %a, i64 0, i32 0, i64 %i
  %v = load <4 x float>, ptr %p, align 16
  %o = zext i32 %tid to i64
  %d = getelementptr inbounds <4 x float>, ptr addrspace(1) %out, i64 %o
  store <4 x float> %v, ptr addrspace(1) %d, align 16
  ret void
}

define void @twoIndices(ptr addrspace(1) noundef %out, ptr addrspace(1) noundef %in, i32 noundef %tid) {
entry:
  br label %loop

loop:
  %c = phi i16 [ 0, %entry ], [ 1, %loop ]
  %z = phi <4 x float> [ zeroinitializer, %entry ], [ %y, %loop ]
  %e = sext i16 %c to i32
  %i = sext i32 %e to i64
  %p = getelementptr %block, ptr addrspace(1) %in, i64 0, i32 1, i64 %i
  %j = zext i32 %e to i64
  %q = getelementptr i8, ptr addrspace(1) %p, i64 %j
  %b = load i8, ptr addrspace(1) %q, align 1
  %w = zext i8 %b to i32
  %x = uitofp i32 %w to float
  %y = insertelement <4 x float> %z, float %x, i64 0
  %f = icmp eq i16 %c, 1
  br i1 %f, label %end, label %loop

end:
  %o = zext i32 %tid to i64
  %d = getelementptr inbounds <4 x float>, ptr addrspace(1) %out, i64 %o
  store <4 x float> %y, ptr addrspace(1) %d, align 16
  ret void
}

!air.kernel = !{!0, !6, !7}
!0 = !{ptr @constantTable, !1, !2}
!1 = !{}
!2 = !{!3, !4, !5}
!3 = !{i32 0, !"air.buffer", !"air.location_index", i32 0, i32 1, !"air.read_write", !"air.address_space", i32 1, !"air.arg_type_size", i32 16, !"air.arg_type_align_size", i32 16, !"air.arg_type_name", !"float4", !"air.arg_name", !"out"}
!4 = !{i32 1, !"air.buffer", !"air.location_index", i32 1, i32 1, !"air.read", !"air.address_space", i32 1, !"air.arg_type_size", i32 16, !"air.arg_type_align_size", i32 16, !"air.arg_type_name", !"float4", !"air.arg_name", !"in"}
!5 = !{i32 2, !"air.thread_position_in_grid", !"air.arg_type_name", !"uint", !"air.arg_name", !"tid"}
!6 = !{ptr @localArray, !1, !2}
!7 = !{ptr @twoIndices, !1, !2}
