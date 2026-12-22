; ModuleID = '/tmp/corpus/s144_instanced_lit.vert.bc'
source_filename = "SPIR-V"
target datalayout = "e-p:64:64:64-p1:64:64:64-p3:32:32:32-p4:32:32:32-p5:32:32:32-i1:8:8-i8:8:8-i16:16:16-i32:32:32-i64:64:64-f32:32:32-f64:64:64-v16:16:16-v32:32:32-v64:64:64-v128:128:128-n32-a:8:8"
target triple = "nvsass-nvidia-spirv"

%__id15 = type { <4 x float> }
%__id16 = type { [4 x <4 x float>], <4 x float> }

@__id9 = internal addrspace(1) global %__id15 undef
@glv.shadow.__id9 = internal addrspace(5) global %__id15 undef
@__id10 = internal addrspace(1) global <3 x float> undef
@__id11 = internal addrspace(1) global <3 x float> undef
@__id12 = internal addrspace(1) global <3 x float> undef
@__id13 = internal addrspace(1) global <3 x float> undef
@__id14 = internal addrspace(1) global <4 x float> undef
@glv.shadow.__id14 = internal addrspace(5) global <4 x float> undef
@__id17 = internal addrspace(4) constant %__id16 undef

; Function Attrs: noinline
define void @__id8_8() #0 {
BB-32:
  %0 = call ptr @nv.glv.globalvaraddrspacecastglv.shadow.__id9(ptr addrspace(5) @glv.shadow.__id9)
  %1 = call ptr @nv.glv.globalvaraddrspacecastglv.shadow.__id14(ptr addrspace(5) @glv.shadow.__id14)
  %2 = call <3 x float> @llvm.nvvm.read.attribute.v3f32(i32 0, i32 19, i32 0, i32 undef, i32 undef)
  %3 = call <3 x float> @llvm.nvvm.read.attribute.v3f32(i32 0, i32 21, i32 0, i32 undef, i32 undef)
  %4 = fadd fast <3 x float> %2, %3
  %5 = extractelement <3 x float> %4, i32 0
  %6 = extractelement <3 x float> %4, i32 1
  %7 = extractelement <3 x float> %4, i32 2
  %8 = insertelement <4 x float> undef, float %5, i32 0
  %9 = insertelement <4 x float> %8, float %6, i32 1
  %10 = insertelement <4 x float> %9, float %7, i32 2
  %11 = insertelement <4 x float> %10, float 1.000000e+00, i32 3
  %12 = call ptr addrspace(4) @nv.glv.accesschain._p4_a4_v4f._p4.__id16.2_i(ptr addrspace(4) @__id17, %__id16 undef, i32 0, i32 0)
  %13 = call ptr addrspace(4) @nv.glv.accesschain._p4_v4f._p4.__id16.3_i(ptr addrspace(4) @__id17, %__id16 undef, i32 0, i32 0, i32 0)
  %14 = call <4 x float> @nv.glv.load_v4f_p4_i(ptr addrspace(4) %13, i32 0, i32 2147483647, i32 0, i32 0, i32 undef)
  %15 = insertvalue [4 x <4 x float>] undef, <4 x float> %14, 0
  %16 = call ptr addrspace(4) @nv.glv.accesschain._p4_v4f._p4.__id16.3_i(ptr addrspace(4) @__id17, %__id16 undef, i32 0, i32 0, i32 1)
  %17 = call <4 x float> @nv.glv.load_v4f_p4_i(ptr addrspace(4) %16, i32 0, i32 2147483647, i32 0, i32 0, i32 undef)
  %18 = insertvalue [4 x <4 x float>] %15, <4 x float> %17, 1
  %19 = call ptr addrspace(4) @nv.glv.accesschain._p4_v4f._p4.__id16.3_i(ptr addrspace(4) @__id17, %__id16 undef, i32 0, i32 0, i32 2)
  %20 = call <4 x float> @nv.glv.load_v4f_p4_i(ptr addrspace(4) %19, i32 0, i32 2147483647, i32 0, i32 0, i32 undef)
  %21 = insertvalue [4 x <4 x float>] %18, <4 x float> %20, 2
  %22 = call ptr addrspace(4) @nv.glv.accesschain._p4_v4f._p4.__id16.3_i(ptr addrspace(4) @__id17, %__id16 undef, i32 0, i32 0, i32 3)
  %23 = call <4 x float> @nv.glv.load_v4f_p4_i(ptr addrspace(4) %22, i32 0, i32 2147483647, i32 0, i32 0, i32 undef)
  %24 = insertvalue [4 x <4 x float>] %21, <4 x float> %23, 3
  %25 = call fast <4 x float> @nv.glv.matrixtimesvector_m4x4f_v4f([4 x <4 x float>] %24, <4 x float> %11)
  %26 = call ptr addrspace(1) @nv.glv.accesschain._p1_v4f._p1.__id15.2_i(ptr addrspace(1) @__id9, %__id15 undef, i32 0, i32 0)
  call void @llvm.nvvm.write.attribute.v4f32(i32 0, i32 0, i32 0, i32 undef, i32 undef, <4 x float> %25)
  %27 = call ptr @nv.glv.accesschain._p0_v4f._p0.__id15.2_i(ptr %0, %__id15 undef, i32 0, i32 0)
  store <4 x float> %25, ptr %27, align 16
  %28 = call ptr addrspace(4) @nv.glv.accesschain._p4_v4f._p4.__id16.2_i(ptr addrspace(4) @__id17, %__id16 undef, i32 0, i32 1)
  %29 = call <4 x float> @nv.glv.load_v4f_p4_i(ptr addrspace(4) %28, i32 0, i32 2147483647, i32 0, i32 0, i32 undef)
  %30 = extractelement <4 x float> %29, i32 0
  %31 = extractelement <4 x float> %29, i32 1
  %32 = extractelement <4 x float> %29, i32 2
  %33 = insertelement <3 x float> undef, float %30, i32 0
  %34 = insertelement <3 x float> %33, float %31, i32 1
  %35 = insertelement <3 x float> %34, float %32, i32 2
  %36 = call <3 x float> @llvm.nvvm.read.attribute.v3f32(i32 0, i32 20, i32 0, i32 undef, i32 undef)
  %37 = call fast float @nv.glv.dot_v3f_v3f(<3 x float> %36, <3 x float> %35)
  %38 = call fast float @llvm.nvvm.fmax.ftz.f32(float %37, float 0.000000e+00)
  %39 = fmul fast float %38, 7.500000e-01
  %40 = fadd fast float %39, 2.500000e-01
  %41 = call <3 x float> @llvm.nvvm.read.attribute.v3f32(i32 0, i32 22, i32 0, i32 undef, i32 undef)
  %.splatinsert = insertelement <3 x float> poison, float %40, i64 0
  %.splat = shufflevector <3 x float> %.splatinsert, <3 x float> poison, <3 x i32> zeroinitializer
  %42 = fmul fast <3 x float> %41, %.splat
  %43 = extractelement <3 x float> %42, i32 0
  %44 = extractelement <3 x float> %42, i32 1
  %45 = extractelement <3 x float> %42, i32 2
  %46 = insertelement <4 x float> undef, float %43, i32 0
  %47 = insertelement <4 x float> %46, float %44, i32 1
  %48 = insertelement <4 x float> %47, float %45, i32 2
  %49 = insertelement <4 x float> %48, float 1.000000e+00, i32 3
  call void @llvm.nvvm.write.attribute.v4f32(i32 0, i32 19, i32 0, i32 undef, i32 undef, <4 x float> %49)
  store <4 x float> %49, ptr %1, align 16
  ret void
}

; Function Attrs: nounwind memory(read)
declare <3 x float> @llvm.nvvm.read.attribute.v3f32(i32 immarg, i32 immarg, i32, i32, i32) #1

declare ptr addrspace(4) @nv.glv.accesschain._p4_a4_v4f._p4.__id16.2_i(ptr addrspace(4), %__id16, i32, i32)

declare ptr addrspace(4) @nv.glv.accesschain._p4_v4f._p4.__id16.3_i(ptr addrspace(4), %__id16, i32, i32, i32)

declare <4 x float> @nv.glv.load_v4f_p4_i(ptr addrspace(4), i32, i32, i32, i32, i32)

declare <4 x float> @nv.glv.matrixtimesvector_m4x4f_v4f([4 x <4 x float>], <4 x float>)

declare ptr addrspace(1) @nv.glv.accesschain._p1_v4f._p1.__id15.2_i(ptr addrspace(1), %__id15, i32, i32)

; Function Attrs: nounwind
declare void @llvm.nvvm.write.attribute.v4f32(i32 immarg, i32, i32, i32, i32, <4 x float>) #2

declare ptr @nv.glv.globalvaraddrspacecastglv.shadow.__id9(ptr addrspace(5))

declare ptr @nv.glv.accesschain._p0_v4f._p0.__id15.2_i(ptr, %__id15, i32, i32)

declare ptr addrspace(4) @nv.glv.accesschain._p4_v4f._p4.__id16.2_i(ptr addrspace(4), %__id16, i32, i32)

declare float @nv.glv.dot_v3f_v3f(<3 x float>, <3 x float>)

; Function Attrs: nocallback nofree nosync nounwind speculatable willreturn memory(none)
declare float @llvm.nvvm.fmax.ftz.f32(float, float) #3

declare ptr @nv.glv.globalvaraddrspacecastglv.shadow.__id14(ptr addrspace(5))

attributes #0 = { noinline }
attributes #1 = { nounwind memory(read) }
attributes #2 = { nounwind }
attributes #3 = { nocallback nofree nosync nounwind speculatable willreturn memory(none) }

!nvvm.annotations = !{!0}

!0 = !{ptr @__id8_8, !"attribute_properties", !1}
!1 = !{!2, !3, !4, !5, !6, !7, !8, !9, !10, !11, !12, !13, !14, !15, !16, !17, !18, !19, !20, !21, !22, !23, !24, !25, !26, !27, !28, !29, !30, !31, !32, !33, !34}
!2 = !{i32 0, i32 3, i32 2}
!3 = !{i32 19, i32 3, i32 2, i32 4, i32 1, i32 5, i32 1}
!4 = !{i32 20, i32 3, i32 2, i32 4, i32 1}
!5 = !{i32 21, i32 3, i32 2, i32 4, i32 1}
!6 = !{i32 22, i32 3, i32 2, i32 4, i32 1}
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
