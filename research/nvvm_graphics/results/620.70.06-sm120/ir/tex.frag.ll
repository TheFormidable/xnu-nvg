; ModuleID = '/tmp/corpus/tex.frag.bc'
source_filename = "SPIR-V"
target datalayout = "e-p:64:64:64-p1:64:64:64-p3:32:32:32-p4:32:32:32-p5:32:32:32-i1:8:8-i8:8:8-i16:16:16-i32:32:32-i64:64:64-f32:32:32-f64:64:64-v16:16:16-v32:32:32-v64:64:64-v128:128:128-n32-a:8:8"
target triple = "nvsass-nvidia-spirv"

@o = internal addrspace(1) global <4 x float> undef
@glv.shadow.o = internal addrspace(5) global <4 x float> undef
@t = internal addrspace(4) constant i32 undef
@gl_FragCoord = internal addrspace(1) global <4 x float> undef

; Function Attrs: noinline
define void @main_4() #0 {
BB-5:
  %0 = call ptr @nv.glv.globalvaraddrspacecastglv.shadow.o(ptr addrspace(5) @glv.shadow.o)
  %1 = call i32 @nv.glv.load_i_p4_i(ptr addrspace(4) @t, i32 0, i32 2147483647, i32 0, i32 0, i32 undef)
  %2 = call <4 x float> @llvm.nvvm.read.attribute.v4f32(i32 0, i32 0, i32 0, i32 undef, i32 undef)
  %3 = extractelement <4 x float> %2, i32 0
  %4 = insertelement <2 x float> undef, float %3, i32 0
  %5 = extractelement <4 x float> %2, i32 1
  %6 = insertelement <2 x float> %4, float %5, i32 1
  %7 = fmul fast <2 x float> %6, undef
  %8 = zext i32 %1 to i64
  %9 = extractelement <2 x float> %7, i32 0
  %10 = extractelement <2 x float> %7, i32 1
  %11 = call <4 x float> @llvm.nvvm.tex.fetch.v4f32(i32 67, i64 %8, i64 0, float %9, float %10, float undef, i32 undef, float undef)
  store <4 x float> %11, ptr %0, align 16
  ret void
}

declare i32 @nv.glv.load_i_p4_i(ptr addrspace(4), i32, i32, i32, i32, i32)

; Function Attrs: nounwind memory(read)
declare <4 x float> @llvm.nvvm.read.attribute.v4f32(i32 immarg, i32 immarg, i32, i32, i32) #1

; Function Attrs: nocallback nofree nounwind willreturn memory(read)
declare <4 x float> @llvm.nvvm.tex.fetch.v4f32(i32 immarg, i64, i64, float, float, float, i32, float) #2

; Function Attrs: nounwind
declare void @llvm.nvvm.write.render.target.comp.f32(i32 immarg, i8 immarg, float) #3

declare ptr @nv.glv.globalvaraddrspacecastglv.shadow.o(ptr addrspace(5))

attributes #0 = { noinline }
attributes #1 = { nounwind memory(read) }
attributes #2 = { nocallback nofree nounwind willreturn memory(read) }
attributes #3 = { nounwind }

!nvvm.annotations = !{!0}

!0 = !{ptr @main_4, !"attribute_properties", !1}
!1 = !{!2}
!2 = !{i32 19, i32 4, i32 1}
