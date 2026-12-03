; ModuleID = '/tmp/corpus/varying.vert.bc'
source_filename = "SPIR-V"
target datalayout = "e-p:64:64:64-p1:64:64:64-p3:32:32:32-p4:32:32:32-p5:32:32:32-i1:8:8-i8:8:8-i16:16:16-i32:32:32-i64:64:64-f32:32:32-f64:64:64-v16:16:16-v32:32:32-v64:64:64-v128:128:128-n32-a:8:8"
target triple = "nvsass-nvidia-spirv"

%gl_PerVertex = type { <4 x float>, float, [1 x float], [1 x float] }

@gl_VertexIndex = internal addrspace(1) global i32 undef
@c = internal addrspace(1) global <3 x float> undef
@glv.shadow.c = internal addrspace(5) global <3 x float> undef
@__id50 = internal addrspace(1) global %gl_PerVertex undef
@glv.shadow.__id50 = internal addrspace(5) global %gl_PerVertex undef

; Function Attrs: noinline
define void @main_4() #0 {
BB-5:
  %p = alloca <2 x float>, align 8
  %0 = call ptr @nv.glv.globalvaraddrspacecastglv.shadow.c(ptr addrspace(5) @glv.shadow.c)
  %1 = call ptr @nv.glv.globalvaraddrspacecastglv.shadow.__id50(ptr addrspace(5) @glv.shadow.__id50)
  %2 = call i32 @llvm.nvvm.read.attribute.i32(i32 2, i32 1, i32 0, i32 undef, i32 undef)
  %3 = and i32 %2, 1
  %4 = mul i32 %3, 4
  %5 = sub i32 %4, 1
  %6 = sitofp i32 %5 to float
  %7 = call i32 @llvm.nvvm.read.attribute.i32(i32 2, i32 1, i32 0, i32 undef, i32 undef)
  %8 = and i32 %7, 2
  %9 = mul i32 %8, 2
  %10 = sub i32 %9, 1
  %11 = sitofp i32 %10 to float
  %12 = insertelement <2 x float> undef, float %6, i32 0
  %13 = insertelement <2 x float> %12, float %11, i32 1
  store <2 x float> %13, ptr %p, align 8
  %14 = call i32 @llvm.nvvm.read.attribute.i32(i32 2, i32 1, i32 0, i32 undef, i32 undef)
  %15 = icmp eq i32 %14, 0
  %16 = zext i1 %15 to i32
  %17 = select i1 %15, float 1.000000e+00, float 0.000000e+00
  %18 = call i32 @llvm.nvvm.read.attribute.i32(i32 2, i32 1, i32 0, i32 undef, i32 undef)
  %19 = icmp eq i32 %18, 1
  %20 = zext i1 %19 to i32
  %21 = select i1 %19, float 1.000000e+00, float 0.000000e+00
  %22 = call i32 @llvm.nvvm.read.attribute.i32(i32 2, i32 1, i32 0, i32 undef, i32 undef)
  %23 = icmp eq i32 %22, 2
  %24 = zext i1 %23 to i32
  %25 = select i1 %23, float 1.000000e+00, float 0.000000e+00
  %26 = insertelement <3 x float> undef, float %17, i32 0
  %27 = insertelement <3 x float> %26, float %21, i32 1
  %28 = insertelement <3 x float> %27, float %25, i32 2
  call void @llvm.nvvm.write.attribute.v3f32(i32 0, i32 19, i32 0, i32 undef, i32 undef, <3 x float> %28)
  store <3 x float> %28, ptr %0, align 16
  %29 = load <2 x float>, ptr %p, align 8
  %30 = extractelement <2 x float> %29, i32 0
  %31 = extractelement <2 x float> %29, i32 1
  %32 = insertelement <4 x float> undef, float %30, i32 0
  %33 = insertelement <4 x float> %32, float %31, i32 1
  %34 = insertelement <4 x float> %33, float 0.000000e+00, i32 2
  %35 = insertelement <4 x float> %34, float 1.000000e+00, i32 3
  %36 = call ptr addrspace(1) @nv.glv.accesschain._p1_v4f._p1.gl_PerVertex.2_i(ptr addrspace(1) @__id50, %gl_PerVertex undef, i32 0, i32 0)
  call void @llvm.nvvm.write.attribute.v4f32(i32 0, i32 0, i32 0, i32 undef, i32 undef, <4 x float> %35)
  %37 = call ptr @nv.glv.accesschain._p0_v4f._p0.gl_PerVertex.2_i(ptr %1, %gl_PerVertex undef, i32 0, i32 0)
  store <4 x float> %35, ptr %37, align 16
  ret void
}

; Function Attrs: nounwind memory(read)
declare i32 @llvm.nvvm.read.attribute.i32(i32 immarg, i32 immarg, i32, i32, i32) #1

; Function Attrs: nounwind
declare void @llvm.nvvm.write.attribute.v3f32(i32 immarg, i32, i32, i32, i32, <3 x float>) #2

declare ptr @nv.glv.globalvaraddrspacecastglv.shadow.c(ptr addrspace(5))

declare ptr addrspace(1) @nv.glv.accesschain._p1_v4f._p1.gl_PerVertex.2_i(ptr addrspace(1), %gl_PerVertex, i32, i32)

; Function Attrs: nounwind
declare void @llvm.nvvm.write.attribute.v4f32(i32 immarg, i32, i32, i32, i32, <4 x float>) #2

declare ptr @nv.glv.globalvaraddrspacecastglv.shadow.__id50(ptr addrspace(5))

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
