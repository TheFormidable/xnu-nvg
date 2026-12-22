; AIR of: kernel void tgb(device uint *d [[buffer(0)]], constant uint *q [[buffer(1)]], uint g [[thread_position_in_grid]],
;                         uint l [[thread_position_in_threadgroup]]) {
;   threadgroup uchar s[128]; uint v = g * q[0] + q[1]; s[l] = uchar(v); s[64 + l] = uchar(v >> 8);
;   threadgroup_barrier(mem_threadgroup); d[g] = s[63 - l] | uint(s[127 - l]) << 8; }
; pb29: 8-bit threadgroup stores (four threads write the four bytes of one 32-bit word)
target datalayout = "e-p:64:64:64-i1:8:8-i8:8:8-i16:16:16-i32:32:32-i64:64:64-f32:32:32-f64:64:64-v16:16:16-v24:32:32-v32:32:32-v48:64:64-v64:64:64-v96:128:128-v128:128:128-v192:256:256-v256:256:256-v512:512:512-v1024:1024:1024-n8:16:32"
target triple = "air64_v28-apple-macosx26.0.0"

@s = internal addrspace(3) global [128 x i8] undef, align 1

define void @tgb(ptr addrspace(1) noundef "air-buffer-no-alias" %d, ptr addrspace(2) noundef "air-buffer-no-alias" %q, i32 noundef %g, i32 noundef %l) {
  %m = load i32, ptr addrspace(2) %q, align 4
  %qa = getelementptr inbounds i32, ptr addrspace(2) %q, i64 1
  %a = load i32, ptr addrspace(2) %qa, align 4
  %x = mul i32 %g, %m
  %v = add i32 %x, %a
  %li = zext i32 %l to i64
  %rl = sub i32 63, %l
  %ri = zext i32 %rl to i64
  %lo = trunc i32 %v to i8
  %hs = lshr i32 %v, 8
  %hi = trunc i32 %hs to i8
  %sp = getelementptr inbounds [128 x i8], ptr addrspace(3) @s, i64 0, i64 %li
  store i8 %lo, ptr addrspace(3) %sp, align 1
  %li2 = add i64 %li, 64
  %sp2 = getelementptr inbounds [128 x i8], ptr addrspace(3) @s, i64 0, i64 %li2
  store i8 %hi, ptr addrspace(3) %sp2, align 1
  call void @air.wg.barrier(i32 2, i32 1)
  %rp = getelementptr inbounds [128 x i8], ptr addrspace(3) @s, i64 0, i64 %ri
  %b0 = load i8, ptr addrspace(3) %rp, align 1
  %ri2 = add i64 %ri, 64
  %rp2 = getelementptr inbounds [128 x i8], ptr addrspace(3) @s, i64 0, i64 %ri2
  %b1 = load i8, ptr addrspace(3) %rp2, align 1
  %z0 = zext i8 %b0 to i32
  %z1 = zext i8 %b1 to i32
  %z1s = shl i32 %z1, 8
  %r = or i32 %z0, %z1s
  %gi = zext i32 %g to i64
  %p = getelementptr inbounds i32, ptr addrspace(1) %d, i64 %gi
  store i32 %r, ptr addrspace(1) %p, align 4
  ret void
}

declare void @air.wg.barrier(i32, i32)

!air.kernel = !{!0}
!air.version = !{!7}
!air.language_version = !{!8}

!0 = !{ptr @tgb, !1, !2}
!1 = !{}
!2 = !{!3, !4, !5, !6}
!3 = !{i32 0, !"air.buffer", !"air.location_index", i32 0, i32 1, !"air.read_write", !"air.address_space", i32 1, !"air.arg_type_size", i32 4, !"air.arg_type_align_size", i32 4, !"air.arg_type_name", !"uint", !"air.arg_name", !"d"}
!4 = !{i32 1, !"air.buffer", !"air.location_index", i32 1, i32 1, !"air.read", !"air.address_space", i32 2, !"air.arg_type_size", i32 4, !"air.arg_type_align_size", i32 4, !"air.arg_type_name", !"uint", !"air.arg_name", !"q"}
!5 = !{i32 2, !"air.thread_position_in_grid", !"air.arg_type_name", !"uint", !"air.arg_name", !"g"}
!6 = !{i32 3, !"air.thread_position_in_threadgroup", !"air.arg_type_name", !"uint", !"air.arg_name", !"l"}
!7 = !{i32 2, i32 8, i32 0}
!8 = !{!"Metal", i32 4, i32 0, i32 0}
