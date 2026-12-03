; ModuleID = '/tmp/corpus/push.frag.bc'
source_filename = "SPIR-V"
target datalayout = "e-p:64:64:64-p1:64:64:64-p3:32:32:32-p4:32:32:32-p5:32:32:32-i1:8:8-i8:8:8-i16:16:16-i32:32:32-i64:64:64-f32:32:32-f64:64:64-v16:16:16-v32:32:32-v64:64:64-v128:128:128-n32-a:8:8"
target triple = "nvsass-nvidia-spirv"

%P = type { <4 x float> }

@o = internal addrspace(1) global <4 x float> undef
@glv.shadow.o = internal addrspace(5) global <4 x float> undef
@pc = internal addrspace(4) constant %P undef

; Function Attrs: noinline
define void @main_4() #0 {
BB-5:
  %0 = call ptr @nv.glv.globalvaraddrspacecastglv.shadow.o(ptr addrspace(5) @glv.shadow.o)
  %1 = call ptr addrspace(4) @nv.glv.accesschain._p4_v4f._p4.P.2_i(ptr addrspace(4) @pc, %P undef, i32 0, i32 0)
  %2 = call <4 x float> @nv.glv.load_v4f_p4_i(ptr addrspace(4) %1, i32 0, i32 2147483647, i32 0, i32 0, i32 undef)
  store <4 x float> %2, ptr %0, align 16
  ret void
}

declare ptr addrspace(4) @nv.glv.accesschain._p4_v4f._p4.P.2_i(ptr addrspace(4), %P, i32, i32)

declare <4 x float> @nv.glv.load_v4f_p4_i(ptr addrspace(4), i32, i32, i32, i32, i32)

; Function Attrs: nounwind
declare void @llvm.nvvm.write.render.target.comp.f32(i32 immarg, i8 immarg, float) #1

declare ptr @nv.glv.globalvaraddrspacecastglv.shadow.o(ptr addrspace(5))

attributes #0 = { noinline }
attributes #1 = { nounwind }
