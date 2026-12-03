; ModuleID = '/tmp/corpus/s144_passthrough.frag.bc'
source_filename = "SPIR-V"
target datalayout = "e-p:64:64:64-p1:64:64:64-p3:32:32:32-p4:32:32:32-p5:32:32:32-i1:8:8-i8:8:8-i16:16:16-i32:32:32-i64:64:64-f32:32:32-f64:64:64-v16:16:16-v32:32:32-v64:64:64-v128:128:128-n32-a:8:8"
target triple = "nvsass-nvidia-spirv"

@__id8 = internal addrspace(1) global <4 x float> undef
@__id9 = internal addrspace(1) global <4 x float> undef
@glv.shadow.__id9 = internal addrspace(5) global <4 x float> undef

; Function Attrs: noinline
define void @__id7_7() #0 {
BB-12:
  %0 = call ptr @nv.glv.globalvaraddrspacecastglv.shadow.__id9(ptr addrspace(5) @glv.shadow.__id9)
  %1 = call <4 x float> @llvm.nvvm.read.attribute.v4f32(i32 0, i32 19, i32 0, i32 undef, i32 undef)
  store <4 x float> %1, ptr %0, align 16
  ret void
}

; Function Attrs: nounwind memory(read)
declare <4 x float> @llvm.nvvm.read.attribute.v4f32(i32 immarg, i32 immarg, i32, i32, i32) #1

; Function Attrs: nounwind
declare void @llvm.nvvm.write.render.target.comp.f32(i32 immarg, i8 immarg, float) #2

declare ptr @nv.glv.globalvaraddrspacecastglv.shadow.__id9(ptr addrspace(5))

attributes #0 = { noinline }
attributes #1 = { nounwind memory(read) }
attributes #2 = { nounwind }

!nvvm.annotations = !{!0}

!0 = !{ptr @__id7_7, !"attribute_properties", !1}
!1 = !{!2}
!2 = !{i32 19, i32 4, i32 1}
