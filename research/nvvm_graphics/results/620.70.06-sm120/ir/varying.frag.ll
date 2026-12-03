; ModuleID = '/tmp/corpus/varying.frag.bc'
source_filename = "SPIR-V"
target datalayout = "e-p:64:64:64-p1:64:64:64-p3:32:32:32-p4:32:32:32-p5:32:32:32-i1:8:8-i8:8:8-i16:16:16-i32:32:32-i64:64:64-f32:32:32-f64:64:64-v16:16:16-v32:32:32-v64:64:64-v128:128:128-n32-a:8:8"
target triple = "nvsass-nvidia-spirv"

@o = internal addrspace(1) global <4 x float> undef
@glv.shadow.o = internal addrspace(5) global <4 x float> undef
@c = internal addrspace(1) global <3 x float> undef
@k = internal addrspace(1) global i32 undef

; Function Attrs: noinline
define void @main_4() #0 {
BB-5:
  %0 = call ptr @nv.glv.globalvaraddrspacecastglv.shadow.o(ptr addrspace(5) @glv.shadow.o)
  %1 = call <3 x float> @llvm.nvvm.read.attribute.v3f32(i32 0, i32 19, i32 0, i32 undef, i32 undef)
  %2 = call <4 x i32> @llvm.nvvm.read.attribute.v4i32(i32 0, i32 20, i32 0, i32 undef, i32 undef)
  %3 = extractelement <4 x i32> %2, i32 0
  %4 = sitofp i32 %3 to float
  %5 = extractelement <3 x float> %1, i32 0
  %6 = extractelement <3 x float> %1, i32 1
  %7 = extractelement <3 x float> %1, i32 2
  %8 = insertelement <4 x float> undef, float %5, i32 0
  %9 = insertelement <4 x float> %8, float %6, i32 1
  %10 = insertelement <4 x float> %9, float %7, i32 2
  %11 = insertelement <4 x float> %10, float %4, i32 3
  store <4 x float> %11, ptr %0, align 16
  ret void
}

; Function Attrs: nounwind memory(read)
declare <3 x float> @llvm.nvvm.read.attribute.v3f32(i32 immarg, i32 immarg, i32, i32, i32) #1

; Function Attrs: nounwind memory(read)
declare <4 x i32> @llvm.nvvm.read.attribute.v4i32(i32 immarg, i32 immarg, i32, i32, i32) #1

; Function Attrs: nounwind
declare void @llvm.nvvm.write.render.target.comp.f32(i32 immarg, i8 immarg, float) #2

declare ptr @nv.glv.globalvaraddrspacecastglv.shadow.o(ptr addrspace(5))

attributes #0 = { noinline }
attributes #1 = { nounwind memory(read) }
attributes #2 = { nounwind }

!nvvm.annotations = !{!0}

!0 = !{ptr @main_4, !"attribute_properties", !1}
!1 = !{!2, !3}
!2 = !{i32 19, i32 4, i32 1}
!3 = !{i32 20, i32 1, i32 1, i32 4, i32 1}
