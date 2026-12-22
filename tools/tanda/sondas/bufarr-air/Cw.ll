; ModuleID = 'd.air'
source_filename = "d.metal"
target datalayout = "e-p:64:64:64-i1:8:8-i8:8:8-i16:16:16-i32:32:32-i64:64:64-f32:32:32-f64:64:64-v16:16:16-v24:32:32-v32:32:32-v48:64:64-v64:64:64-v96:128:128-v128:128:128-v192:256:256-v256:256:256-v512:512:512-v1024:1024:1024-n8:16:32"
target triple = "air64_v27-apple-macosx15.0.0"

%S = type { ptr, i64 }
define float @rd(ptr %s, i32 %i) {
  %p = load ptr, ptr %s, align 8
  %p0 = load ptr addrspace(1), ptr %p, align 8
  %z = zext i32 %i to i64
  %a = getelementptr inbounds half, ptr addrspace(1) %p0, i64 %z
  %h = load half, ptr addrspace(1) %a, align 2
  %f = fpext half %h to float
  ret float %f
}
define void @wr(ptr %s, i32 %i, float %v) {
  %p = load ptr, ptr %s, align 8
  %g1 = getelementptr inbounds ptr addrspace(1), ptr %p, i64 1
  %p1 = load ptr addrspace(1), ptr %g1, align 8
  %g2 = getelementptr inbounds ptr addrspace(1), ptr %p, i64 2
  %p2 = load ptr addrspace(1), ptr %g2, align 8
  %z = zext i32 %i to i64
  %b = getelementptr inbounds half, ptr addrspace(1) %p1, i64 %z
  %hb = load half, ptr addrspace(1) %b, align 2
  %fb = fpext half %hb to float
  %fb2 = fmul float %fb, 2.0
  %sum = fadd float %v, %fb2
  %h = fptrunc float %sum to half
  %o = getelementptr inbounds half, ptr addrspace(1) %p2, i64 %z
  store half %h, ptr addrspace(1) %o, align 2
  ret void
}
!air.visible = !{!31, !33}
!10 = !{}
!31 = !{ptr @rd, !10, !10}
!33 = !{ptr @wr, !10, !10}
!llvm.module.flags = !{!0, !1, !2, !3, !4, !5, !6, !7, !8}
!air.compile_options = !{!14, !15}
!air.version = !{!18}
!air.language_version = !{!19}
!0 = !{i32 2, !"SDK Version", [2 x i32] [i32 15, i32 8]}
!1 = !{i32 1, !"wchar_size", i32 4}
!2 = !{i32 7, !"frame-pointer", i32 2}
!3 = !{i32 7, !"air.max_device_buffers", i32 31}
!4 = !{i32 7, !"air.max_constant_buffers", i32 31}
!5 = !{i32 7, !"air.max_threadgroup_buffers", i32 31}
!6 = !{i32 7, !"air.max_textures", i32 128}
!7 = !{i32 7, !"air.max_read_write_textures", i32 8}
!8 = !{i32 7, !"air.max_samplers", i32 16}
!14 = !{!"air.compile.denorms_disable"}
!15 = !{!"air.compile.fast_math_enable"}
!18 = !{i32 2, i32 7, i32 0}
!19 = !{!"Metal", i32 3, i32 2, i32 0}
