; ModuleID = '/tmp/corpus/instanced_indirect.vert.bc'
source_filename = "SPIR-V"
target datalayout = "e-p:64:64:64-p1:64:64:64-p3:32:32:32-p4:32:32:32-p5:32:32:32-i1:8:8-i8:8:8-i16:16:16-i32:32:32-i64:64:64-f32:32:32-f64:64:64-v16:16:16-v32:32:32-v64:64:64-v128:128:128-n32-a:8:8"
target triple = "nvsass-nvidia-spirv"

%gl_PerVertex = type { <4 x float>, float, [1 x float], [1 x float] }
%UBO = type { [4 x <4 x float>], <4 x float> }
%PC = type { <4 x float> }

@pos = internal addrspace(1) global <3 x float> undef
@inst_offset_scale = internal addrspace(1) global <4 x float> undef
@__id29 = internal addrspace(1) global %gl_PerVertex undef
@glv.shadow.__id29 = internal addrspace(5) global %gl_PerVertex undef
@u = internal addrspace(4) constant %UBO undef
@nrm = internal addrspace(1) global <3 x float> undef
@color = internal addrspace(1) global <3 x float> undef
@glv.shadow.color = internal addrspace(5) global <3 x float> undef
@pc = internal addrspace(4) constant %PC undef
@gl_InstanceIndex = internal addrspace(1) global i32 undef
@gl_DrawID = internal addrspace(1) global i32 undef
@gl_BaseInstance = internal addrspace(1) global i32 undef

; Function Attrs: noinline
define void @main_4() #0 {
BB-5:
  %l = alloca float, align 4
  %p = alloca <3 x float>, align 16
  %0 = call ptr @nv.glv.globalvaraddrspacecastglv.shadow.__id29(ptr addrspace(5) @glv.shadow.__id29)
  %1 = call ptr @nv.glv.globalvaraddrspacecastglv.shadow.color(ptr addrspace(5) @glv.shadow.color)
  %2 = call <3 x float> @llvm.nvvm.read.attribute.v3f32(i32 0, i32 19, i32 0, i32 undef, i32 undef)
  %3 = call ptr addrspace(1) @nv.glv.accesschain._p1_f._p1._v4f.2_i(ptr addrspace(1) @inst_offset_scale, <4 x float> undef, i32 0, i32 3)
  %4 = call <4 x float> @llvm.nvvm.read.attribute.v4f32(i32 0, i32 21, i32 0, i32 undef, i32 undef)
  %5 = extractelement <4 x float> %4, i32 3
  %.splatinsert = insertelement <3 x float> poison, float %5, i64 0
  %.splat = shufflevector <3 x float> %.splatinsert, <3 x float> poison, <3 x i32> zeroinitializer
  %6 = fmul fast <3 x float> %2, %.splat
  %7 = call <4 x float> @llvm.nvvm.read.attribute.v4f32(i32 0, i32 21, i32 0, i32 undef, i32 undef)
  %8 = extractelement <4 x float> %7, i32 0
  %9 = insertelement <3 x float> undef, float %8, i32 0
  %10 = extractelement <4 x float> %7, i32 1
  %11 = insertelement <3 x float> %9, float %10, i32 1
  %12 = extractelement <4 x float> %7, i32 2
  %13 = insertelement <3 x float> %11, float %12, i32 2
  %14 = fadd fast <3 x float> %6, %13
  store <3 x float> %14, ptr %p, align 16
  %15 = call ptr addrspace(4) @nv.glv.accesschain._p4_a4_v4f._p4.UBO.2_i(ptr addrspace(4) @u, %UBO undef, i32 0, i32 0)
  %16 = call ptr addrspace(4) @nv.glv.accesschain._p4_v4f._p4.UBO.3_i(ptr addrspace(4) @u, %UBO undef, i32 0, i32 0, i32 0)
  %17 = call <4 x float> @nv.glv.load_v4f_p4_i(ptr addrspace(4) %16, i32 0, i32 2147483647, i32 0, i32 0, i32 undef)
  %18 = insertvalue [4 x <4 x float>] undef, <4 x float> %17, 0
  %19 = call ptr addrspace(4) @nv.glv.accesschain._p4_v4f._p4.UBO.3_i(ptr addrspace(4) @u, %UBO undef, i32 0, i32 0, i32 1)
  %20 = call <4 x float> @nv.glv.load_v4f_p4_i(ptr addrspace(4) %19, i32 0, i32 2147483647, i32 0, i32 0, i32 undef)
  %21 = insertvalue [4 x <4 x float>] %18, <4 x float> %20, 1
  %22 = call ptr addrspace(4) @nv.glv.accesschain._p4_v4f._p4.UBO.3_i(ptr addrspace(4) @u, %UBO undef, i32 0, i32 0, i32 2)
  %23 = call <4 x float> @nv.glv.load_v4f_p4_i(ptr addrspace(4) %22, i32 0, i32 2147483647, i32 0, i32 0, i32 undef)
  %24 = insertvalue [4 x <4 x float>] %21, <4 x float> %23, 2
  %25 = call ptr addrspace(4) @nv.glv.accesschain._p4_v4f._p4.UBO.3_i(ptr addrspace(4) @u, %UBO undef, i32 0, i32 0, i32 3)
  %26 = call <4 x float> @nv.glv.load_v4f_p4_i(ptr addrspace(4) %25, i32 0, i32 2147483647, i32 0, i32 0, i32 undef)
  %27 = insertvalue [4 x <4 x float>] %24, <4 x float> %26, 3
  %28 = load <3 x float>, ptr %p, align 16
  %29 = extractelement <3 x float> %28, i32 0
  %30 = extractelement <3 x float> %28, i32 1
  %31 = extractelement <3 x float> %28, i32 2
  %32 = insertelement <4 x float> undef, float %29, i32 0
  %33 = insertelement <4 x float> %32, float %30, i32 1
  %34 = insertelement <4 x float> %33, float %31, i32 2
  %35 = insertelement <4 x float> %34, float 1.000000e+00, i32 3
  %36 = call fast <4 x float> @nv.glv.matrixtimesvector_m4x4f_v4f([4 x <4 x float>] %27, <4 x float> %35)
  %37 = call ptr addrspace(1) @nv.glv.accesschain._p1_v4f._p1.gl_PerVertex.2_i(ptr addrspace(1) @__id29, %gl_PerVertex undef, i32 0, i32 0)
  call void @llvm.nvvm.write.attribute.v4f32(i32 0, i32 0, i32 0, i32 undef, i32 undef, <4 x float> %36)
  %38 = call ptr @nv.glv.accesschain._p0_v4f._p0.gl_PerVertex.2_i(ptr %0, %gl_PerVertex undef, i32 0, i32 0)
  store <4 x float> %36, ptr %38, align 16
  %39 = call <3 x float> @llvm.nvvm.read.attribute.v3f32(i32 0, i32 20, i32 0, i32 undef, i32 undef)
  %40 = call fast <3 x float> @nv.glv.normalize_v3f(<3 x float> %39)
  %41 = call ptr addrspace(4) @nv.glv.accesschain._p4_v4f._p4.UBO.2_i(ptr addrspace(4) @u, %UBO undef, i32 0, i32 1)
  %42 = call <4 x float> @nv.glv.load_v4f_p4_i(ptr addrspace(4) %41, i32 0, i32 2147483647, i32 0, i32 0, i32 undef)
  %43 = extractelement <4 x float> %42, i32 0
  %44 = insertelement <3 x float> undef, float %43, i32 0
  %45 = extractelement <4 x float> %42, i32 1
  %46 = insertelement <3 x float> %44, float %45, i32 1
  %47 = extractelement <4 x float> %42, i32 2
  %48 = insertelement <3 x float> %46, float %47, i32 2
  %49 = call fast <3 x float> @nv.glv.normalize_v3f(<3 x float> %48)
  %50 = call fast float @nv.glv.dot_v3f_v3f(<3 x float> %40, <3 x float> %49)
  %51 = call fast float @llvm.nvvm.fmax.ftz.f32(float %50, float 0.000000e+00)
  store float %51, ptr %l, align 4
  %52 = call ptr addrspace(4) @nv.glv.accesschain._p4_v4f._p4.PC.2_i(ptr addrspace(4) @pc, %PC undef, i32 0, i32 0)
  %53 = call <4 x float> @nv.glv.load_v4f_p4_i(ptr addrspace(4) %52, i32 0, i32 2147483647, i32 0, i32 0, i32 undef)
  %54 = extractelement <4 x float> %53, i32 0
  %55 = insertelement <3 x float> undef, float %54, i32 0
  %56 = extractelement <4 x float> %53, i32 1
  %57 = insertelement <3 x float> %55, float %56, i32 1
  %58 = extractelement <4 x float> %53, i32 2
  %59 = insertelement <3 x float> %57, float %58, i32 2
  %60 = load float, ptr %l, align 4
  %61 = fmul fast float 0x3FE99999A0000000, %60
  %62 = fadd fast float 0x3FC99999A0000000, %61
  %.splatinsert1 = insertelement <3 x float> poison, float %62, i64 0
  %.splat2 = shufflevector <3 x float> %.splatinsert1, <3 x float> poison, <3 x i32> zeroinitializer
  %63 = fmul fast <3 x float> %59, %.splat2
  %64 = call i32 @llvm.nvvm.read.attribute.i32(i32 0, i32 3, i32 0, i32 undef, i32 undef)
  %65 = call i32 @llvm.nvvm.load.constant.i32.i32(i32 0, i32 0, i32 4)
  %66 = add i32 %64, %65
  %67 = call i32 @llvm.nvvm.load.constant.i32.i32(i32 0, i32 0, i32 8)
  %68 = add i32 %66, %67
  %69 = call i32 @llvm.nvvm.load.constant.i32.i32(i32 0, i32 0, i32 4)
  %70 = add i32 %68, %69
  %71 = sitofp i32 %70 to float
  %72 = fmul fast float 0x3F847AE140000000, %71
  %73 = fadd fast float 1.000000e+00, %72
  %.splatinsert3 = insertelement <3 x float> poison, float %73, i64 0
  %.splat4 = shufflevector <3 x float> %.splatinsert3, <3 x float> poison, <3 x i32> zeroinitializer
  %74 = fmul fast <3 x float> %63, %.splat4
  call void @llvm.nvvm.write.attribute.v3f32(i32 0, i32 19, i32 0, i32 undef, i32 undef, <3 x float> %74)
  store <3 x float> %74, ptr %1, align 16
  ret void
}

; Function Attrs: nounwind memory(read)
declare <3 x float> @llvm.nvvm.read.attribute.v3f32(i32 immarg, i32 immarg, i32, i32, i32) #1

declare ptr addrspace(1) @nv.glv.accesschain._p1_f._p1._v4f.2_i(ptr addrspace(1), <4 x float>, i32, i32)

; Function Attrs: nounwind memory(read)
declare <4 x float> @llvm.nvvm.read.attribute.v4f32(i32 immarg, i32 immarg, i32, i32, i32) #1

declare ptr addrspace(4) @nv.glv.accesschain._p4_a4_v4f._p4.UBO.2_i(ptr addrspace(4), %UBO, i32, i32)

declare ptr addrspace(4) @nv.glv.accesschain._p4_v4f._p4.UBO.3_i(ptr addrspace(4), %UBO, i32, i32, i32)

declare <4 x float> @nv.glv.load_v4f_p4_i(ptr addrspace(4), i32, i32, i32, i32, i32)

declare <4 x float> @nv.glv.matrixtimesvector_m4x4f_v4f([4 x <4 x float>], <4 x float>)

declare ptr addrspace(1) @nv.glv.accesschain._p1_v4f._p1.gl_PerVertex.2_i(ptr addrspace(1), %gl_PerVertex, i32, i32)

; Function Attrs: nounwind
declare void @llvm.nvvm.write.attribute.v4f32(i32 immarg, i32, i32, i32, i32, <4 x float>) #2

declare ptr @nv.glv.globalvaraddrspacecastglv.shadow.__id29(ptr addrspace(5))

declare ptr @nv.glv.accesschain._p0_v4f._p0.gl_PerVertex.2_i(ptr, %gl_PerVertex, i32, i32)

declare <3 x float> @nv.glv.normalize_v3f(<3 x float>)

declare ptr addrspace(4) @nv.glv.accesschain._p4_v4f._p4.UBO.2_i(ptr addrspace(4), %UBO, i32, i32)

declare float @nv.glv.dot_v3f_v3f(<3 x float>, <3 x float>)

; Function Attrs: nocallback nofree nosync nounwind speculatable willreturn memory(none)
declare float @llvm.nvvm.fmax.ftz.f32(float, float) #3

declare ptr addrspace(4) @nv.glv.accesschain._p4_v4f._p4.PC.2_i(ptr addrspace(4), %PC, i32, i32)

; Function Attrs: nounwind memory(read)
declare i32 @llvm.nvvm.read.attribute.i32(i32 immarg, i32 immarg, i32, i32, i32) #1

; Function Attrs: nocallback nofree nosync nounwind willreturn memory(none)
declare i32 @llvm.nvvm.load.constant.i32.i32(i32 immarg, i32, i32) #4

; Function Attrs: nounwind
declare void @llvm.nvvm.write.attribute.v3f32(i32 immarg, i32, i32, i32, i32, <3 x float>) #2

declare ptr @nv.glv.globalvaraddrspacecastglv.shadow.color(ptr addrspace(5))

attributes #0 = { noinline }
attributes #1 = { nounwind memory(read) }
attributes #2 = { nounwind }
attributes #3 = { nocallback nofree nosync nounwind speculatable willreturn memory(none) }
attributes #4 = { nocallback nofree nosync nounwind willreturn memory(none) }

!nvvm.annotations = !{!0}

!0 = !{ptr @main_4, !"attribute_properties", !1}
!1 = !{!2, !3, !4, !5, !6, !7, !8, !9, !10, !11, !12, !13, !14, !15, !16, !17, !18, !19, !20, !21, !22, !23, !24, !25, !26, !27, !28, !29, !30, !31, !32, !33, !34}
!2 = !{i32 0, i32 3, i32 2}
!3 = !{i32 19, i32 3, i32 2, i32 4, i32 1, i32 5, i32 1}
!4 = !{i32 20, i32 3, i32 2, i32 4, i32 1}
!5 = !{i32 21, i32 3, i32 2, i32 4, i32 1}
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
