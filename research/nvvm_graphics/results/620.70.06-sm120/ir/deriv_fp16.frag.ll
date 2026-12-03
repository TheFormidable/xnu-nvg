; ModuleID = '/tmp/corpus/deriv_fp16.frag.bc'
source_filename = "SPIR-V"
target datalayout = "e-p:64:64:64-p1:64:64:64-p3:32:32:32-p4:32:32:32-p5:32:32:32-i1:8:8-i8:8:8-i16:16:16-i32:32:32-i64:64:64-f32:32:32-f64:64:64-v16:16:16-v32:32:32-v64:64:64-v128:128:128-n32-a:8:8"
target triple = "nvsass-nvidia-spirv"

@uv = internal addrspace(1) global <2 x float> undef
@o = internal addrspace(1) global <4 x float> undef
@glv.shadow.o = internal addrspace(5) global <4 x float> undef

; Function Attrs: noinline
define void @main_4() #0 {
BB-5:
  %h = alloca half, align 2
  %dy = alloca <2 x float>, align 8
  %dx = alloca <2 x float>, align 8
  %0 = call ptr @nv.glv.globalvaraddrspacecastglv.shadow.o(ptr addrspace(5) @glv.shadow.o)
  %1 = call <2 x float> @llvm.nvvm.read.attribute.v2f32(i32 0, i32 19, i32 0, i32 undef, i32 undef)
  %2 = extractelement <2 x float> %1, i32 0
  %3 = call float @llvm.nvvm.dfdx.fine.f32(float %2)
  %4 = insertelement <2 x float> undef, float %3, i32 0
  %5 = extractelement <2 x float> %1, i32 1
  %6 = call float @llvm.nvvm.dfdx.fine.f32(float %5)
  %7 = insertelement <2 x float> %4, float %6, i32 1
  store <2 x float> %7, ptr %dx, align 8
  %8 = call <2 x float> @llvm.nvvm.read.attribute.v2f32(i32 0, i32 19, i32 0, i32 undef, i32 undef)
  %9 = extractelement <2 x float> %8, i32 0
  %10 = call float @llvm.nvvm.dfdy.fine.f32(float %9)
  %11 = insertelement <2 x float> undef, float %10, i32 0
  %12 = extractelement <2 x float> %8, i32 1
  %13 = call float @llvm.nvvm.dfdy.fine.f32(float %12)
  %14 = insertelement <2 x float> %11, float %13, i32 1
  store <2 x float> %14, ptr %dy, align 8
  %15 = call ptr addrspace(1) @nv.glv.accesschain._p1_f._p1._v2f.2_i(ptr addrspace(1) @uv, <2 x float> undef, i32 0, i32 0)
  %16 = call <4 x float> @llvm.nvvm.read.attribute.v4f32(i32 0, i32 19, i32 0, i32 undef, i32 undef)
  %17 = extractelement <4 x float> %16, i32 0
  %18 = call float @llvm.nvvm.dfdx.fine.f32(float %17)
  %19 = call float @llvm.nvvm.dfdy.fine.f32(float %17)
  %20 = call float @llvm.nvvm.fabs.f32(float %18)
  %21 = call float @llvm.nvvm.fabs.f32(float %19)
  %22 = fadd float %20, %21
  %23 = call half @llvm.nvvm.cvt.f16.f32(i32 4, float %22)
  %24 = fmul fast half %23, 0xH4000
  store half %24, ptr %h, align 2
  %25 = call ptr @nv.glv.accesschain._p0_f._p0._v2f.2_i(ptr %dx, <2 x float> undef, i32 0, i32 0)
  %26 = load float, ptr %25, align 4
  %27 = fmul fast float %26, 1.000000e+02
  %28 = call ptr @nv.glv.accesschain._p0_f._p0._v2f.2_i(ptr %dy, <2 x float> undef, i32 0, i32 1)
  %29 = load float, ptr %28, align 4
  %30 = fmul fast float %29, 1.000000e+02
  %31 = load half, ptr %h, align 2
  %32 = fpext half %31 to float
  %33 = insertelement <4 x float> undef, float %27, i32 0
  %34 = insertelement <4 x float> %33, float %30, i32 1
  %35 = insertelement <4 x float> %34, float %32, i32 2
  %36 = insertelement <4 x float> %35, float 1.000000e+00, i32 3
  store <4 x float> %36, ptr %0, align 16
  ret void
}

; Function Attrs: nounwind memory(read)
declare <2 x float> @llvm.nvvm.read.attribute.v2f32(i32 immarg, i32 immarg, i32, i32, i32) #1

; Function Attrs: convergent nounwind speculatable memory(none)
declare float @llvm.nvvm.dfdx.fine.f32(float) #2

; Function Attrs: convergent nounwind speculatable memory(none)
declare float @llvm.nvvm.dfdy.fine.f32(float) #2

declare ptr addrspace(1) @nv.glv.accesschain._p1_f._p1._v2f.2_i(ptr addrspace(1), <2 x float>, i32, i32)

; Function Attrs: nounwind memory(read)
declare <4 x float> @llvm.nvvm.read.attribute.v4f32(i32 immarg, i32 immarg, i32, i32, i32) #1

; Function Attrs: nocallback nofree nosync nounwind speculatable willreturn memory(none)
declare float @llvm.nvvm.fabs.f32(float) #3

; Function Attrs: nocallback nofree nosync nounwind speculatable willreturn memory(none)
declare half @llvm.nvvm.cvt.f16.f32(i32 immarg, float) #3

declare ptr @nv.glv.accesschain._p0_f._p0._v2f.2_i(ptr, <2 x float>, i32, i32)

; Function Attrs: nounwind
declare void @llvm.nvvm.write.render.target.comp.f32(i32 immarg, i8 immarg, float) #4

declare ptr @nv.glv.globalvaraddrspacecastglv.shadow.o(ptr addrspace(5))

attributes #0 = { noinline }
attributes #1 = { nounwind memory(read) }
attributes #2 = { convergent nounwind speculatable memory(none) }
attributes #3 = { nocallback nofree nosync nounwind speculatable willreturn memory(none) }
attributes #4 = { nounwind }

!nvvm.annotations = !{!0}

!0 = !{ptr @main_4, !"attribute_properties", !1}
!1 = !{!2}
!2 = !{i32 19, i32 4, i32 1}
