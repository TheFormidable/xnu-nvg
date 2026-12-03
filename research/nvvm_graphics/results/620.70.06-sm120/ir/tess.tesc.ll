; ModuleID = '/tmp/corpus/tess.tesc.bc'
source_filename = "SPIR-V"
target datalayout = "e-p:64:64:64-p1:64:64:64-p3:32:32:32-p4:32:32:32-p5:32:32:32-i1:8:8-i8:8:8-i16:16:16-i32:32:32-i64:64:64-f32:32:32-f64:64:64-v16:16:16-v32:32:32-v64:64:64-v128:128:128-n32-a:8:8"
target triple = "nvsass-nvidia-spirv"

%gl_PerVertex = type { <4 x float>, float, [1 x float], [1 x float] }
%gl_PerVertex.0 = type { <4 x float>, float, [1 x float], [1 x float] }

@gl_out = internal addrspace(1) global [3 x %gl_PerVertex] undef
@glv.shadow.gl_out = internal addrspace(5) global [3 x %gl_PerVertex] undef
@gl_InvocationID = internal addrspace(1) global i32 undef
@gl_in = internal addrspace(1) global [32 x %gl_PerVertex.0] undef
@oc = internal addrspace(1) global [3 x <3 x float>] undef
@glv.shadow.oc = internal addrspace(5) global [3 x <3 x float>] undef
@ic = internal addrspace(1) global [32 x <3 x float>] undef
@gl_TessLevelOuter = internal addrspace(1) global [4 x float] undef
@glv.shadow.gl_TessLevelOuter = internal addrspace(5) global [4 x float] undef
@gl_TessLevelInner = internal addrspace(1) global [2 x float] undef
@glv.shadow.gl_TessLevelInner = internal addrspace(5) global [2 x float] undef

; Function Attrs: noinline
define void @main_4() #0 {
BB-5:
  %0 = call i32 @llvm.nvvm.read.sreg.i32(i32 25)
  %1 = call i32 @llvm.nvvm.read.sreg.i32(i32 25)
  %2 = call ptr addrspace(1) @nv.glv.accesschain._p1_v4f._p1._a32gl_PerVertex.0.3_i(ptr addrspace(1) @gl_in, [32 x %gl_PerVertex.0] undef, i32 0, i32 %1, i32 0)
  %3 = call <4 x float> @llvm.nvvm.read.attribute.v4f32(i32 0, i32 0, i32 0, i32 %1, i32 undef)
  %4 = call ptr addrspace(1) @nv.glv.accesschain._p1_v4f._p1._a3gl_PerVertex.3_i(ptr addrspace(1) @gl_out, [3 x %gl_PerVertex] undef, i32 0, i32 %0, i32 0)
  call void @llvm.nvvm.write.attribute.v4f32(i32 0, i32 0, i32 0, i32 undef, i32 undef, <4 x float> %3)
  %5 = call i32 @llvm.nvvm.read.sreg.i32(i32 25)
  %6 = call i32 @llvm.nvvm.read.sreg.i32(i32 25)
  %7 = call ptr addrspace(1) @nv.glv.accesschain._p1_v3f._p1._a32_v3f.2_i(ptr addrspace(1) @ic, [32 x <3 x float>] undef, i32 0, i32 %6)
  %8 = call <3 x float> @llvm.nvvm.read.attribute.v3f32(i32 0, i32 19, i32 0, i32 %6, i32 undef)
  %9 = call ptr addrspace(1) @nv.glv.accesschain._p1_v3f._p1._a3_v3f.2_i(ptr addrspace(1) @oc, [3 x <3 x float>] undef, i32 0, i32 %5)
  call void @llvm.nvvm.write.attribute.v3f32(i32 0, i32 19, i32 0, i32 undef, i32 undef, <3 x float> %8)
  %10 = call i32 @llvm.nvvm.read.sreg.i32(i32 25)
  %11 = icmp eq i32 %10, 0
  %12 = zext i1 %11 to i32
  br i1 %11, label %BB-49, label %BB-50

BB-49:                                            ; preds = %BB-5
  %13 = call ptr addrspace(1) @nv.glv.accesschain._p1_f._p1._a4_f.2_i(ptr addrspace(1) @gl_TessLevelOuter, [4 x float] undef, i32 0, i32 0)
  call void @llvm.nvvm.write.tess.outer(i32 0, float 4.000000e+00)
  %14 = call ptr addrspace(1) @nv.glv.accesschain._p1_f._p1._a4_f.2_i(ptr addrspace(1) @gl_TessLevelOuter, [4 x float] undef, i32 0, i32 1)
  call void @llvm.nvvm.write.tess.outer(i32 1, float 4.000000e+00)
  %15 = call ptr addrspace(1) @nv.glv.accesschain._p1_f._p1._a4_f.2_i(ptr addrspace(1) @gl_TessLevelOuter, [4 x float] undef, i32 0, i32 2)
  call void @llvm.nvvm.write.tess.outer(i32 2, float 4.000000e+00)
  %16 = call ptr addrspace(1) @nv.glv.accesschain._p1_f._p1._a2_f.2_i(ptr addrspace(1) @gl_TessLevelInner, [2 x float] undef, i32 0, i32 0)
  call void @llvm.nvvm.write.tess.inner(i32 0, float 4.000000e+00)
  br label %BB-50

BB-50:                                            ; preds = %BB-49, %BB-5
  ret void
}

; Function Attrs: nocallback nofree nosync nounwind willreturn memory(inaccessiblemem: readwrite)
declare noundef i32 @llvm.nvvm.read.sreg.i32(i32 immarg) #1

declare ptr addrspace(1) @nv.glv.accesschain._p1_v4f._p1._a32gl_PerVertex.0.3_i(ptr addrspace(1), [32 x %gl_PerVertex.0], i32, i32, i32)

; Function Attrs: nounwind memory(read)
declare <4 x float> @llvm.nvvm.read.attribute.v4f32(i32 immarg, i32 immarg, i32, i32, i32) #2

declare ptr addrspace(1) @nv.glv.accesschain._p1_v4f._p1._a3gl_PerVertex.3_i(ptr addrspace(1), [3 x %gl_PerVertex], i32, i32, i32)

; Function Attrs: nounwind
declare void @llvm.nvvm.write.attribute.v4f32(i32 immarg, i32, i32, i32, i32, <4 x float>) #3

declare ptr addrspace(1) @nv.glv.accesschain._p1_v3f._p1._a32_v3f.2_i(ptr addrspace(1), [32 x <3 x float>], i32, i32)

; Function Attrs: nounwind memory(read)
declare <3 x float> @llvm.nvvm.read.attribute.v3f32(i32 immarg, i32 immarg, i32, i32, i32) #2

declare ptr addrspace(1) @nv.glv.accesschain._p1_v3f._p1._a3_v3f.2_i(ptr addrspace(1), [3 x <3 x float>], i32, i32)

; Function Attrs: nounwind
declare void @llvm.nvvm.write.attribute.v3f32(i32 immarg, i32, i32, i32, i32, <3 x float>) #3

declare ptr addrspace(1) @nv.glv.accesschain._p1_f._p1._a4_f.2_i(ptr addrspace(1), [4 x float], i32, i32)

; Function Attrs: nounwind
declare void @llvm.nvvm.write.tess.outer(i32, float) #3

declare ptr addrspace(1) @nv.glv.accesschain._p1_f._p1._a2_f.2_i(ptr addrspace(1), [2 x float], i32, i32)

; Function Attrs: nounwind
declare void @llvm.nvvm.write.tess.inner(i32, float) #3

attributes #0 = { noinline }
attributes #1 = { nocallback nofree nosync nounwind willreturn memory(inaccessiblemem: readwrite) }
attributes #2 = { nounwind memory(read) }
attributes #3 = { nounwind }

!nvvm.annotations = !{!0}

!0 = !{ptr @main_4, !"attribute_properties", !1}
!1 = !{!2, !3, !4, !5, !6, !7, !8, !9, !10, !11, !12, !13, !14, !15, !16, !17, !18, !19, !20, !21, !22, !23, !24, !25, !26, !27, !28, !29, !30, !31, !32, !33, !34}
!2 = !{i32 0, i32 3, i32 2}
!3 = !{i32 19, i32 3, i32 2, i32 4, i32 1, i32 5, i32 1}
!4 = !{i32 20, i32 3, i32 2, i32 5, i32 1}
!5 = !{i32 21, i32 3, i32 2, i32 5, i32 1}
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
