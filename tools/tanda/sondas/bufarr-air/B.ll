; ModuleID = 'd.air'
source_filename = "d.metal"
target datalayout = "e-p:64:64:64-i1:8:8-i8:8:8-i16:16:16-i32:32:32-i64:64:64-f32:32:32-f64:64:64-v16:16:16-v24:32:32-v32:32:32-v48:64:64-v64:64:64-v96:128:128-v128:128:128-v192:256:256-v256:256:256-v512:512:512-v1024:1024:1024-n8:16:32"
target triple = "air64_v27-apple-macosx15.0.0"

@cnt = internal addrspace(2) constant i32 3, align 4
declare void @work.MTL_VISIBLE_FN_REF(ptr, i32) section "air.externally_defined"
define void @kb(ptr %0, i32 %1) {
  call void @work.MTL_VISIBLE_FN_REF(ptr %0, i32 %1)
  ret void
}
define void @work(ptr %0, i32 %1) {
  %z = zext i32 %1 to i64
  %p0 = load ptr addrspace(1), ptr %0, align 8
  %g1 = getelementptr inbounds ptr addrspace(1), ptr %0, i64 1
  %p1 = load ptr addrspace(1), ptr %g1, align 8
  %g2 = getelementptr inbounds ptr addrspace(1), ptr %0, i64 2
  %p2 = load ptr addrspace(1), ptr %g2, align 8
  %a = getelementptr inbounds half, ptr addrspace(1) %p0, i64 %z
  %b = getelementptr inbounds half, ptr addrspace(1) %p1, i64 %z
  %va = load half, ptr addrspace(1) %a, align 2
  %vb = load half, ptr addrspace(1) %b, align 2
  %vb2 = fmul half %vb, 0xH4000
  %s = fadd half %va, %vb2
  %o = getelementptr inbounds half, ptr addrspace(1) %p2, i64 %z
  store half %s, ptr addrspace(1) %o, align 2
  ret void
}
!air.kernel = !{!9}
!air.visible_function_references = !{!30}
!air.visible = !{!31}
!30 = !{!"air.visible_function_reference", ptr @work.MTL_VISIBLE_FN_REF, !"work"}
!31 = !{ptr @work, !10, !10}
!9 = !{ptr @kb, !10, !11}
!10 = !{}
!11 = !{!12, !13}
!12 = !{i32 0, !"air.buffer", !"air.location_index", i32 0, ptr addrspace(2) @cnt, !"air.read_write", !"air.address_space", i32 1, !"air.arg_type_name", !"array_ref<void>", !"air.arg_name", !"buffers"}
!13 = !{i32 1, !"air.thread_position_in_grid", !"air.arg_type_name", !"uint", !"air.arg_name", !"t"}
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
