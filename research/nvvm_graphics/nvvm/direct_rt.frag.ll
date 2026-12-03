; Hand-written NVVM SOLID fragment module in the *post-lower* form: no interface variables,
; no nv.glv.* pseudo-ops, outputs written with llvm.nvvm.write.render.target.comp.f32,
; varying read with llvm.nvvm.read.attribute (slot 19 = location 0).
target datalayout = "e-p:64:64:64-p1:64:64:64-p3:32:32:32-p4:32:32:32-p5:32:32:32-i1:8:8-i8:8:8-i16:16:16-i32:32:32-i64:64:64-f32:32:32-f64:64:64-v16:16:16-v32:32:32-v64:64:64-v128:128:128-n32-a:8:8"
target triple = "nvsass-nvidia-spirv"

define void @main_4() #0 {
entry:
  %c = call <4 x float> @llvm.nvvm.read.attribute.v4f32(i32 0, i32 19, i32 0, i32 undef, i32 undef)
  %r = extractelement <4 x float> %c, i32 0
  %g = extractelement <4 x float> %c, i32 1
  %b = extractelement <4 x float> %c, i32 2
  %r2 = fmul float %r, 5.000000e-01
  call void @llvm.nvvm.write.render.target.comp.f32(i32 0, i8 0, float %r2)
  call void @llvm.nvvm.write.render.target.comp.f32(i32 0, i8 1, float %g)
  call void @llvm.nvvm.write.render.target.comp.f32(i32 0, i8 2, float %b)
  call void @llvm.nvvm.write.render.target.comp.f32(i32 0, i8 3, float 1.000000e+00)
  ret void
}

declare <4 x float> @llvm.nvvm.read.attribute.v4f32(i32 immarg, i32 immarg, i32, i32, i32) #1
declare void @llvm.nvvm.write.render.target.comp.f32(i32 immarg, i8 immarg, float) #2

attributes #0 = { noinline }
attributes #1 = { nounwind memory(read) }
attributes #2 = { nounwind }

!nvvm.annotations = !{!0}
!0 = !{ptr @main_4, !"attribute_properties", !1}
!1 = !{!2}
!2 = !{i32 19, i32 4, i32 1}
!glvc.epi = !{!3}
!glvc.bindings = !{!4}
!glvc.interfaces = !{!4}
!4 = !{}
!3 = !{ptr @main_4}
