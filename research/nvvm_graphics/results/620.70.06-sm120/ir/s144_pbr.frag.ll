; ModuleID = '/tmp/corpus/s144_pbr.frag.bc'
source_filename = "SPIR-V"
target datalayout = "e-p:64:64:64-p1:64:64:64-p3:32:32:32-p4:32:32:32-p5:32:32:32-i1:8:8-i8:8:8-i16:16:16-i32:32:32-i64:64:64-f32:32:32-f64:64:64-v16:16:16-v32:32:32-v64:64:64-v128:128:128-n32-a:8:8"
target triple = "nvsass-nvidia-spirv"

%__id14 = type { [4 x <4 x float>], <4 x float>, <4 x float>, <4 x float> }

@__id15 = internal addrspace(4) constant %__id14 undef
@__id13 = internal addrspace(1) global <4 x float> undef
@glv.shadow.__id13 = internal addrspace(5) global <4 x float> undef
@__id9 = internal addrspace(1) global <3 x float> undef
@__id10 = internal addrspace(1) global <3 x float> undef
@__id11 = internal addrspace(1) global <3 x float> undef
@__id12 = internal addrspace(1) global <3 x float> undef

; Function Attrs: noinline
define void @__id8_8() #0 {
BB-27:
  %0 = call ptr @nv.glv.globalvaraddrspacecastglv.shadow.__id13(ptr addrspace(5) @glv.shadow.__id13)
  %1 = call <3 x float> @llvm.nvvm.read.attribute.v3f32(i32 0, i32 19, i32 0, i32 undef, i32 undef)
  %2 = call <3 x float> @llvm.nvvm.read.attribute.v3f32(i32 0, i32 20, i32 0, i32 undef, i32 undef)
  %3 = call <3 x float> @llvm.nvvm.read.attribute.v3f32(i32 0, i32 21, i32 0, i32 undef, i32 undef)
  %4 = call <3 x float> @llvm.nvvm.read.attribute.v3f32(i32 0, i32 22, i32 0, i32 undef, i32 undef)
  %5 = extractelement <3 x float> %4, i32 0
  %6 = extractelement <3 x float> %4, i32 1
  %7 = call ptr addrspace(4) @nv.glv.accesschain._p4_v4f._p4.__id14.2_i(ptr addrspace(4) @__id15, %__id14 undef, i32 0, i32 1)
  %8 = call <4 x float> @nv.glv.load_v4f_p4_i(ptr addrspace(4) %7, i32 0, i32 2147483647, i32 0, i32 0, i32 undef)
  %9 = extractelement <4 x float> %8, i32 0
  %10 = extractelement <4 x float> %8, i32 1
  %11 = extractelement <4 x float> %8, i32 2
  %12 = insertelement <3 x float> undef, float %9, i32 0
  %13 = insertelement <3 x float> %12, float %10, i32 1
  %14 = insertelement <3 x float> %13, float %11, i32 2
  %15 = call ptr addrspace(4) @nv.glv.accesschain._p4_v4f._p4.__id14.2_i(ptr addrspace(4) @__id15, %__id14 undef, i32 0, i32 2)
  %16 = call <4 x float> @nv.glv.load_v4f_p4_i(ptr addrspace(4) %15, i32 0, i32 2147483647, i32 0, i32 0, i32 undef)
  %17 = extractelement <4 x float> %16, i32 0
  %18 = extractelement <4 x float> %16, i32 1
  %19 = extractelement <4 x float> %16, i32 2
  %20 = insertelement <3 x float> undef, float %17, i32 0
  %21 = insertelement <3 x float> %20, float %18, i32 1
  %22 = insertelement <3 x float> %21, float %19, i32 2
  %23 = call ptr addrspace(4) @nv.glv.accesschain._p4_v4f._p4.__id14.2_i(ptr addrspace(4) @__id15, %__id14 undef, i32 0, i32 3)
  %24 = call <4 x float> @nv.glv.load_v4f_p4_i(ptr addrspace(4) %23, i32 0, i32 2147483647, i32 0, i32 0, i32 undef)
  %25 = extractelement <4 x float> %24, i32 0
  %26 = extractelement <4 x float> %24, i32 1
  %27 = extractelement <4 x float> %24, i32 2
  %28 = insertelement <3 x float> undef, float %25, i32 0
  %29 = insertelement <3 x float> %28, float %26, i32 1
  %30 = insertelement <3 x float> %29, float %27, i32 2
  %31 = call fast <3 x float> @nv.glv.normalize_v3f(<3 x float> %2)
  %32 = fsub fast <3 x float> %14, %1
  %33 = call fast <3 x float> @nv.glv.normalize_v3f(<3 x float> %32)
  %34 = fsub fast <3 x float> %22, %1
  %35 = call fast <3 x float> @nv.glv.normalize_v3f(<3 x float> %34)
  %36 = fadd fast <3 x float> %33, %35
  %37 = call fast <3 x float> @nv.glv.normalize_v3f(<3 x float> %36)
  %38 = call fast float @nv.glv.dot_v3f_v3f(<3 x float> %31, <3 x float> %35)
  %39 = call fast float @llvm.nvvm.fmax.ftz.f32(float %38, float 0.000000e+00)
  %40 = call fast float @nv.glv.dot_v3f_v3f(<3 x float> %31, <3 x float> %33)
  %41 = call fast float @llvm.nvvm.fmax.ftz.f32(float %40, float 0x3F1A36E2E0000000)
  %42 = call fast float @nv.glv.dot_v3f_v3f(<3 x float> %31, <3 x float> %37)
  %43 = call fast float @llvm.nvvm.fmax.ftz.f32(float %42, float 0.000000e+00)
  %44 = call fast float @nv.glv.dot_v3f_v3f(<3 x float> %33, <3 x float> %37)
  %45 = call fast float @llvm.nvvm.fmax.ftz.f32(float %44, float 0.000000e+00)
  %46 = fmul fast float %6, %6
  %47 = fmul fast float %46, %46
  %48 = fmul fast float %43, %43
  %49 = fsub fast float %47, 1.000000e+00
  %50 = fmul fast float %48, %49
  %51 = fadd fast float %50, 1.000000e+00
  %52 = fmul fast float %51, %51
  %53 = fmul fast float 0x400921FB60000000, %52
  %54 = fdiv fast float %47, %53
  %55 = fadd fast float %6, 1.000000e+00
  %56 = fmul fast float %55, %55
  %57 = fmul fast float %56, 1.250000e-01
  %58 = fsub fast float 1.000000e+00, %57
  %59 = fmul fast float %41, %58
  %60 = fadd fast float %59, %57
  %61 = fdiv fast float %41, %60
  %62 = fmul fast float %39, %58
  %63 = fadd fast float %62, %57
  %64 = fdiv fast float %39, %63
  %65 = fmul fast float %61, %64
  %66 = insertelement <3 x float> undef, float %5, i32 0
  %67 = insertelement <3 x float> %66, float %5, i32 1
  %68 = insertelement <3 x float> %67, float %5, i32 2
  %69 = fsub fast <3 x float> %3, undef
  %70 = fmul fast <3 x float> %68, %69
  %71 = fadd fast <3 x float> undef, %70
  %72 = fsub fast float 1.000000e+00, %45
  %73 = fmul fast float %72, %72
  %74 = fmul fast float %73, %73
  %75 = fmul fast float %74, %72
  %76 = fsub fast <3 x float> undef, %71
  %.splatinsert = insertelement <3 x float> poison, float %75, i64 0
  %.splat = shufflevector <3 x float> %.splatinsert, <3 x float> poison, <3 x i32> zeroinitializer
  %77 = fmul fast <3 x float> %76, %.splat
  %78 = fadd fast <3 x float> %71, %77
  %79 = fmul fast float 4.000000e+00, %41
  %80 = fmul fast float %79, %39
  %81 = fadd fast float %80, 0x3F1A36E2E0000000
  %82 = fmul fast float %54, %65
  %83 = fdiv fast float %82, %81
  %.splatinsert1 = insertelement <3 x float> poison, float %83, i64 0
  %.splat2 = shufflevector <3 x float> %.splatinsert1, <3 x float> poison, <3 x i32> zeroinitializer
  %84 = fmul fast <3 x float> %78, %.splat2
  %85 = fsub fast <3 x float> undef, %78
  %86 = fsub fast float 1.000000e+00, %5
  %.splatinsert3 = insertelement <3 x float> poison, float %86, i64 0
  %.splat4 = shufflevector <3 x float> %.splatinsert3, <3 x float> poison, <3 x i32> zeroinitializer
  %87 = fmul fast <3 x float> %85, %.splat4
  %88 = fmul fast <3 x float> %87, %3
  %89 = fmul fast <3 x float> %88, undef
  %90 = fadd fast <3 x float> %89, %84
  %91 = fmul fast <3 x float> %90, %30
  %.splatinsert5 = insertelement <3 x float> poison, float %39, i64 0
  %.splat6 = shufflevector <3 x float> %.splatinsert5, <3 x float> poison, <3 x i32> zeroinitializer
  %92 = fmul fast <3 x float> %91, %.splat6
  %93 = fmul fast <3 x float> %3, undef
  %94 = fadd fast <3 x float> %92, %93
  %95 = fadd fast <3 x float> %94, undef
  %96 = fdiv fast <3 x float> %94, %95
  %97 = extractelement <3 x float> %96, i32 0
  %98 = extractelement <3 x float> %96, i32 1
  %99 = extractelement <3 x float> %96, i32 2
  %100 = insertelement <4 x float> undef, float %97, i32 0
  %101 = insertelement <4 x float> %100, float %98, i32 1
  %102 = insertelement <4 x float> %101, float %99, i32 2
  %103 = insertelement <4 x float> %102, float 1.000000e+00, i32 3
  store <4 x float> %103, ptr %0, align 16
  ret void
}

; Function Attrs: nounwind memory(read)
declare <3 x float> @llvm.nvvm.read.attribute.v3f32(i32 immarg, i32 immarg, i32, i32, i32) #1

declare ptr addrspace(4) @nv.glv.accesschain._p4_v4f._p4.__id14.2_i(ptr addrspace(4), %__id14, i32, i32)

declare <4 x float> @nv.glv.load_v4f_p4_i(ptr addrspace(4), i32, i32, i32, i32, i32)

declare <3 x float> @nv.glv.normalize_v3f(<3 x float>)

declare float @nv.glv.dot_v3f_v3f(<3 x float>, <3 x float>)

; Function Attrs: nocallback nofree nosync nounwind speculatable willreturn memory(none)
declare float @llvm.nvvm.fmax.ftz.f32(float, float) #2

; Function Attrs: nounwind
declare void @llvm.nvvm.write.render.target.comp.f32(i32 immarg, i8 immarg, float) #3

declare ptr @nv.glv.globalvaraddrspacecastglv.shadow.__id13(ptr addrspace(5))

attributes #0 = { noinline }
attributes #1 = { nounwind memory(read) }
attributes #2 = { nocallback nofree nosync nounwind speculatable willreturn memory(none) }
attributes #3 = { nounwind }

!nvvm.annotations = !{!0}

!0 = !{ptr @__id8_8, !"attribute_properties", !1}
!1 = !{!2, !3, !4, !5}
!2 = !{i32 19, i32 4, i32 1}
!3 = !{i32 20, i32 4, i32 1}
!4 = !{i32 21, i32 4, i32 1}
!5 = !{i32 22, i32 4, i32 1}
