; ModuleID = '/tmp/corpus/tri.vert.bc'
source_filename = "SPIR-V"
target datalayout = "e-p:64:64:64-p1:64:64:64-p3:32:32:32-p4:32:32:32-p5:32:32:32-i1:8:8-i8:8:8-i16:16:16-i32:32:32-i64:64:64-f32:32:32-f64:64:64-v16:16:16-v32:32:32-v64:64:64-v128:128:128-n32-a:8:8"
target triple = "nvsass-nvidia-spirv"

%gl_PerVertex = type { <4 x float>, float, [1 x float], [1 x float] }

@gl_VertexIndex = internal addrspace(1) global i32 undef
@__id33 = internal addrspace(1) global %gl_PerVertex undef
@glv.shadow.__id33 = internal addrspace(5) global %gl_PerVertex undef

; Function Attrs: noinline
define void @main_4() #0 {
BB-5:
  %p = alloca <2 x float>, align 8
  %0 = call ptr @nv.glv.globalvaraddrspacecastglv.shadow.__id33(ptr addrspace(5) @glv.shadow.__id33)
  %1 = call i32 @llvm.nvvm.read.attribute.i32(i32 2, i32 1, i32 0, i32 undef, i32 undef)
  %2 = and i32 %1, 1
  %3 = mul i32 %2, 4
  %4 = sub i32 %3, 1
  %5 = sitofp i32 %4 to float
  %6 = call i32 @llvm.nvvm.read.attribute.i32(i32 2, i32 1, i32 0, i32 undef, i32 undef)
  %7 = and i32 %6, 2
  %8 = mul i32 %7, 2
  %9 = sub i32 %8, 1
  %10 = sitofp i32 %9 to float
  %11 = insertelement <2 x float> undef, float %5, i32 0
  %12 = insertelement <2 x float> %11, float %10, i32 1
  store <2 x float> %12, ptr %p, align 8
  %13 = load <2 x float>, ptr %p, align 8
  %14 = extractelement <2 x float> %13, i32 0
  %15 = extractelement <2 x float> %13, i32 1
  %16 = insertelement <4 x float> undef, float %14, i32 0
  %17 = insertelement <4 x float> %16, float %15, i32 1
  %18 = insertelement <4 x float> %17, float 0.000000e+00, i32 2
  %19 = insertelement <4 x float> %18, float 1.000000e+00, i32 3
  %20 = call ptr addrspace(1) @nv.glv.accesschain._p1_v4f._p1.gl_PerVertex.2_i(ptr addrspace(1) @__id33, %gl_PerVertex undef, i32 0, i32 0)
  call void @llvm.nvvm.write.attribute.v4f32(i32 0, i32 0, i32 0, i32 undef, i32 undef, <4 x float> %19)
  %21 = call ptr @nv.glv.accesschain._p0_v4f._p0.gl_PerVertex.2_i(ptr %0, %gl_PerVertex undef, i32 0, i32 0)
  store <4 x float> %19, ptr %21, align 16
  ret void
}

; Function Attrs: nounwind memory(read)
declare i32 @llvm.nvvm.read.attribute.i32(i32 immarg, i32 immarg, i32, i32, i32) #1

declare ptr addrspace(1) @nv.glv.accesschain._p1_v4f._p1.gl_PerVertex.2_i(ptr addrspace(1), %gl_PerVertex, i32, i32)

; Function Attrs: nounwind
declare void @llvm.nvvm.write.attribute.v4f32(i32 immarg, i32, i32, i32, i32, <4 x float>) #2

declare ptr @nv.glv.globalvaraddrspacecastglv.shadow.__id33(ptr addrspace(5))

declare ptr @nv.glv.accesschain._p0_v4f._p0.gl_PerVertex.2_i(ptr, %gl_PerVertex, i32, i32)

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
