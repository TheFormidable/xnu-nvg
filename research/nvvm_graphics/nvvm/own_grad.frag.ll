; Hand-written NVVM SOLID graphics module (no SPIR-V origin).
; Fragment shader: color = (0.25*3, 0.5-0.125, sqrt(0.0625), 1) computed with IR arithmetic,
; written through the same output-variable contract the SPIR-V lowering uses
; (addrspace(1) interface var + addrspace(5) shadow + nv.glv.globalvaraddrspacecast pseudo-op).
target datalayout = "e-p:64:64:64-p1:64:64:64-p3:32:32:32-p4:32:32:32-p5:32:32:32-i1:8:8-i8:8:8-i16:16:16-i32:32:32-i64:64:64-f32:32:32-f64:64:64-v16:16:16-v32:32:32-v64:64:64-v128:128:128-n32-a:8:8"
target triple = "nvsass-nvidia-spirv"

@o = internal addrspace(1) global <4 x float> undef
@glv.shadow.o = internal addrspace(5) global <4 x float> undef
@glvc.dummygv.typeidbinding.14 = external constant [0 x i8]

define void @main_4() #0 {
entry:
  %p = call ptr @nv.glv.globalvaraddrspacecastglv.shadow.o(ptr addrspace(5) @glv.shadow.o)
  %r = fmul float 2.500000e-01, 3.000000e+00
  %g = fsub float 5.000000e-01, 1.250000e-01
  %b = call float @llvm.sqrt.f32(float 6.250000e-02)
  %v0 = insertelement <4 x float> undef, float %r, i32 0
  %v1 = insertelement <4 x float> %v0, float %g, i32 1
  %v2 = insertelement <4 x float> %v1, float %b, i32 2
  %v3 = insertelement <4 x float> %v2, float 1.000000e+00, i32 3
  store <4 x float> %v3, ptr %p, align 16
  ret void
}

declare float @llvm.sqrt.f32(float)
declare void @llvm.nvvm.write.render.target.comp.f32(i32 immarg, i8 immarg, float) #1
declare ptr @nv.glv.globalvaraddrspacecastglv.shadow.o(ptr addrspace(5))

attributes #0 = { noinline }
attributes #1 = { nounwind }

!glvc.bindings = !{!0}
!glvc.interfaces = !{!0}
!glvc.epi = !{!1}
!0 = !{ptr addrspace(1) @o}
!1 = !{ptr @main_4}
