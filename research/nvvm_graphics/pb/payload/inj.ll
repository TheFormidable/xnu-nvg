; AIR of: kernel void inj(device uint *d [[buffer(0)]], constant uint *q [[buffer(1)]],
;                         uint g [[thread_position_in_grid]]) { d[g] = g * q[0] + q[1] + 100000; }
target datalayout = "e-p:64:64:64-i1:8:8-i8:8:8-i16:16:16-i32:32:32-i64:64:64-f32:32:32-f64:64:64-v16:16:16-v24:32:32-v32:32:32-v48:64:64-v64:64:64-v96:128:128-v128:128:128-v192:256:256-v256:256:256-v512:512:512-v1024:1024:1024-n8:16:32"
target triple = "air64_v28-apple-macosx26.0.0"

define void @inj(ptr addrspace(1) noundef "air-buffer-no-alias" %d, ptr addrspace(2) noundef "air-buffer-no-alias" %q, i32 noundef %g) {
  %m = load i32, ptr addrspace(2) %q, align 4
  %qa = getelementptr inbounds i32, ptr addrspace(2) %q, i64 1
  %a = load i32, ptr addrspace(2) %qa, align 4
  %x = mul i32 %g, %m
  %y = add i32 %x, %a
  %z = add i32 %y, 100000
  %gi = zext i32 %g to i64
  %p = getelementptr inbounds i32, ptr addrspace(1) %d, i64 %gi
  store i32 %z, ptr addrspace(1) %p, align 4
  ret void
}

!air.kernel = !{!0}
!air.version = !{!7}
!air.language_version = !{!8}

!0 = !{ptr @inj, !1, !2}
!1 = !{}
!2 = !{!3, !4, !5}
!3 = !{i32 0, !"air.buffer", !"air.location_index", i32 0, i32 1, !"air.read_write", !"air.address_space", i32 1, !"air.arg_type_size", i32 4, !"air.arg_type_align_size", i32 4, !"air.arg_type_name", !"uint", !"air.arg_name", !"d"}
!4 = !{i32 1, !"air.buffer", !"air.location_index", i32 1, i32 1, !"air.read", !"air.address_space", i32 2, !"air.arg_type_size", i32 4, !"air.arg_type_align_size", i32 4, !"air.arg_type_name", !"uint", !"air.arg_name", !"q"}
!5 = !{i32 2, !"air.thread_position_in_grid", !"air.arg_type_name", !"uint", !"air.arg_name", !"g"}
!7 = !{i32 2, i32 8, i32 0}
!8 = !{!"Metal", i32 4, i32 0, i32 0}
