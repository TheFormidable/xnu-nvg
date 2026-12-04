; ModuleID = '/tmp/corpus/discard.frag.bc'
source_filename = "SPIR-V"
target datalayout = "e-p:64:64:64-p1:64:64:64-p3:32:32:32-p4:32:32:32-p5:32:32:32-i1:8:8-i8:8:8-i16:16:16-i32:32:32-i64:64:64-f32:32:32-f64:64:64-v16:16:16-v32:32:32-v64:64:64-v128:128:128-n32-a:8:8"
target triple = "nvsass-nvidia-spirv"

@gl_FragCoord = internal addrspace(1) global <4 x float> undef
@o = internal addrspace(1) global <4 x float> undef
@glv.shadow.o = internal addrspace(5) global <4 x float> undef

; Function Attrs: noinline
define void @main_4() #0 {
BB-5:
  %0 = call ptr @nv.glv.globalvaraddrspacecastglv.shadow.o(ptr addrspace(5) @glv.shadow.o)
  %1 = call ptr addrspace(1) @nv.glv.accesschain._p1_f._p1._v4f.2_i(ptr addrspace(1) @gl_FragCoord, <4 x float> undef, i32 0, i32 0)
  %2 = call <4 x float> @llvm.nvvm.read.attribute.v4f32(i32 0, i32 0, i32 0, i32 undef, i32 undef)
  %3 = extractelement <4 x float> %2, i32 0
  %4 = fcmp olt float %3, 8.000000e+00
  %5 = zext i1 %4 to i32
  br i1 %4, label %BB-18, label %BB-19

BB-18:                                            ; preds = %BB-5
  call void @llvm.nvvm.discard.fragment(i1 true)
  call void @llvm.nvvm.exit()
  ret void

BB-19:                                            ; preds = %BB-5
  store <4 x float> <float 0.000000e+00, float 1.000000e+00, float 0.000000e+00, float 1.000000e+00>, ptr %0, align 16
  ret void
}

declare ptr addrspace(1) @nv.glv.accesschain._p1_f._p1._v4f.2_i(ptr addrspace(1), <4 x float>, i32, i32)

; Function Attrs: nounwind memory(read)
declare <4 x float> @llvm.nvvm.read.attribute.v4f32(i32 immarg, i32 immarg, i32, i32, i32) #1

; Function Attrs: convergent nounwind
declare void @llvm.nvvm.discard.fragment(i1) #2

; Function Attrs: noreturn nounwind
declare void @llvm.nvvm.exit() #3

; Function Attrs: nounwind
declare void @llvm.nvvm.write.render.target.comp.f32(i32 immarg, i8 immarg, float) #4

declare ptr @nv.glv.globalvaraddrspacecastglv.shadow.o(ptr addrspace(5))

attributes #0 = { noinline }
attributes #1 = { nounwind memory(read) }
attributes #2 = { convergent nounwind }
attributes #3 = { noreturn nounwind }
attributes #4 = { nounwind }

!nvvm.annotations = !{!0}

!0 = !{ptr @main_4, !"attribute_properties", !1}
!1 = !{!2}
!2 = !{i32 19, i32 4, i32 1}
