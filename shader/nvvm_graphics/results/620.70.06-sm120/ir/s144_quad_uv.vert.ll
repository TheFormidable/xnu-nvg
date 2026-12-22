; ModuleID = '/tmp/corpus/s144_quad_uv.vert.bc'
source_filename = "SPIR-V"
target datalayout = "e-p:64:64:64-p1:64:64:64-p3:32:32:32-p4:32:32:32-p5:32:32:32-i1:8:8-i8:8:8-i16:16:16-i32:32:32-i64:64:64-f32:32:32-f64:64:64-v16:16:16-v32:32:32-v64:64:64-v128:128:128-n32-a:8:8"
target triple = "nvsass-nvidia-spirv"

%__id11 = type { <4 x float> }

@__id8 = internal addrspace(1) global %__id11 undef
@glv.shadow.__id8 = internal addrspace(5) global %__id11 undef
@__id9 = internal addrspace(1) global i32 undef
@__id10 = internal addrspace(1) global <2 x float> undef
@glv.shadow.__id10 = internal addrspace(5) global <2 x float> undef

; Function Attrs: noinline
define void @__id7_7() #0 {
BB-43:
  %__id45 = alloca [6 x <2 x float>], align 8
  %__id44 = alloca [6 x <4 x float>], align 16
  %0 = call ptr @nv.glv.globalvaraddrspacecastglv.shadow.__id8(ptr addrspace(5) @glv.shadow.__id8)
  %1 = call ptr @nv.glv.globalvaraddrspacecastglv.shadow.__id10(ptr addrspace(5) @glv.shadow.__id10)
  store [6 x <4 x float>] [<4 x float> <float -5.000000e-01, float -5.000000e-01, float 0.000000e+00, float 1.000000e+00>, <4 x float> <float 5.000000e-01, float -5.000000e-01, float 0.000000e+00, float 1.000000e+00>, <4 x float> <float 5.000000e-01, float 5.000000e-01, float 0.000000e+00, float 1.000000e+00>, <4 x float> <float -5.000000e-01, float -5.000000e-01, float 0.000000e+00, float 1.000000e+00>, <4 x float> <float 5.000000e-01, float 5.000000e-01, float 0.000000e+00, float 1.000000e+00>, <4 x float> <float -5.000000e-01, float 5.000000e-01, float 0.000000e+00, float 1.000000e+00>], ptr %__id44, align 16
  store [6 x <2 x float>] [<2 x float> zeroinitializer, <2 x float> <float 1.000000e+00, float 0.000000e+00>, <2 x float> undef, <2 x float> zeroinitializer, <2 x float> undef, <2 x float> <float 0.000000e+00, float 1.000000e+00>], ptr %__id45, align 8
  %2 = call i32 @llvm.nvvm.read.attribute.i32(i32 2, i32 1, i32 0, i32 undef, i32 undef)
  %3 = call ptr @nv.glv.accesschain._p0_v4f._p0._a6_v4f.2_i(ptr %__id44, [6 x <4 x float>] undef, i32 0, i32 %2)
  %4 = load <4 x float>, ptr %3, align 16
  %5 = call ptr addrspace(1) @nv.glv.accesschain._p1_v4f._p1.__id11.2_i(ptr addrspace(1) @__id8, %__id11 undef, i32 0, i32 0)
  call void @llvm.nvvm.write.attribute.v4f32(i32 0, i32 0, i32 0, i32 undef, i32 undef, <4 x float> %4)
  %6 = call ptr @nv.glv.accesschain._p0_v4f._p0.__id11.2_i(ptr %0, %__id11 undef, i32 0, i32 0)
  store <4 x float> %4, ptr %6, align 16
  %7 = call ptr @nv.glv.accesschain._p0_v2f._p0._a6_v2f.2_i(ptr %__id45, [6 x <2 x float>] undef, i32 0, i32 %2)
  %8 = load <2 x float>, ptr %7, align 8
  call void @llvm.nvvm.write.attribute.v2f32(i32 0, i32 19, i32 0, i32 undef, i32 undef, <2 x float> %8)
  store <2 x float> %8, ptr %1, align 8
  ret void
}

; Function Attrs: nounwind memory(read)
declare i32 @llvm.nvvm.read.attribute.i32(i32 immarg, i32 immarg, i32, i32, i32) #1

declare ptr @nv.glv.accesschain._p0_v4f._p0._a6_v4f.2_i(ptr, [6 x <4 x float>], i32, i32)

declare ptr addrspace(1) @nv.glv.accesschain._p1_v4f._p1.__id11.2_i(ptr addrspace(1), %__id11, i32, i32)

; Function Attrs: nounwind
declare void @llvm.nvvm.write.attribute.v4f32(i32 immarg, i32, i32, i32, i32, <4 x float>) #2

declare ptr @nv.glv.globalvaraddrspacecastglv.shadow.__id8(ptr addrspace(5))

declare ptr @nv.glv.accesschain._p0_v4f._p0.__id11.2_i(ptr, %__id11, i32, i32)

declare ptr @nv.glv.accesschain._p0_v2f._p0._a6_v2f.2_i(ptr, [6 x <2 x float>], i32, i32)

; Function Attrs: nounwind
declare void @llvm.nvvm.write.attribute.v2f32(i32 immarg, i32, i32, i32, i32, <2 x float>) #2

declare ptr @nv.glv.globalvaraddrspacecastglv.shadow.__id10(ptr addrspace(5))

attributes #0 = { noinline }
attributes #1 = { nounwind memory(read) }
attributes #2 = { nounwind }

!nvvm.annotations = !{!0}

!0 = !{ptr @__id7_7, !"attribute_properties", !1}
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
