; ModuleID = '/tmp/corpus/s144_mvp_tint.vert.bc'
source_filename = "SPIR-V"
target datalayout = "e-p:64:64:64-p1:64:64:64-p3:32:32:32-p4:32:32:32-p5:32:32:32-i1:8:8-i8:8:8-i16:16:16-i32:32:32-i64:64:64-f32:32:32-f64:64:64-v16:16:16-v32:32:32-v64:64:64-v128:128:128-n32-a:8:8"
target triple = "nvsass-nvidia-spirv"

%__id12 = type { <4 x float> }
%__id13 = type { [4 x <4 x float>] }
%__id15 = type { <4 x float> }

@__id8 = internal addrspace(1) global %__id12 undef
@glv.shadow.__id8 = internal addrspace(5) global %__id12 undef
@__id9 = internal addrspace(1) global <3 x float> undef
@__id10 = internal addrspace(1) global <3 x float> undef
@__id11 = internal addrspace(1) global <4 x float> undef
@glv.shadow.__id11 = internal addrspace(5) global <4 x float> undef
@__id14 = internal addrspace(4) constant %__id13 undef
@__id27 = internal addrspace(4) constant %__id15 undef

; Function Attrs: noinline
define void @__id7_7() #0 {
BB-28:
  %0 = call ptr @nv.glv.globalvaraddrspacecastglv.shadow.__id8(ptr addrspace(5) @glv.shadow.__id8)
  %1 = call ptr @nv.glv.globalvaraddrspacecastglv.shadow.__id11(ptr addrspace(5) @glv.shadow.__id11)
  %2 = call <3 x float> @llvm.nvvm.read.attribute.v3f32(i32 0, i32 19, i32 0, i32 undef, i32 undef)
  %3 = extractelement <3 x float> %2, i32 0
  %4 = extractelement <3 x float> %2, i32 1
  %5 = extractelement <3 x float> %2, i32 2
  %6 = insertelement <4 x float> undef, float %3, i32 0
  %7 = insertelement <4 x float> %6, float %4, i32 1
  %8 = insertelement <4 x float> %7, float %5, i32 2
  %9 = insertelement <4 x float> %8, float 1.000000e+00, i32 3
  %10 = call ptr addrspace(4) @nv.glv.accesschain._p4_a4_v4f._p4.__id13.2_i(ptr addrspace(4) @__id14, %__id13 undef, i32 0, i32 0)
  %11 = call ptr addrspace(4) @nv.glv.accesschain._p4_v4f._p4.__id13.3_i(ptr addrspace(4) @__id14, %__id13 undef, i32 0, i32 0, i32 0)
  %12 = call <4 x float> @nv.glv.load_v4f_p4_i(ptr addrspace(4) %11, i32 0, i32 2147483647, i32 0, i32 0, i32 undef)
  %13 = insertvalue [4 x <4 x float>] undef, <4 x float> %12, 0
  %14 = call ptr addrspace(4) @nv.glv.accesschain._p4_v4f._p4.__id13.3_i(ptr addrspace(4) @__id14, %__id13 undef, i32 0, i32 0, i32 1)
  %15 = call <4 x float> @nv.glv.load_v4f_p4_i(ptr addrspace(4) %14, i32 0, i32 2147483647, i32 0, i32 0, i32 undef)
  %16 = insertvalue [4 x <4 x float>] %13, <4 x float> %15, 1
  %17 = call ptr addrspace(4) @nv.glv.accesschain._p4_v4f._p4.__id13.3_i(ptr addrspace(4) @__id14, %__id13 undef, i32 0, i32 0, i32 2)
  %18 = call <4 x float> @nv.glv.load_v4f_p4_i(ptr addrspace(4) %17, i32 0, i32 2147483647, i32 0, i32 0, i32 undef)
  %19 = insertvalue [4 x <4 x float>] %16, <4 x float> %18, 2
  %20 = call ptr addrspace(4) @nv.glv.accesschain._p4_v4f._p4.__id13.3_i(ptr addrspace(4) @__id14, %__id13 undef, i32 0, i32 0, i32 3)
  %21 = call <4 x float> @nv.glv.load_v4f_p4_i(ptr addrspace(4) %20, i32 0, i32 2147483647, i32 0, i32 0, i32 undef)
  %22 = insertvalue [4 x <4 x float>] %19, <4 x float> %21, 3
  %23 = call fast <4 x float> @nv.glv.matrixtimesvector_m4x4f_v4f([4 x <4 x float>] %22, <4 x float> %9)
  %24 = call ptr addrspace(1) @nv.glv.accesschain._p1_v4f._p1.__id12.2_i(ptr addrspace(1) @__id8, %__id12 undef, i32 0, i32 0)
  call void @llvm.nvvm.write.attribute.v4f32(i32 0, i32 0, i32 0, i32 undef, i32 undef, <4 x float> %23)
  %25 = call ptr @nv.glv.accesschain._p0_v4f._p0.__id12.2_i(ptr %0, %__id12 undef, i32 0, i32 0)
  store <4 x float> %23, ptr %25, align 16
  %26 = call <3 x float> @llvm.nvvm.read.attribute.v3f32(i32 0, i32 20, i32 0, i32 undef, i32 undef)
  %27 = extractelement <3 x float> %26, i32 0
  %28 = extractelement <3 x float> %26, i32 1
  %29 = extractelement <3 x float> %26, i32 2
  %30 = insertelement <4 x float> undef, float %27, i32 0
  %31 = insertelement <4 x float> %30, float %28, i32 1
  %32 = insertelement <4 x float> %31, float %29, i32 2
  %33 = insertelement <4 x float> %32, float 1.000000e+00, i32 3
  %34 = call ptr addrspace(4) @nv.glv.accesschain._p4_v4f._p4.__id15.2_i(ptr addrspace(4) @__id27, %__id15 undef, i32 0, i32 0)
  %35 = call <4 x float> @nv.glv.load_v4f_p4_i(ptr addrspace(4) %34, i32 0, i32 2147483647, i32 0, i32 0, i32 undef)
  %36 = fmul fast <4 x float> %33, %35
  call void @llvm.nvvm.write.attribute.v4f32(i32 0, i32 19, i32 0, i32 undef, i32 undef, <4 x float> %36)
  store <4 x float> %36, ptr %1, align 16
  ret void
}

; Function Attrs: nounwind memory(read)
declare <3 x float> @llvm.nvvm.read.attribute.v3f32(i32 immarg, i32 immarg, i32, i32, i32) #1

declare ptr addrspace(4) @nv.glv.accesschain._p4_a4_v4f._p4.__id13.2_i(ptr addrspace(4), %__id13, i32, i32)

declare ptr addrspace(4) @nv.glv.accesschain._p4_v4f._p4.__id13.3_i(ptr addrspace(4), %__id13, i32, i32, i32)

declare <4 x float> @nv.glv.load_v4f_p4_i(ptr addrspace(4), i32, i32, i32, i32, i32)

declare <4 x float> @nv.glv.matrixtimesvector_m4x4f_v4f([4 x <4 x float>], <4 x float>)

declare ptr addrspace(1) @nv.glv.accesschain._p1_v4f._p1.__id12.2_i(ptr addrspace(1), %__id12, i32, i32)

; Function Attrs: nounwind
declare void @llvm.nvvm.write.attribute.v4f32(i32 immarg, i32, i32, i32, i32, <4 x float>) #2

declare ptr @nv.glv.globalvaraddrspacecastglv.shadow.__id8(ptr addrspace(5))

declare ptr @nv.glv.accesschain._p0_v4f._p0.__id12.2_i(ptr, %__id12, i32, i32)

declare ptr addrspace(4) @nv.glv.accesschain._p4_v4f._p4.__id15.2_i(ptr addrspace(4), %__id15, i32, i32)

declare ptr @nv.glv.globalvaraddrspacecastglv.shadow.__id11(ptr addrspace(5))

attributes #0 = { noinline }
attributes #1 = { nounwind memory(read) }
attributes #2 = { nounwind }

!nvvm.annotations = !{!0}

!0 = !{ptr @__id7_7, !"attribute_properties", !1}
!1 = !{!2, !3, !4, !5, !6, !7, !8, !9, !10, !11, !12, !13, !14, !15, !16, !17, !18, !19, !20, !21, !22, !23, !24, !25, !26, !27, !28, !29, !30, !31, !32, !33, !34}
!2 = !{i32 0, i32 3, i32 2}
!3 = !{i32 19, i32 3, i32 2, i32 4, i32 1, i32 5, i32 1}
!4 = !{i32 20, i32 3, i32 2, i32 4, i32 1}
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
