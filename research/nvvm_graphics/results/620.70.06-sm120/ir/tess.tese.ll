; ModuleID = '/tmp/corpus/tess.tese.bc'
source_filename = "SPIR-V"
target datalayout = "e-p:64:64:64-p1:64:64:64-p3:32:32:32-p4:32:32:32-p5:32:32:32-i1:8:8-i8:8:8-i16:16:16-i32:32:32-i64:64:64-f32:32:32-f64:64:64-v16:16:16-v32:32:32-v64:64:64-v128:128:128-n32-a:8:8"
target triple = "nvsass-nvidia-spirv"

%gl_PerVertex = type { <4 x float>, float, [1 x float], [1 x float] }
%gl_PerVertex.0 = type { <4 x float>, float, [1 x float], [1 x float] }

@__id13 = internal addrspace(1) global %gl_PerVertex undef
@glv.shadow.__id13 = internal addrspace(5) global %gl_PerVertex undef
@gl_TessCoord = internal addrspace(1) global <3 x float> undef
@gl_in = internal addrspace(1) global [32 x %gl_PerVertex.0] undef
@oc = internal addrspace(1) global <3 x float> undef
@glv.shadow.oc = internal addrspace(5) global <3 x float> undef
@ic = internal addrspace(1) global [32 x <3 x float>] undef

; Function Attrs: noinline
define void @main_4() #0 {
BB-5:
  %0 = call ptr @nv.glv.globalvaraddrspacecastglv.shadow.__id13(ptr addrspace(5) @glv.shadow.__id13)
  %1 = call ptr @nv.glv.globalvaraddrspacecastglv.shadow.oc(ptr addrspace(5) @glv.shadow.oc)
  %2 = call ptr addrspace(1) @nv.glv.accesschain._p1_f._p1._v3f.2_i(ptr addrspace(1) @gl_TessCoord, <3 x float> undef, i32 0, i32 0)
  %3 = call <2 x float> @llvm.nvvm.read.attribute.v2f32(i32 0, i32 16, i32 0, i32 0, i32 undef)
  %4 = extractelement <2 x float> %3, i32 0
  %5 = extractelement <2 x float> %3, i32 1
  %6 = fsub float 1.000000e+00, %4
  %7 = fsub float %6, %5
  %8 = insertelement <3 x float> undef, float %4, i32 0
  %9 = insertelement <3 x float> %8, float %5, i32 1
  %10 = insertelement <3 x float> %9, float %7, i32 2
  %11 = extractelement <3 x float> %10, i32 0
  %12 = call ptr addrspace(1) @nv.glv.accesschain._p1_v4f._p1._a32gl_PerVertex.0.3_i(ptr addrspace(1) @gl_in, [32 x %gl_PerVertex.0] undef, i32 0, i32 0, i32 0)
  %13 = call <4 x float> @llvm.nvvm.read.attribute.v4f32(i32 0, i32 0, i32 0, i32 0, i32 undef)
  %.splatinsert = insertelement <4 x float> poison, float %11, i64 0
  %.splat = shufflevector <4 x float> %.splatinsert, <4 x float> poison, <4 x i32> zeroinitializer
  %14 = fmul fast <4 x float> %13, %.splat
  %15 = call ptr addrspace(1) @nv.glv.accesschain._p1_f._p1._v3f.2_i(ptr addrspace(1) @gl_TessCoord, <3 x float> undef, i32 0, i32 1)
  %16 = call <2 x float> @llvm.nvvm.read.attribute.v2f32(i32 0, i32 16, i32 0, i32 0, i32 undef)
  %17 = extractelement <2 x float> %16, i32 0
  %18 = extractelement <2 x float> %16, i32 1
  %19 = fsub float 1.000000e+00, %17
  %20 = fsub float %19, %18
  %21 = insertelement <3 x float> undef, float %17, i32 0
  %22 = insertelement <3 x float> %21, float %18, i32 1
  %23 = insertelement <3 x float> %22, float %20, i32 2
  %24 = extractelement <3 x float> %23, i32 1
  %25 = call ptr addrspace(1) @nv.glv.accesschain._p1_v4f._p1._a32gl_PerVertex.0.3_i(ptr addrspace(1) @gl_in, [32 x %gl_PerVertex.0] undef, i32 0, i32 1, i32 0)
  %26 = call <4 x float> @llvm.nvvm.read.attribute.v4f32(i32 0, i32 0, i32 0, i32 1, i32 undef)
  %.splatinsert1 = insertelement <4 x float> poison, float %24, i64 0
  %.splat2 = shufflevector <4 x float> %.splatinsert1, <4 x float> poison, <4 x i32> zeroinitializer
  %27 = fmul fast <4 x float> %26, %.splat2
  %28 = fadd fast <4 x float> %14, %27
  %29 = call ptr addrspace(1) @nv.glv.accesschain._p1_f._p1._v3f.2_i(ptr addrspace(1) @gl_TessCoord, <3 x float> undef, i32 0, i32 2)
  %30 = call <2 x float> @llvm.nvvm.read.attribute.v2f32(i32 0, i32 16, i32 0, i32 0, i32 undef)
  %31 = extractelement <2 x float> %30, i32 0
  %32 = extractelement <2 x float> %30, i32 1
  %33 = fsub float 1.000000e+00, %31
  %34 = fsub float %33, %32
  %35 = insertelement <3 x float> undef, float %31, i32 0
  %36 = insertelement <3 x float> %35, float %32, i32 1
  %37 = insertelement <3 x float> %36, float %34, i32 2
  %38 = extractelement <3 x float> %37, i32 2
  %39 = call ptr addrspace(1) @nv.glv.accesschain._p1_v4f._p1._a32gl_PerVertex.0.3_i(ptr addrspace(1) @gl_in, [32 x %gl_PerVertex.0] undef, i32 0, i32 2, i32 0)
  %40 = call <4 x float> @llvm.nvvm.read.attribute.v4f32(i32 0, i32 0, i32 0, i32 2, i32 undef)
  %.splatinsert3 = insertelement <4 x float> poison, float %38, i64 0
  %.splat4 = shufflevector <4 x float> %.splatinsert3, <4 x float> poison, <4 x i32> zeroinitializer
  %41 = fmul fast <4 x float> %40, %.splat4
  %42 = fadd fast <4 x float> %28, %41
  %43 = call ptr addrspace(1) @nv.glv.accesschain._p1_v4f._p1.gl_PerVertex.2_i(ptr addrspace(1) @__id13, %gl_PerVertex undef, i32 0, i32 0)
  call void @llvm.nvvm.write.attribute.v4f32(i32 0, i32 0, i32 0, i32 undef, i32 undef, <4 x float> %42)
  %44 = call ptr @nv.glv.accesschain._p0_v4f._p0.gl_PerVertex.2_i(ptr %0, %gl_PerVertex undef, i32 0, i32 0)
  store <4 x float> %42, ptr %44, align 16
  %45 = call ptr addrspace(1) @nv.glv.accesschain._p1_f._p1._v3f.2_i(ptr addrspace(1) @gl_TessCoord, <3 x float> undef, i32 0, i32 0)
  %46 = call <2 x float> @llvm.nvvm.read.attribute.v2f32(i32 0, i32 16, i32 0, i32 0, i32 undef)
  %47 = extractelement <2 x float> %46, i32 0
  %48 = extractelement <2 x float> %46, i32 1
  %49 = fsub float 1.000000e+00, %47
  %50 = fsub float %49, %48
  %51 = insertelement <3 x float> undef, float %47, i32 0
  %52 = insertelement <3 x float> %51, float %48, i32 1
  %53 = insertelement <3 x float> %52, float %50, i32 2
  %54 = extractelement <3 x float> %53, i32 0
  %55 = call ptr addrspace(1) @nv.glv.accesschain._p1_v3f._p1._a32_v3f.2_i(ptr addrspace(1) @ic, [32 x <3 x float>] undef, i32 0, i32 0)
  %56 = call <3 x float> @llvm.nvvm.read.attribute.v3f32(i32 0, i32 19, i32 0, i32 0, i32 undef)
  %.splatinsert5 = insertelement <3 x float> poison, float %54, i64 0
  %.splat6 = shufflevector <3 x float> %.splatinsert5, <3 x float> poison, <3 x i32> zeroinitializer
  %57 = fmul fast <3 x float> %56, %.splat6
  %58 = call ptr addrspace(1) @nv.glv.accesschain._p1_f._p1._v3f.2_i(ptr addrspace(1) @gl_TessCoord, <3 x float> undef, i32 0, i32 1)
  %59 = call <2 x float> @llvm.nvvm.read.attribute.v2f32(i32 0, i32 16, i32 0, i32 0, i32 undef)
  %60 = extractelement <2 x float> %59, i32 0
  %61 = extractelement <2 x float> %59, i32 1
  %62 = fsub float 1.000000e+00, %60
  %63 = fsub float %62, %61
  %64 = insertelement <3 x float> undef, float %60, i32 0
  %65 = insertelement <3 x float> %64, float %61, i32 1
  %66 = insertelement <3 x float> %65, float %63, i32 2
  %67 = extractelement <3 x float> %66, i32 1
  %68 = call ptr addrspace(1) @nv.glv.accesschain._p1_v3f._p1._a32_v3f.2_i(ptr addrspace(1) @ic, [32 x <3 x float>] undef, i32 0, i32 1)
  %69 = call <3 x float> @llvm.nvvm.read.attribute.v3f32(i32 0, i32 19, i32 0, i32 1, i32 undef)
  %.splatinsert7 = insertelement <3 x float> poison, float %67, i64 0
  %.splat8 = shufflevector <3 x float> %.splatinsert7, <3 x float> poison, <3 x i32> zeroinitializer
  %70 = fmul fast <3 x float> %69, %.splat8
  %71 = fadd fast <3 x float> %57, %70
  %72 = call ptr addrspace(1) @nv.glv.accesschain._p1_f._p1._v3f.2_i(ptr addrspace(1) @gl_TessCoord, <3 x float> undef, i32 0, i32 2)
  %73 = call <2 x float> @llvm.nvvm.read.attribute.v2f32(i32 0, i32 16, i32 0, i32 0, i32 undef)
  %74 = extractelement <2 x float> %73, i32 0
  %75 = extractelement <2 x float> %73, i32 1
  %76 = fsub float 1.000000e+00, %74
  %77 = fsub float %76, %75
  %78 = insertelement <3 x float> undef, float %74, i32 0
  %79 = insertelement <3 x float> %78, float %75, i32 1
  %80 = insertelement <3 x float> %79, float %77, i32 2
  %81 = extractelement <3 x float> %80, i32 2
  %82 = call ptr addrspace(1) @nv.glv.accesschain._p1_v3f._p1._a32_v3f.2_i(ptr addrspace(1) @ic, [32 x <3 x float>] undef, i32 0, i32 2)
  %83 = call <3 x float> @llvm.nvvm.read.attribute.v3f32(i32 0, i32 19, i32 0, i32 2, i32 undef)
  %.splatinsert9 = insertelement <3 x float> poison, float %81, i64 0
  %.splat10 = shufflevector <3 x float> %.splatinsert9, <3 x float> poison, <3 x i32> zeroinitializer
  %84 = fmul fast <3 x float> %83, %.splat10
  %85 = fadd fast <3 x float> %71, %84
  call void @llvm.nvvm.write.attribute.v3f32(i32 0, i32 19, i32 0, i32 undef, i32 undef, <3 x float> %85)
  store <3 x float> %85, ptr %1, align 16
  ret void
}

declare ptr addrspace(1) @nv.glv.accesschain._p1_f._p1._v3f.2_i(ptr addrspace(1), <3 x float>, i32, i32)

; Function Attrs: nounwind memory(read)
declare <2 x float> @llvm.nvvm.read.attribute.v2f32(i32 immarg, i32 immarg, i32, i32, i32) #1

declare ptr addrspace(1) @nv.glv.accesschain._p1_v4f._p1._a32gl_PerVertex.0.3_i(ptr addrspace(1), [32 x %gl_PerVertex.0], i32, i32, i32)

; Function Attrs: nounwind memory(read)
declare <4 x float> @llvm.nvvm.read.attribute.v4f32(i32 immarg, i32 immarg, i32, i32, i32) #1

declare ptr addrspace(1) @nv.glv.accesschain._p1_v4f._p1.gl_PerVertex.2_i(ptr addrspace(1), %gl_PerVertex, i32, i32)

; Function Attrs: nounwind
declare void @llvm.nvvm.write.attribute.v4f32(i32 immarg, i32, i32, i32, i32, <4 x float>) #2

declare ptr @nv.glv.globalvaraddrspacecastglv.shadow.__id13(ptr addrspace(5))

declare ptr @nv.glv.accesschain._p0_v4f._p0.gl_PerVertex.2_i(ptr, %gl_PerVertex, i32, i32)

declare ptr addrspace(1) @nv.glv.accesschain._p1_v3f._p1._a32_v3f.2_i(ptr addrspace(1), [32 x <3 x float>], i32, i32)

; Function Attrs: nounwind memory(read)
declare <3 x float> @llvm.nvvm.read.attribute.v3f32(i32 immarg, i32 immarg, i32, i32, i32) #1

; Function Attrs: nounwind
declare void @llvm.nvvm.write.attribute.v3f32(i32 immarg, i32, i32, i32, i32, <3 x float>) #2

declare ptr @nv.glv.globalvaraddrspacecastglv.shadow.oc(ptr addrspace(5))

attributes #0 = { noinline }
attributes #1 = { nounwind memory(read) }
attributes #2 = { nounwind }

!nvvm.annotations = !{!0}

!0 = !{ptr @main_4, !"attribute_properties", !1}
!1 = !{!2, !3, !4, !5, !6, !7, !8, !9, !10, !11, !12, !13, !14, !15, !16, !17, !18, !19, !20, !21, !22, !23, !24, !25, !26, !27, !28, !29, !30, !31, !32, !33, !34}
!2 = !{i32 0, i32 3, i32 2}
!3 = !{i32 19, i32 3, i32 2, i32 4, i32 1, i32 5, i32 1}
!4 = !{i32 20, i32 3, i32 2}
!5 = !{i32 21, i32 3, i32 2}
!6 = !{i32 22, i32 3, i32 2}
!7 = !{i32 23, i32 3, i32 2}
!8 = !{i32 24, i32 3, i32 2}
!9 = !{i32 25, i32 3, i32 2}
!10 = !{i32 26, i32 3, i32 2}
!11 = !{i32 27, i32 3, i32 2}
!12 = !{i32 28, i32 3, i32 2}
!13 = !{i32 29, i32 3, i32 2}
!14 = !{i32 30, i32 3, i32 2}
!15 = !{i32 31, i32 3, i32 2}
!16 = !{i32 32, i32 3, i32 2}
!17 = !{i32 33, i32 3, i32 2}
!18 = !{i32 34, i32 3, i32 2}
!19 = !{i32 35, i32 3, i32 2}
!20 = !{i32 36, i32 3, i32 2}
!21 = !{i32 37, i32 3, i32 2}
!22 = !{i32 38, i32 3, i32 2}
!23 = !{i32 39, i32 3, i32 2}
!24 = !{i32 40, i32 3, i32 2}
!25 = !{i32 41, i32 3, i32 2}
!26 = !{i32 42, i32 3, i32 2}
!27 = !{i32 43, i32 3, i32 2}
!28 = !{i32 44, i32 3, i32 2}
!29 = !{i32 45, i32 3, i32 2}
!30 = !{i32 46, i32 3, i32 2}
!31 = !{i32 47, i32 3, i32 2}
!32 = !{i32 48, i32 3, i32 2}
!33 = !{i32 49, i32 3, i32 2}
!34 = !{i32 50, i32 3, i32 2}
