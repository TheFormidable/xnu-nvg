; ModuleID = '/tmp/corpus/task.task.bc'
source_filename = "SPIR-V"
target datalayout = "e-p:64:64:64-p1:64:64:64-p3:32:32:32-p4:32:32:32-p5:32:32:32-i1:8:8-i8:8:8-i16:16:16-i32:32:32-i64:64:64-f32:32:32-f64:64:64-v16:16:16-v32:32:32-v64:64:64-v128:128:128-n32-a:8:8"
target triple = "nvsass-nvidia-spirv"

@payload = internal addrspace(3) global i32 undef
@gl_WorkGroupID = internal addrspace(1) global <3 x i32> undef
@glv.shadow.gl_NumWorkGroups = internal addrspace(5) global <3 x i32> undef
@glv.shadow.gl_WorkGroupID = internal addrspace(5) global <3 x i32> undef

; Function Attrs: noinline
define void @main_4() #0 {
BB-5:
  %0 = call ptr @nv.glv.globalvaraddrspacecastglv.shadow.gl_NumWorkGroups(ptr addrspace(5) @glv.shadow.gl_NumWorkGroups)
  %1 = call ptr @nv.glv.globalvaraddrspacecastglv.shadow.gl_WorkGroupID(ptr addrspace(5) @glv.shadow.gl_WorkGroupID)
  %2 = call i32 @llvm.nvvm.load.constant.i32.i32(i32 0, i32 0, i32 0)
  %3 = call i32 @llvm.nvvm.load.constant.i32.i32(i32 0, i32 0, i32 4)
  %4 = call i32 @llvm.nvvm.load.constant.i32.i32(i32 0, i32 0, i32 8)
  %5 = insertelement <3 x i32> zeroinitializer, i32 %2, i32 0
  %6 = insertelement <3 x i32> %5, i32 %3, i32 1
  %7 = insertelement <3 x i32> %6, i32 %4, i32 2
  store <3 x i32> %7, ptr %0, align 16
  %8 = call i32 @llvm.nvvm.read.sreg.i32(i32 90)
  %9 = insertelement <3 x i32> zeroinitializer, i32 %8, i32 0
  store <3 x i32> %9, ptr %1, align 16
  %10 = call ptr addrspace(1) @nv.glv.accesschain._p1_i._p1._v3i.2_i(ptr addrspace(1) @gl_WorkGroupID, <3 x i32> undef, i32 0, i32 0)
  %11 = load <3 x i32>, ptr %1, align 16
  %12 = extractelement <3 x i32> %11, i32 0
  call void @nv.glv.store_p3_i_i(ptr addrspace(3) @payload, i32 %12, i32 0, i32 2147483647, i32 0, i32 0, i32 undef)
  call void @nv.glv.emitmeshtasksext(i32 1, i32 1, i32 1)
  call void @llvm.nvvm.exit()
  ret void
}

; Function Attrs: nocallback nofree nosync nounwind willreturn memory(none)
declare i32 @llvm.nvvm.load.constant.i32.i32(i32 immarg, i32, i32) #1

declare ptr @nv.glv.globalvaraddrspacecastglv.shadow.gl_NumWorkGroups(ptr addrspace(5))

; Function Attrs: nocallback nofree nosync nounwind willreturn memory(inaccessiblemem: readwrite)
declare noundef i32 @llvm.nvvm.read.sreg.i32(i32 immarg) #2

declare ptr @nv.glv.globalvaraddrspacecastglv.shadow.gl_WorkGroupID(ptr addrspace(5))

declare ptr addrspace(1) @nv.glv.accesschain._p1_i._p1._v3i.2_i(ptr addrspace(1), <3 x i32>, i32, i32)

declare void @nv.glv.store_p3_i_i(ptr addrspace(3), i32, i32, i32, i32, i32, i32)

; Function Attrs: alwaysinline
define internal void @nv.glv.emitmeshtasksext(i32 %0, i32 %1, i32 %2) #3 {
BB-cond:
  %3 = call i32 @llvm.nvvm.read.sreg.i32(i32 12)
  %4 = icmp eq i32 %3, 0
  br i1 %4, label %BB-emit, label %BB-fallThru

BB-emit:                                          ; preds = %BB-cond
  %5 = mul i32 %0, %1
  %6 = mul i32 %5, %2
  call void @llvm.nvvm.write.mesh.task.i32(i32 4, i32 %6)
  call void @llvm.nvvm.write.mesh.task.i32(i32 8, i32 %0)
  call void @llvm.nvvm.write.mesh.task.i32(i32 12, i32 %1)
  call void @llvm.nvvm.write.mesh.task.i32(i32 16, i32 %2)
  br label %BB-fallThru

BB-fallThru:                                      ; preds = %BB-emit, %BB-cond
  ret void
}

; Function Attrs: noreturn nounwind
declare void @llvm.nvvm.exit() #4

; Function Attrs: nounwind
declare void @llvm.nvvm.write.mesh.task.i32(i32, i32) #5

attributes #0 = { noinline }
attributes #1 = { nocallback nofree nosync nounwind willreturn memory(none) }
attributes #2 = { nocallback nofree nosync nounwind willreturn memory(inaccessiblemem: readwrite) }
attributes #3 = { alwaysinline }
attributes #4 = { noreturn nounwind }
attributes #5 = { nounwind }

!nvvm.annotations = !{!0}

!0 = !{ptr @main_4, !"attribute_properties", !1}
!1 = !{!2, !3, !4, !5, !6, !7, !8, !9, !10, !11, !12, !13, !14, !15, !16, !17, !18, !19, !20, !21, !22, !23, !24, !25, !26, !27, !28, !29, !30, !31, !32, !33, !34}
!2 = !{i32 0, i32 3, i32 2}
!3 = !{i32 19, i32 3, i32 2, i32 4, i32 1}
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
