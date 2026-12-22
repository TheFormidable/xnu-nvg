; ModuleID = 'k1-results/m36-curve-20261222/ir/rayBox.bc'
source_filename = "AIR"
target datalayout = "e-p:64:64:64-p1:64:64:64-p3:32:32:32-p4:32:32:32-p5:32:32:32-i1:8:8-i8:8:8-i16:16:16-i32:32:32-i64:64:64-f32:32:32-f64:64:64-v16:16:16-v32:32:32-v64:64:64-v128:128:128-n32-a:8:8"
target triple = "nvsass-nvidia-spirv"

%struct.RTCRayQuery = type { i64, [12 x i32], [3 x float], float, [3 x float], float, i16, i8, i8, i8, i8, i8, i8, float, i32, i32, i32, i32, i32, i32, i32, i32, [3 x float], [3 x float], [3 x float], [3 x float], float, float, float, float, i32, i64, [2 x i32], [2 x i32] }
%NVMTLTable = type { [31 x i64] }
%NVMTLPush = type { i32, i32, i32, i32, i32, i32, i32, i32, i32, i32, i32, i32 }

@nvmtl.rq = internal addrspace(5) global %struct.RTCRayQuery undef
@nvmtl.table = internal addrspace(4) constant %NVMTLTable undef
@nvmtl.push = internal addrspace(4) constant %NVMTLPush undef

; Function Attrs: nounwind
declare ptr @nv.glv.globalvaraddrspacecastnvmtl.rq(ptr addrspace(5)) #0

; Function Attrs: nounwind
declare void @nv_rq_trace(ptr, i16, i16, i64, i16, i8, float, float, float, float, float, float, float, float) #0

; Function Attrs: nounwind
declare i1 @nv_rq_proceed(ptr, i16, i16) #0

; Function Attrs: nounwind
declare i8 @nv_rq_read_candidate_type(ptr, i16) #0

; Function Attrs: nounwind
declare i32 @nv_rq_read_candidate_instance_contribution_to_hit_group_index(ptr, i16) #0

; Function Attrs: nounwind
declare i32 @nv_rq_read_candidate_geometry_idx(ptr, i16) #0

; Function Attrs: nounwind
declare void @nv_rq_commit_nonopaque_triangle_hit(ptr, i16) #0

; Function Attrs: nounwind
declare i8 @nv_rq_read_committed_status(ptr, i16) #0

; Function Attrs: nounwind
declare float @nv_rq_read_committed_ray_tmax(ptr, i16) #0

; Function Attrs: nounwind
declare i32 @nv_rq_read_committed_primitive_idx(ptr, i16) #0

; Function Attrs: nounwind
declare i32 @nv_rq_read_committed_geometry_idx(ptr, i16) #0

; Function Attrs: noinline
define void @main_4() #1 {
entry:
  %0 = call i32 @llvm.nvvm.read.sreg.i32(i32 38)
  %1 = insertelement <3 x i32> undef, i32 %0, i64 0
  %2 = call i32 @llvm.nvvm.read.sreg.i32(i32 39)
  %3 = insertelement <3 x i32> %1, i32 %2, i64 1
  %4 = call i32 @llvm.nvvm.read.sreg.i32(i32 40)
  %5 = insertelement <3 x i32> %3, i32 %4, i64 2
  %6 = call <3 x i32> @nv.glv.adjust_local_id(<3 x i32> %5)
  %7 = call i32 @llvm.nvvm.read.sreg.i32(i32 41)
  %8 = insertelement <3 x i32> undef, i32 %7, i64 0
  %9 = call i32 @llvm.nvvm.read.sreg.i32(i32 42)
  %10 = insertelement <3 x i32> %8, i32 %9, i64 1
  %11 = call i32 @llvm.nvvm.read.sreg.i32(i32 43)
  %12 = insertelement <3 x i32> %10, i32 %11, i64 2
  %13 = call <3 x i32> @nv.glv.adjust_workgroup_size(<3 x i32> %12)
  %14 = call i32 @llvm.nvvm.read.sreg.i32(i32 44)
  %15 = insertelement <3 x i32> undef, i32 %14, i64 0
  %16 = call i32 @llvm.nvvm.read.sreg.i32(i32 45)
  %17 = insertelement <3 x i32> %15, i32 %16, i64 1
  %18 = call i32 @llvm.nvvm.read.sreg.i32(i32 46)
  %19 = insertelement <3 x i32> %17, i32 %18, i64 2
  %20 = call <3 x i32> @nv.glv.adjust_workgroup_id(<3 x i32> %19)
  %21 = call ptr addrspace(4) @nv.glv.accesschain._p4_i64._p4.NVMTLTable.3_i(ptr addrspace(4) @nvmtl.table, %NVMTLTable undef, i32 0, i32 0, i32 0)
  %22 = call i64 @nv.glv.load_i64_p4_i(ptr addrspace(4) %21, i32 0, i32 2147483647, i32 0, i32 0, i32 undef)
  %23 = inttoptr i64 %22 to ptr addrspace(1)
  %24 = call ptr addrspace(4) @nv.glv.accesschain._p4_i64._p4.NVMTLTable.3_i(ptr addrspace(4) @nvmtl.table, %NVMTLTable undef, i32 0, i32 0, i32 1)
  %25 = call i64 @nv.glv.load_i64_p4_i(ptr addrspace(4) %24, i32 0, i32 2147483647, i32 0, i32 0, i32 undef)
  %26 = inttoptr i64 %25 to ptr addrspace(1)
  %27 = call ptr addrspace(4) @nv.glv.accesschain._p4_i64._p4.NVMTLTable.3_i(ptr addrspace(4) @nvmtl.table, %NVMTLTable undef, i32 0, i32 0, i32 2)
  %28 = call i64 @nv.glv.load_i64_p4_i(ptr addrspace(4) %27, i32 0, i32 2147483647, i32 0, i32 0, i32 undef)
  %29 = inttoptr i64 %28 to ptr addrspace(1)
  %30 = call ptr addrspace(4) @nv.glv.accesschain._p4_i._p4.NVMTLPush.2_i(ptr addrspace(4) @nvmtl.push, %NVMTLPush undef, i32 0, i32 3)
  %31 = call i32 @nv.glv.load_i_p4_i(ptr addrspace(4) %30, i32 0, i32 2147483647, i32 0, i32 0, i32 undef)
  %32 = insertelement <3 x i32> undef, i32 %31, i64 0
  %33 = call ptr addrspace(4) @nv.glv.accesschain._p4_i._p4.NVMTLPush.2_i(ptr addrspace(4) @nvmtl.push, %NVMTLPush undef, i32 0, i32 4)
  %34 = call i32 @nv.glv.load_i_p4_i(ptr addrspace(4) %33, i32 0, i32 2147483647, i32 0, i32 0, i32 undef)
  %35 = insertelement <3 x i32> %32, i32 %34, i64 1
  %36 = call ptr addrspace(4) @nv.glv.accesschain._p4_i._p4.NVMTLPush.2_i(ptr addrspace(4) @nvmtl.push, %NVMTLPush undef, i32 0, i32 5)
  %37 = call i32 @nv.glv.load_i_p4_i(ptr addrspace(4) %36, i32 0, i32 2147483647, i32 0, i32 0, i32 undef)
  %38 = insertelement <3 x i32> %35, i32 %37, i64 2
  %39 = mul <3 x i32> %20, %13
  %40 = add <3 x i32> %39, %6
  %41 = add <3 x i32> %40, %38
  %42 = extractelement <3 x i32> %41, i64 0
  %43 = and i32 %42, 1
  %44 = icmp eq i32 %43, 0
  %45 = select fast i1 %44, float 0.000000e+00, float 3.000000e+00
  %46 = insertelement <3 x float> <float poison, float 0.000000e+00, float 1.000000e+00>, float %45, i64 0
  %47 = call ptr @nv.glv.globalvaraddrspacecastnvmtl.rq(ptr addrspace(5) @nvmtl.rq)
  call void @nv_rq_trace(ptr %47, i16 0, i16 2, i64 %22, i16 0, i8 -1, float %45, float 0.000000e+00, float 1.000000e+00, float 0x3F50624DE0000000, float 0.000000e+00, float 0.000000e+00, float -1.000000e+00, float 1.000000e+01)
  br label %rq.head.i

rq.head.i:                                        ; preds = %rq.commit.i, %ift.box.i, %LeafBlock, %entry
  %48 = call i1 @nv_rq_proceed(ptr %47, i16 0, i16 2)
  br i1 %48, label %rq.body.i, label %rq.done.i

rq.body.i:                                        ; preds = %rq.head.i
  %49 = call i8 @nv_rq_read_candidate_type(ptr %47, i16 0)
  %50 = call i32 @nv_rq_read_candidate_instance_contribution_to_hit_group_index(ptr %47, i16 0)
  %51 = and i32 %50, 8388607
  %52 = lshr i32 %50, 23
  %53 = call i32 @nv_rq_read_candidate_geometry_idx(ptr %47, i16 0)
  %54 = mul i32 %52, %53
  %55 = add i32 %51, %54
  %56 = zext i32 %55 to i64
  %57 = shl i64 %56, 3
  %58 = add i64 256, %57
  %59 = add i64 %28, %58
  %60 = inttoptr i64 %59 to ptr addrspace(1)
  %61 = load i64, ptr addrspace(1) %60, align 8
  %62 = icmp eq i8 %49, 0
  br i1 %62, label %ift.tri.i, label %ift.box.i

ift.tri.i:                                        ; preds = %rq.body.i
  br label %LeafBlock

LeafBlock:                                        ; preds = %ift.tri.i
  %.off = add i64 %61, 1
  %SwitchLeaf = icmp ule i64 %.off, 1
  br i1 %SwitchLeaf, label %rq.commit.i, label %rq.head.i

ift.box.i:                                        ; preds = %rq.body.i
  br label %rq.head.i

rq.commit.i:                                      ; preds = %LeafBlock
  call void @nv_rq_commit_nonopaque_triangle_hit(ptr %47, i16 0)
  br label %rq.head.i

rq.done.i:                                        ; preds = %rq.head.i
  %63 = call i8 @nv_rq_read_committed_status(ptr %47, i16 0)
  %64 = zext i8 %63 to i32
  %65 = call float @nv_rq_read_committed_ray_tmax(ptr %47, i16 0)
  %66 = call i32 @nv_rq_read_committed_primitive_idx(ptr %47, i16 0)
  %67 = call i32 @nv_rq_read_committed_geometry_idx(ptr %47, i16 0)
  %68 = icmp eq i32 %64, 2
  br i1 %68, label %69, label %rayBox.exit

69:                                               ; preds = %rq.done.i
  %70 = fadd fast float %65, -1.000000e+00
  %71 = call fast float @llvm.fabs.f32(float %70)
  %72 = fcmp fast olt float %71, 0x3F50624DE0000000
  %73 = zext i1 %72 to i32
  br label %rayBox.exit

rayBox.exit:                                      ; preds = %69, %rq.done.i
  %74 = phi i32 [ 0, %rq.done.i ], [ %73, %69 ]
  %75 = zext i32 %42 to i64
  %76 = getelementptr inbounds i32, ptr addrspace(1) %26, i64 %75
  store i32 %74, ptr addrspace(1) %76, align 4, !tbaa !3, !alias.scope !7, !noalias !10
  ret void
}

; Function Attrs: nounwind
declare ptr addrspace(4) @nv.glv.accesschain._p4_i64._p4.NVMTLTable.3_i(ptr addrspace(4), %NVMTLTable, i32, i32, i32) #0

; Function Attrs: nounwind
declare i64 @nv.glv.load_i64_p4_i(ptr addrspace(4), i32, i32, i32, i32, i32) #0

; Function Attrs: nounwind memory(none)
declare i32 @llvm.nvvm.read.sreg.i32(i32) #2

; Function Attrs: nounwind
declare <3 x i32> @nv.glv.adjust_workgroup_id(<3 x i32>) #0

; Function Attrs: nounwind
declare <3 x i32> @nv.glv.adjust_workgroup_size(<3 x i32>) #0

; Function Attrs: nounwind
declare <3 x i32> @nv.glv.adjust_local_id(<3 x i32>) #0

; Function Attrs: nounwind
declare ptr addrspace(4) @nv.glv.accesschain._p4_i._p4.NVMTLPush.2_i(ptr addrspace(4), %NVMTLPush, i32, i32) #0

; Function Attrs: nounwind
declare i32 @nv.glv.load_i_p4_i(ptr addrspace(4), i32, i32, i32, i32, i32) #0

; Function Attrs: nocallback nofree nosync nounwind speculatable willreturn memory(none)
declare float @llvm.fabs.f32(float) #3

attributes #0 = { nounwind }
attributes #1 = { noinline }
attributes #2 = { nounwind memory(none) }
attributes #3 = { nocallback nofree nosync nounwind speculatable willreturn memory(none) }

!glvc.epi = !{!0}
!glvc.bindings = !{!1}
!glvc.interfaces = !{!2}

!0 = !{ptr @main_4}
!1 = !{ptr addrspace(4) @nvmtl.table, null, null, ptr addrspace(4) @nvmtl.push, null, null, null, null, null, null, null, null, null, null, null, null}
!2 = !{ptr addrspace(4) @nvmtl.table, ptr addrspace(4) @nvmtl.push}
!3 = !{!4, !4, i64 0}
!4 = !{!"int", !5, i64 0}
!5 = !{!"omnipotent char", !6, i64 0}
!6 = !{!"Simple C++ TBAA"}
!7 = !{!8}
!8 = distinct !{!8, !9, !"air-alias-scope-arg(1)"}
!9 = distinct !{!9, !"air-alias-scopes(rayBox)"}
!10 = !{!11, !12}
!11 = distinct !{!11, !9, !"air-alias-scope-arg(0)"}
!12 = distinct !{!12, !9, !"air-alias-scope-arg(2)"}
