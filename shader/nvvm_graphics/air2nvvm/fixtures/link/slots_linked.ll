; ModuleID = 'f.air'
source_filename = "slots.metal"
target datalayout = "e-p:64:64:64-i1:8:8-i8:8:8-i16:16:16-i32:32:32-i64:64:64-f32:32:32-f64:64:64-v16:16:16-v24:32:32-v32:32:32-v48:64:64-v64:64:64-v96:128:128-v128:128:128-v192:256:256-v256:256:256-v512:512:512-v1024:1024:1024-n8:16:32"
target triple = "air64_v25-apple-macosx13.0.0"

%struct.Slots = type { ptr addrspace(1), %"struct.metal::texture2d" }
%"struct.metal::texture2d" = type { ptr addrspace(1) }

; Function Attrs: convergent mustprogress noinline nounwind optnone
define float @first_value(ptr nonnull align 8 dereferenceable(16) %0) #0 {
  %2 = alloca ptr, align 8
  %3 = alloca ptr, align 8
  store ptr %0, ptr %2, align 8
  %4 = load ptr, ptr %2, align 8
  store ptr %4, ptr %3, align 8
  %5 = load ptr, ptr %3, align 8
  %6 = getelementptr inbounds %struct.Slots, ptr %5, i32 0, i32 0
  %7 = load ptr addrspace(1), ptr %6, align 8
  %8 = getelementptr inbounds float, ptr addrspace(1) %7, i64 0
  %9 = load float, ptr addrspace(1) %8, align 4
  ret float %9
}

attributes #0 = { convergent mustprogress noinline nounwind optnone "approx-func-fp-math"="true" "frame-pointer"="all" "min-legal-vector-width"="0" "no-builtins" "no-infs-fp-math"="true" "no-nans-fp-math"="true" "no-signed-zeros-fp-math"="true" "no-trapping-math"="true" "stack-protector-buffer-size"="8" "unsafe-fp-math"="true" }

!llvm.module.flags = !{!0, !1, !2, !3, !4, !5, !6, !7, !8}
!air.visible = !{!9}
!air.compile_options = !{!14, !15, !16}
!llvm.ident = !{!17}
!air.version = !{!18}
!air.language_version = !{!19}
!air.source_file_name = !{!20}

!0 = !{i32 2, !"SDK Version", [2 x i32] [i32 26, i32 2]}
!1 = !{i32 1, !"wchar_size", i32 4}
!2 = !{i32 7, !"frame-pointer", i32 2}
!3 = !{i32 7, !"air.max_device_buffers", i32 31}
!4 = !{i32 7, !"air.max_constant_buffers", i32 31}
!5 = !{i32 7, !"air.max_threadgroup_buffers", i32 31}
!6 = !{i32 7, !"air.max_textures", i32 128}
!7 = !{i32 7, !"air.max_read_write_textures", i32 8}
!8 = !{i32 7, !"air.max_samplers", i32 16}
!9 = !{ptr @first_value, !10, !12}
!10 = !{!11}
!11 = !{!"air.visible_output", !"air.arg_type_name", !"float"}
!12 = !{!13}
!13 = !{i32 0, !"air.visible_input", !"air.arg_type_name", !"Slots", !"air.arg_name", !"slots"}
!14 = !{!"air.compile.denorms_disable"}
!15 = !{!"air.compile.fast_math_enable"}
!16 = !{!"air.compile.framebuffer_fetch_enable"}
!17 = !{!"Apple metal version 32023.864 (metalfe-32023.864)"}
!18 = !{i32 2, i32 5, i32 0}
!19 = !{!"Metal", i32 3, i32 0, i32 0}
!20 = !{!"slots.metal"}
