; ModuleID = '/tmp/corpus/s144_pbr.vert.bc'
source_filename = "SPIR-V"
target datalayout = "e-p:64:64:64-p1:64:64:64-p3:32:32:32-p4:32:32:32-p5:32:32:32-i1:8:8-i8:8:8-i16:16:16-i32:32:32-i64:64:64-f32:32:32-f64:64:64-v16:16:16-v32:32:32-v64:64:64-v128:128:128-n32-a:8:8"
target triple = "nvsass-nvidia-spirv"

%__id17 = type { <4 x float> }
%__id18 = type { [4 x <4 x float>], <4 x float>, <4 x float>, <4 x float> }

@__id8 = internal addrspace(1) global %__id17 undef
@glv.shadow.__id8 = internal addrspace(5) global %__id17 undef
@__id19 = internal addrspace(4) constant %__id18 undef
@__id9 = internal addrspace(1) global <3 x float> undef
@__id10 = internal addrspace(1) global <3 x float> undef
@__id11 = internal addrspace(1) global <3 x float> undef
@__id12 = internal addrspace(1) global <3 x float> undef
@__id13 = internal addrspace(1) global <3 x float> undef
@glv.shadow.__id13 = internal addrspace(5) global <3 x float> undef
@__id14 = internal addrspace(1) global <3 x float> undef
@glv.shadow.__id14 = internal addrspace(5) global <3 x float> undef
@__id15 = internal addrspace(1) global <3 x float> undef
@glv.shadow.__id15 = internal addrspace(5) global <3 x float> undef
@__id16 = internal addrspace(1) global <3 x float> undef
@glv.shadow.__id16 = internal addrspace(5) global <3 x float> undef

; Function Attrs: noinline
define void @__id7_7() #0 {
BB-33:
  %0 = call ptr @nv.glv.globalvaraddrspacecastglv.shadow.__id8(ptr addrspace(5) @glv.shadow.__id8)
  %1 = call ptr @nv.glv.globalvaraddrspacecastglv.shadow.__id13(ptr addrspace(5) @glv.shadow.__id13)
  %2 = call ptr @nv.glv.globalvaraddrspacecastglv.shadow.__id14(ptr addrspace(5) @glv.shadow.__id14)
  %3 = call ptr @nv.glv.globalvaraddrspacecastglv.shadow.__id15(ptr addrspace(5) @glv.shadow.__id15)
  %4 = call ptr @nv.glv.globalvaraddrspacecastglv.shadow.__id16(ptr addrspace(5) @glv.shadow.__id16)
  %5 = call <3 x float> @llvm.nvvm.read.attribute.v3f32(i32 0, i32 19, i32 0, i32 undef, i32 undef)
  %6 = extractelement <3 x float> %5, i32 0
  %7 = extractelement <3 x float> %5, i32 1
  %8 = extractelement <3 x float> %5, i32 2
  %9 = insertelement <4 x float> undef, float %6, i32 0
  %10 = insertelement <4 x float> %9, float %7, i32 1
  %11 = insertelement <4 x float> %10, float %8, i32 2
  %12 = insertelement <4 x float> %11, float 1.000000e+00, i32 3
  %13 = call ptr addrspace(4) @nv.glv.accesschain._p4_a4_v4f._p4.__id18.2_i(ptr addrspace(4) @__id19, %__id18 undef, i32 0, i32 0)
  %14 = call ptr addrspace(4) @nv.glv.accesschain._p4_v4f._p4.__id18.3_i(ptr addrspace(4) @__id19, %__id18 undef, i32 0, i32 0, i32 0)
  %15 = call <4 x float> @nv.glv.load_v4f_p4_i(ptr addrspace(4) %14, i32 0, i32 2147483647, i32 0, i32 0, i32 undef)
  %16 = insertvalue [4 x <4 x float>] undef, <4 x float> %15, 0
  %17 = call ptr addrspace(4) @nv.glv.accesschain._p4_v4f._p4.__id18.3_i(ptr addrspace(4) @__id19, %__id18 undef, i32 0, i32 0, i32 1)
  %18 = call <4 x float> @nv.glv.load_v4f_p4_i(ptr addrspace(4) %17, i32 0, i32 2147483647, i32 0, i32 0, i32 undef)
  %19 = insertvalue [4 x <4 x float>] %16, <4 x float> %18, 1
  %20 = call ptr addrspace(4) @nv.glv.accesschain._p4_v4f._p4.__id18.3_i(ptr addrspace(4) @__id19, %__id18 undef, i32 0, i32 0, i32 2)
  %21 = call <4 x float> @nv.glv.load_v4f_p4_i(ptr addrspace(4) %20, i32 0, i32 2147483647, i32 0, i32 0, i32 undef)
  %22 = insertvalue [4 x <4 x float>] %19, <4 x float> %21, 2
  %23 = call ptr addrspace(4) @nv.glv.accesschain._p4_v4f._p4.__id18.3_i(ptr addrspace(4) @__id19, %__id18 undef, i32 0, i32 0, i32 3)
  %24 = call <4 x float> @nv.glv.load_v4f_p4_i(ptr addrspace(4) %23, i32 0, i32 2147483647, i32 0, i32 0, i32 undef)
  %25 = insertvalue [4 x <4 x float>] %22, <4 x float> %24, 3
  %26 = call fast <4 x float> @nv.glv.matrixtimesvector_m4x4f_v4f([4 x <4 x float>] %25, <4 x float> %12)
  %27 = call ptr addrspace(1) @nv.glv.accesschain._p1_v4f._p1.__id17.2_i(ptr addrspace(1) @__id8, %__id17 undef, i32 0, i32 0)
  call void @llvm.nvvm.write.attribute.v4f32(i32 0, i32 0, i32 0, i32 undef, i32 undef, <4 x float> %26)
  %28 = call ptr @nv.glv.accesschain._p0_v4f._p0.__id17.2_i(ptr %0, %__id17 undef, i32 0, i32 0)
  store <4 x float> %26, ptr %28, align 16
  call void @llvm.nvvm.write.attribute.v3f32(i32 0, i32 19, i32 0, i32 undef, i32 undef, <3 x float> %5)
  store <3 x float> %5, ptr %1, align 16
  %29 = call <3 x float> @llvm.nvvm.read.attribute.v3f32(i32 0, i32 20, i32 0, i32 undef, i32 undef)
  call void @llvm.nvvm.write.attribute.v3f32(i32 0, i32 20, i32 0, i32 undef, i32 undef, <3 x float> %29)
  store <3 x float> %29, ptr %2, align 16
  %30 = call <3 x float> @llvm.nvvm.read.attribute.v3f32(i32 0, i32 21, i32 0, i32 undef, i32 undef)
  call void @llvm.nvvm.write.attribute.v3f32(i32 0, i32 21, i32 0, i32 undef, i32 undef, <3 x float> %30)
  store <3 x float> %30, ptr %3, align 16
  %31 = call <3 x float> @llvm.nvvm.read.attribute.v3f32(i32 0, i32 22, i32 0, i32 undef, i32 undef)
  call void @llvm.nvvm.write.attribute.v3f32(i32 0, i32 22, i32 0, i32 undef, i32 undef, <3 x float> %31)
  store <3 x float> %31, ptr %4, align 16
  ret void
}

; Function Attrs: nounwind memory(read)
declare <3 x float> @llvm.nvvm.read.attribute.v3f32(i32 immarg, i32 immarg, i32, i32, i32) #1

declare ptr addrspace(4) @nv.glv.accesschain._p4_a4_v4f._p4.__id18.2_i(ptr addrspace(4), %__id18, i32, i32)

declare ptr addrspace(4) @nv.glv.accesschain._p4_v4f._p4.__id18.3_i(ptr addrspace(4), %__id18, i32, i32, i32)

declare <4 x float> @nv.glv.load_v4f_p4_i(ptr addrspace(4), i32, i32, i32, i32, i32)

declare <4 x float> @nv.glv.matrixtimesvector_m4x4f_v4f([4 x <4 x float>], <4 x float>)

declare ptr addrspace(1) @nv.glv.accesschain._p1_v4f._p1.__id17.2_i(ptr addrspace(1), %__id17, i32, i32)

; Function Attrs: nounwind
declare void @llvm.nvvm.write.attribute.v4f32(i32 immarg, i32, i32, i32, i32, <4 x float>) #2

declare ptr @nv.glv.globalvaraddrspacecastglv.shadow.__id8(ptr addrspace(5))

declare ptr @nv.glv.accesschain._p0_v4f._p0.__id17.2_i(ptr, %__id17, i32, i32)

; Function Attrs: nounwind
declare void @llvm.nvvm.write.attribute.v3f32(i32 immarg, i32, i32, i32, i32, <3 x float>) #2

declare ptr @nv.glv.globalvaraddrspacecastglv.shadow.__id13(ptr addrspace(5))

declare ptr @nv.glv.globalvaraddrspacecastglv.shadow.__id14(ptr addrspace(5))

declare ptr @nv.glv.globalvaraddrspacecastglv.shadow.__id15(ptr addrspace(5))

declare ptr @nv.glv.globalvaraddrspacecastglv.shadow.__id16(ptr addrspace(5))

attributes #0 = { noinline }
attributes #1 = { nounwind memory(read) }
attributes #2 = { nounwind }

!nvvm.annotations = !{!0}

!0 = !{ptr @__id7_7, !"attribute_properties", !1}
!1 = !{!2, !3, !4, !5, !6, !7, !8, !9, !10, !11, !12, !13, !14, !15, !16, !17, !18, !19, !20, !21, !22, !23, !24, !25, !26, !27, !28, !29, !30, !31, !32, !33, !34}
!2 = !{i32 0, i32 3, i32 2}
!3 = !{i32 19, i32 3, i32 2, i32 4, i32 1, i32 5, i32 1}
!4 = !{i32 20, i32 3, i32 2, i32 4, i32 1, i32 5, i32 1}
!5 = !{i32 21, i32 3, i32 2, i32 4, i32 1, i32 5, i32 1}
!6 = !{i32 22, i32 3, i32 2, i32 4, i32 1, i32 5, i32 1}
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
