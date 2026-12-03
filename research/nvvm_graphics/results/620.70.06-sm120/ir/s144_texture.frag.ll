; ModuleID = '/tmp/corpus/s144_texture.frag.bc'
source_filename = "SPIR-V"
target datalayout = "e-p:64:64:64-p1:64:64:64-p3:32:32:32-p4:32:32:32-p5:32:32:32-i1:8:8-i8:8:8-i16:16:16-i32:32:32-i64:64:64-f32:32:32-f64:64:64-v16:16:16-v32:32:32-v64:64:64-v128:128:128-n32-a:8:8"
target triple = "nvsass-nvidia-spirv"

@__id10 = internal addrspace(4) constant i32 undef
@__id8 = internal addrspace(1) global <2 x float> undef
@__id9 = internal addrspace(1) global <4 x float> undef
@glv.shadow.__id9 = internal addrspace(5) global <4 x float> undef

; Function Attrs: noinline
define void @__id7_7() #0 {
BB-17:
  %0 = call ptr @nv.glv.globalvaraddrspacecastglv.shadow.__id9(ptr addrspace(5) @glv.shadow.__id9)
  %1 = call i32 @nv.glv.load_i_p4_i(ptr addrspace(4) @__id10, i32 0, i32 2147483647, i32 0, i32 0, i32 undef)
  %2 = call <2 x float> @llvm.nvvm.read.attribute.v2f32(i32 0, i32 19, i32 0, i32 undef, i32 undef)
  %3 = zext i32 %1 to i64
  %4 = extractelement <2 x float> %2, i32 0
  %5 = extractelement <2 x float> %2, i32 1
  %6 = call <4 x float> @llvm.nvvm.tex.fetch.v4f32(i32 67, i64 %3, i64 0, float %4, float %5, float undef, i32 undef, float undef)
  store <4 x float> %6, ptr %0, align 16
  ret void
}

declare i32 @nv.glv.load_i_p4_i(ptr addrspace(4), i32, i32, i32, i32, i32)

; Function Attrs: nounwind memory(read)
declare <2 x float> @llvm.nvvm.read.attribute.v2f32(i32 immarg, i32 immarg, i32, i32, i32) #1

; Function Attrs: nocallback nofree nounwind willreturn memory(read)
declare <4 x float> @llvm.nvvm.tex.fetch.v4f32(i32 immarg, i64, i64, float, float, float, i32, float) #2

; Function Attrs: nounwind
declare void @llvm.nvvm.write.render.target.comp.f32(i32 immarg, i8 immarg, float) #3

declare ptr @nv.glv.globalvaraddrspacecastglv.shadow.__id9(ptr addrspace(5))

attributes #0 = { noinline }
attributes #1 = { nounwind memory(read) }
attributes #2 = { nocallback nofree nounwind willreturn memory(read) }
attributes #3 = { nounwind }

!nvvm.annotations = !{!0}

!0 = !{ptr @__id7_7, !"attribute_properties", !1}
!1 = !{!2}
!2 = !{i32 19, i32 4, i32 1}
