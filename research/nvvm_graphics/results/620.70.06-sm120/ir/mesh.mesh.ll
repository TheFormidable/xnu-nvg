; ModuleID = '/tmp/corpus/mesh.mesh.bc'
source_filename = "SPIR-V"
target datalayout = "e-p:64:64:64-p1:64:64:64-p3:32:32:32-p4:32:32:32-p5:32:32:32-i1:8:8-i8:8:8-i16:16:16-i32:32:32-i64:64:64-f32:32:32-f64:64:64-v16:16:16-v32:32:32-v64:64:64-v128:128:128-n32-a:8:8"
target triple = "nvsass-nvidia-spirv"

%gl_MeshPerVertexEXT = type { <4 x float>, float, [1 x float], [1 x float] }

@gl_LocalInvocationIndex = internal addrspace(1) global i32 undef
@gl_MeshVerticesEXT = internal addrspace(1) global [3 x %gl_MeshPerVertexEXT] undef
@glv.shadow.gl_MeshVerticesEXT = internal addrspace(5) global [3 x %gl_MeshPerVertexEXT] undef
@oc = internal addrspace(1) global [3 x <3 x float>] undef
@glv.shadow.oc = internal addrspace(5) global [3 x <3 x float>] undef
@gl_PrimitiveTriangleIndicesEXT = internal addrspace(1) global [1 x <3 x i32>] undef
@glv.shadow.gl_PrimitiveTriangleIndicesEXT = internal addrspace(5) global [1 x <3 x i32>] undef

; Function Attrs: noinline
define void @main_4() #0 {
BB-5:
  %i = alloca i32, align 4
  call void @nv.glv.setmeshoutputsext(i32 3, i32 1)
  %0 = call i32 @llvm.nvvm.read.sreg.i32(i32 12)
  store i32 %0, ptr %i, align 4
  %1 = load i32, ptr %i, align 4
  %2 = load i32, ptr %i, align 4
  %3 = uitofp i32 %2 to float
  %4 = fsub fast float %3, 1.000000e+00
  %5 = load i32, ptr %i, align 4
  %6 = and i32 %5, 1
  %7 = uitofp i32 %6 to float
  %8 = insertelement <4 x float> undef, float %4, i32 0
  %9 = insertelement <4 x float> %8, float %7, i32 1
  %10 = insertelement <4 x float> %9, float 0.000000e+00, i32 2
  %11 = insertelement <4 x float> %10, float 1.000000e+00, i32 3
  %12 = call ptr addrspace(1) @nv.glv.accesschain._p1_v4f._p1._a3gl_MeshPerVertexEXT.3_i(ptr addrspace(1) @gl_MeshVerticesEXT, [3 x %gl_MeshPerVertexEXT] undef, i32 0, i32 %1, i32 0)
  call void @llvm.nvvm.write.attribute.v4f32(i32 0, i32 0, i32 0, i32 %1, i32 0, <4 x float> %11)
  %13 = load i32, ptr %i, align 4
  %14 = load i32, ptr %i, align 4
  %15 = icmp eq i32 %14, 0
  %16 = zext i1 %15 to i32
  %17 = select i1 %15, float 1.000000e+00, float 0.000000e+00
  %18 = load i32, ptr %i, align 4
  %19 = icmp eq i32 %18, 1
  %20 = zext i1 %19 to i32
  %21 = select i1 %19, float 1.000000e+00, float 0.000000e+00
  %22 = load i32, ptr %i, align 4
  %23 = icmp eq i32 %22, 2
  %24 = zext i1 %23 to i32
  %25 = select i1 %23, float 1.000000e+00, float 0.000000e+00
  %26 = insertelement <3 x float> undef, float %17, i32 0
  %27 = insertelement <3 x float> %26, float %21, i32 1
  %28 = insertelement <3 x float> %27, float %25, i32 2
  %29 = call ptr addrspace(1) @nv.glv.accesschain._p1_v3f._p1._a3_v3f.2_i(ptr addrspace(1) @oc, [3 x <3 x float>] undef, i32 0, i32 %13)
  call void @llvm.nvvm.write.attribute.v3f32(i32 0, i32 19, i32 0, i32 %13, i32 0, <3 x float> %28)
  %30 = load i32, ptr %i, align 4
  %31 = icmp eq i32 %30, 0
  %32 = zext i1 %31 to i32
  br i1 %31, label %BB-57, label %BB-58

BB-57:                                            ; preds = %BB-5
  %33 = call ptr addrspace(1) @nv.glv.accesschain._p1_v3i._p1._a1_v3i.2_i(ptr addrspace(1) @gl_PrimitiveTriangleIndicesEXT, [1 x <3 x i32>] undef, i32 0, i32 0)
  call void @llvm.nvvm.write.mesh.index.i8(i32 4, i8 trunc (<3 x i32> <i32 0, i32 1, i32 2> to i8))
  br label %BB-58

BB-58:                                            ; preds = %BB-57, %BB-5
  ret void
}

; Function Attrs: alwaysinline
define internal void @nv.glv.setmeshoutputsext(i32 %0, i32 %1) #1 {
BB-cond:
  %2 = call i32 @llvm.nvvm.read.sreg.i32(i32 12)
  %3 = icmp eq i32 %2, 0
  br i1 %3, label %BB-emit, label %BB-fallThru

BB-emit:                                          ; preds = %BB-cond
  call void @llvm.nvvm.write.mesh.index.i32(i32 0, i32 %1)
  br label %BB-fallThru

BB-fallThru:                                      ; preds = %BB-emit, %BB-cond
  ret void
}

; Function Attrs: nocallback nofree nosync nounwind willreturn memory(inaccessiblemem: readwrite)
declare noundef i32 @llvm.nvvm.read.sreg.i32(i32 immarg) #2

; Function Attrs: nounwind
declare void @llvm.nvvm.write.mesh.index.i32(i32, i32) #3

declare ptr addrspace(1) @nv.glv.accesschain._p1_v4f._p1._a3gl_MeshPerVertexEXT.3_i(ptr addrspace(1), [3 x %gl_MeshPerVertexEXT], i32, i32, i32)

; Function Attrs: nounwind
declare void @llvm.nvvm.write.attribute.v4f32(i32 immarg, i32, i32, i32, i32, <4 x float>) #3

declare ptr addrspace(1) @nv.glv.accesschain._p1_v3f._p1._a3_v3f.2_i(ptr addrspace(1), [3 x <3 x float>], i32, i32)

; Function Attrs: nounwind
declare void @llvm.nvvm.write.attribute.v3f32(i32 immarg, i32, i32, i32, i32, <3 x float>) #3

declare ptr addrspace(1) @nv.glv.accesschain._p1_v3i._p1._a1_v3i.2_i(ptr addrspace(1), [1 x <3 x i32>], i32, i32)

; Function Attrs: nounwind
declare void @llvm.nvvm.write.mesh.index.i8(i32, i8) #3

attributes #0 = { noinline }
attributes #1 = { alwaysinline }
attributes #2 = { nocallback nofree nosync nounwind willreturn memory(inaccessiblemem: readwrite) }
attributes #3 = { nounwind }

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
