; ModuleID = '/tmp/corpus/divergent.frag.bc'
source_filename = "SPIR-V"
target datalayout = "e-p:64:64:64-p1:64:64:64-p3:32:32:32-p4:32:32:32-p5:32:32:32-i1:8:8-i8:8:8-i16:16:16-i32:32:32-i64:64:64-f32:32:32-f64:64:64-v16:16:16-v32:32:32-v64:64:64-v128:128:128-n32-a:8:8"
target triple = "nvsass-nvidia-spirv"

@uv = internal addrspace(1) global <2 x float> undef
@t = internal addrspace(4) constant i32 undef
@o = internal addrspace(1) global <4 x float> undef
@glv.shadow.o = internal addrspace(5) global <4 x float> undef

; Function Attrs: noinline
define void @main_4() #0 {
BB-5:
  %i = alloca i32, align 4
  %n = alloca i32, align 4
  %acc = alloca <4 x float>, align 16
  %0 = call ptr @nv.glv.globalvaraddrspacecastglv.shadow.o(ptr addrspace(5) @glv.shadow.o)
  store <4 x float> zeroinitializer, ptr %acc, align 16
  %1 = call ptr addrspace(1) @nv.glv.accesschain._p1_f._p1._v2f.2_i(ptr addrspace(1) @uv, <2 x float> undef, i32 0, i32 0)
  %2 = call <4 x float> @llvm.nvvm.read.attribute.v4f32(i32 0, i32 19, i32 0, i32 undef, i32 undef)
  %3 = extractelement <4 x float> %2, i32 0
  %4 = fmul fast float %3, 8.000000e+00
  %5 = fptosi float %4 to i32
  store i32 %5, ptr %n, align 4
  store i32 0, ptr %i, align 4
  br label %BB-28

BB-28:                                            ; preds = %BB-31, %BB-5
  br label %BB-32

BB-32:                                            ; preds = %BB-28
  %6 = load i32, ptr %i, align 4
  %7 = load i32, ptr %n, align 4
  %8 = icmp slt i32 %6, %7
  %9 = zext i1 %8 to i32
  br i1 %8, label %BB-29, label %BB-30

BB-29:                                            ; preds = %BB-32
  %10 = load i32, ptr %i, align 4
  %11 = and i32 %10, 1
  %12 = icmp eq i32 %11, 0
  %13 = zext i1 %12 to i32
  br i1 %12, label %BB-41, label %BB-58

BB-30:                                            ; preds = %BB-32
  %14 = call ptr @nv.glv.accesschain._p0_f._p0._v4f.2_i(ptr %acc, <4 x float> undef, i32 0, i32 3)
  %15 = load float, ptr %14, align 4
  %16 = fcmp olt float %15, 0.000000e+00
  %17 = zext i1 %16 to i32
  br i1 %16, label %BB-69, label %BB-70

BB-41:                                            ; preds = %BB-29
  %18 = call i32 @nv.glv.load_i_p4_i(ptr addrspace(4) @t, i32 0, i32 2147483647, i32 0, i32 0, i32 undef)
  %19 = call <2 x float> @llvm.nvvm.read.attribute.v2f32(i32 0, i32 19, i32 0, i32 undef, i32 undef)
  %20 = load i32, ptr %i, align 4
  %21 = sitofp i32 %20 to float
  %22 = fmul fast float %21, 0x3F847AE140000000
  %23 = insertelement <2 x float> undef, float %22, i32 0
  %24 = insertelement <2 x float> %23, float 0.000000e+00, i32 1
  %25 = fadd fast <2 x float> %19, %24
  %26 = zext i32 %18 to i64
  %27 = extractelement <2 x float> %25, i32 0
  %28 = extractelement <2 x float> %25, i32 1
  %29 = call <4 x float> @llvm.nvvm.tex.fetch.v4f32(i32 67, i64 %26, i64 0, float %27, float %28, float undef, i32 undef, float undef)
  %30 = load <4 x float>, ptr %acc, align 16
  %31 = fadd fast <4 x float> %30, %29
  store <4 x float> %31, ptr %acc, align 16
  br label %BB-42

BB-58:                                            ; preds = %BB-29
  %32 = load <4 x float>, ptr %acc, align 16
  %33 = fsub fast <4 x float> %32, undef
  store <4 x float> %33, ptr %acc, align 16
  br label %BB-42

BB-42:                                            ; preds = %BB-58, %BB-41
  br label %BB-31

BB-31:                                            ; preds = %BB-42
  %34 = load i32, ptr %i, align 4
  %35 = add i32 %34, 1
  store i32 %35, ptr %i, align 4
  br label %BB-28

BB-69:                                            ; preds = %BB-30
  call void @llvm.nvvm.discard.fragment(i1 true)
  call void @llvm.nvvm.exit()
  ret void

BB-70:                                            ; preds = %BB-30
  %36 = load <4 x float>, ptr %acc, align 16
  %37 = load i32, ptr %n, align 4
  %38 = sitofp i32 %37 to float
  %39 = call fast float @llvm.nvvm.fmax.ftz.f32(float %38, float 1.000000e+00)
  %40 = insertelement <4 x float> undef, float %39, i32 0
  %41 = insertelement <4 x float> %40, float %39, i32 1
  %42 = insertelement <4 x float> %41, float %39, i32 2
  %43 = insertelement <4 x float> %42, float %39, i32 3
  %44 = fdiv fast <4 x float> %36, %43
  store <4 x float> %44, ptr %0, align 16
  ret void
}

declare ptr addrspace(1) @nv.glv.accesschain._p1_f._p1._v2f.2_i(ptr addrspace(1), <2 x float>, i32, i32)

; Function Attrs: nounwind memory(read)
declare <4 x float> @llvm.nvvm.read.attribute.v4f32(i32 immarg, i32 immarg, i32, i32, i32) #1

declare i32 @nv.glv.load_i_p4_i(ptr addrspace(4), i32, i32, i32, i32, i32)

; Function Attrs: nounwind memory(read)
declare <2 x float> @llvm.nvvm.read.attribute.v2f32(i32 immarg, i32 immarg, i32, i32, i32) #1

; Function Attrs: nocallback nofree nounwind willreturn memory(read)
declare <4 x float> @llvm.nvvm.tex.fetch.v4f32(i32 immarg, i64, i64, float, float, float, i32, float) #2

declare ptr @nv.glv.accesschain._p0_f._p0._v4f.2_i(ptr, <4 x float>, i32, i32)

; Function Attrs: convergent nounwind
declare void @llvm.nvvm.discard.fragment(i1) #3

; Function Attrs: noreturn nounwind
declare void @llvm.nvvm.exit() #4

; Function Attrs: nocallback nofree nosync nounwind speculatable willreturn memory(none)
declare float @llvm.nvvm.fmax.ftz.f32(float, float) #5

; Function Attrs: nounwind
declare void @llvm.nvvm.write.render.target.comp.f32(i32 immarg, i8 immarg, float) #6

declare ptr @nv.glv.globalvaraddrspacecastglv.shadow.o(ptr addrspace(5))

attributes #0 = { noinline }
attributes #1 = { nounwind memory(read) }
attributes #2 = { nocallback nofree nounwind willreturn memory(read) }
attributes #3 = { convergent nounwind }
attributes #4 = { noreturn nounwind }
attributes #5 = { nocallback nofree nosync nounwind speculatable willreturn memory(none) }
attributes #6 = { nounwind }

!nvvm.annotations = !{!0}

!0 = !{ptr @main_4, !"attribute_properties", !1}
!1 = !{!2}
!2 = !{i32 19, i32 4, i32 1}
