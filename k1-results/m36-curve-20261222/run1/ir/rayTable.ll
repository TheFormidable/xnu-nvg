; ModuleID = 'k1-results/m36-curve-20261222/ir/rayTable.bc'
source_filename = "AIR"
target datalayout = "e-p:64:64:64-p1:64:64:64-p3:32:32:32-p4:32:32:32-p5:32:32:32-i1:8:8-i8:8:8-i16:16:16-i32:32:32-i64:64:64-f32:32:32-f64:64:64-v16:16:16-v32:32:32-v64:64:64-v128:128:128-n32-a:8:8"
target triple = "nvsass-nvidia-spirv"

%struct.RTCRayQuery = type { i64, [12 x i32], [3 x float], float, [3 x float], float, i16, i8, i8, i8, i8, i8, i8, float, i32, i32, i32, i32, i32, i32, i32, i32, [3 x float], [3 x float], [3 x float], [3 x float], float, float, float, float, i32, i64, [2 x i32], [2 x i32] }
%NVMTLTable = type { [31 x i64] }
%NVMTLPush = type { i32, i32, i32, i32, i32, i32, i32, i32, i32, i32, i32, i32 }
%struct.RtPayload = type { i32 }

@nvmtl.rq = internal addrspace(5) global %struct.RTCRayQuery undef
@nvmtl.table = internal addrspace(4) constant %NVMTLTable undef
@nvmtl.push = internal addrspace(4) constant %NVMTLPush undef

; Function Attrs: nocallback nofree nosync nounwind willreturn memory(argmem: readwrite)
declare void @llvm.lifetime.end.p0(i64 immarg, ptr nocapture) #0

; Function Attrs: nocallback nofree nosync nounwind willreturn memory(argmem: readwrite)
declare void @llvm.lifetime.start.p0(i64 immarg, ptr nocapture) #0

; Function Attrs: nounwind
declare ptr @nv.glv.globalvaraddrspacecastnvmtl.rq(ptr addrspace(5)) #1

; Function Attrs: nounwind
declare void @nv_rq_trace(ptr, i16, i16, i64, i16, i8, float, float, float, float, float, float, float, float) #1

; Function Attrs: nounwind
declare i1 @nv_rq_proceed(ptr, i16, i16) #1

; Function Attrs: nounwind
declare i8 @nv_rq_read_candidate_type(ptr, i16) #1

; Function Attrs: nounwind
declare i32 @nv_rq_read_candidate_instance_contribution_to_hit_group_index(ptr, i16) #1

; Function Attrs: nounwind
declare i32 @nv_rq_read_candidate_geometry_idx(ptr, i16) #1

; Function Attrs: nounwind
declare void @nv_rq_commit_nonopaque_triangle_hit(ptr, i16) #1

; Function Attrs: nounwind
declare i8 @nv_rq_read_committed_status(ptr, i16) #1

; Function Attrs: nounwind
declare float @nv_rq_read_committed_ray_tmax(ptr, i16) #1

; Function Attrs: nounwind
declare i32 @nv_rq_read_committed_primitive_idx(ptr, i16) #1

; Function Attrs: nounwind
declare i32 @nv_rq_read_committed_geometry_idx(ptr, i16) #1

; Function Attrs: nounwind
declare float @nv_rq_read_committed_triangle_u(ptr, i16) #1

; Function Attrs: nounwind
declare float @nv_rq_read_committed_triangle_v(ptr, i16) #1

; Function Attrs: nounwind
declare i1 @nv_rq_read_committed_triangle_face(ptr, i16) #1

; Function Attrs: noinline
define void @main_4() #2 {
entry:
  %0 = alloca %struct.RtPayload, align 4
  %.first = getelementptr inbounds %struct.RtPayload, ptr %0, i32 0, i32 0
  %1 = call i32 @llvm.nvvm.read.sreg.i32(i32 38)
  %2 = insertelement <3 x i32> undef, i32 %1, i64 0
  %3 = call i32 @llvm.nvvm.read.sreg.i32(i32 39)
  %4 = insertelement <3 x i32> %2, i32 %3, i64 1
  %5 = call i32 @llvm.nvvm.read.sreg.i32(i32 40)
  %6 = insertelement <3 x i32> %4, i32 %5, i64 2
  %7 = call <3 x i32> @nv.glv.adjust_local_id(<3 x i32> %6)
  %8 = call i32 @llvm.nvvm.read.sreg.i32(i32 41)
  %9 = insertelement <3 x i32> undef, i32 %8, i64 0
  %10 = call i32 @llvm.nvvm.read.sreg.i32(i32 42)
  %11 = insertelement <3 x i32> %9, i32 %10, i64 1
  %12 = call i32 @llvm.nvvm.read.sreg.i32(i32 43)
  %13 = insertelement <3 x i32> %11, i32 %12, i64 2
  %14 = call <3 x i32> @nv.glv.adjust_workgroup_size(<3 x i32> %13)
  %15 = call i32 @llvm.nvvm.read.sreg.i32(i32 44)
  %16 = insertelement <3 x i32> undef, i32 %15, i64 0
  %17 = call i32 @llvm.nvvm.read.sreg.i32(i32 45)
  %18 = insertelement <3 x i32> %16, i32 %17, i64 1
  %19 = call i32 @llvm.nvvm.read.sreg.i32(i32 46)
  %20 = insertelement <3 x i32> %18, i32 %19, i64 2
  %21 = call <3 x i32> @nv.glv.adjust_workgroup_id(<3 x i32> %20)
  %22 = call ptr addrspace(4) @nv.glv.accesschain._p4_i64._p4.NVMTLTable.3_i(ptr addrspace(4) @nvmtl.table, %NVMTLTable undef, i32 0, i32 0, i32 0)
  %23 = call i64 @nv.glv.load_i64_p4_i(ptr addrspace(4) %22, i32 0, i32 2147483647, i32 0, i32 0, i32 undef)
  %24 = inttoptr i64 %23 to ptr addrspace(1)
  %25 = call ptr addrspace(4) @nv.glv.accesschain._p4_i64._p4.NVMTLTable.3_i(ptr addrspace(4) @nvmtl.table, %NVMTLTable undef, i32 0, i32 0, i32 1)
  %26 = call i64 @nv.glv.load_i64_p4_i(ptr addrspace(4) %25, i32 0, i32 2147483647, i32 0, i32 0, i32 undef)
  %27 = inttoptr i64 %26 to ptr addrspace(1)
  %28 = call ptr addrspace(4) @nv.glv.accesschain._p4_i64._p4.NVMTLTable.3_i(ptr addrspace(4) @nvmtl.table, %NVMTLTable undef, i32 0, i32 0, i32 2)
  %29 = call i64 @nv.glv.load_i64_p4_i(ptr addrspace(4) %28, i32 0, i32 2147483647, i32 0, i32 0, i32 undef)
  %30 = inttoptr i64 %29 to ptr addrspace(1)
  %31 = call ptr addrspace(4) @nv.glv.accesschain._p4_i._p4.NVMTLPush.2_i(ptr addrspace(4) @nvmtl.push, %NVMTLPush undef, i32 0, i32 3)
  %32 = call i32 @nv.glv.load_i_p4_i(ptr addrspace(4) %31, i32 0, i32 2147483647, i32 0, i32 0, i32 undef)
  %33 = insertelement <3 x i32> undef, i32 %32, i64 0
  %34 = call ptr addrspace(4) @nv.glv.accesschain._p4_i._p4.NVMTLPush.2_i(ptr addrspace(4) @nvmtl.push, %NVMTLPush undef, i32 0, i32 4)
  %35 = call i32 @nv.glv.load_i_p4_i(ptr addrspace(4) %34, i32 0, i32 2147483647, i32 0, i32 0, i32 undef)
  %36 = insertelement <3 x i32> %33, i32 %35, i64 1
  %37 = call ptr addrspace(4) @nv.glv.accesschain._p4_i._p4.NVMTLPush.2_i(ptr addrspace(4) @nvmtl.push, %NVMTLPush undef, i32 0, i32 5)
  %38 = call i32 @nv.glv.load_i_p4_i(ptr addrspace(4) %37, i32 0, i32 2147483647, i32 0, i32 0, i32 undef)
  %39 = insertelement <3 x i32> %36, i32 %38, i64 2
  %40 = mul <3 x i32> %21, %14
  %41 = add <3 x i32> %40, %7
  %42 = add <3 x i32> %41, %39
  %43 = extractelement <3 x i32> %42, i64 0
  %44 = and i32 %43, 1
  %45 = icmp eq i32 %44, 0
  %46 = select fast i1 %45, float 0.000000e+00, float 3.000000e+00
  %47 = insertelement <3 x float> <float poison, float 0.000000e+00, float 1.000000e+00>, float %46, i64 0
  call void @llvm.lifetime.start.p0(i64 4, ptr nonnull %0) #1
  store i32 0, ptr %.first, align 4
  %48 = call ptr @nv.glv.globalvaraddrspacecastnvmtl.rq(ptr addrspace(5) @nvmtl.rq)
  call void @nv_rq_trace(ptr %48, i16 0, i16 2, i64 %23, i16 0, i8 -1, float %46, float 0.000000e+00, float 1.000000e+00, float 0x3F50624DE0000000, float 0.000000e+00, float 0.000000e+00, float -1.000000e+00, float 1.000000e+01)
  br label %rq.head.i

rq.head.i:                                        ; preds = %rq.commit.i, %ift.box.i, %LeafBlock, %entry
  %49 = call i1 @nv_rq_proceed(ptr %48, i16 0, i16 2)
  br i1 %49, label %rq.body.i, label %rayTable.exit

rq.body.i:                                        ; preds = %rq.head.i
  %50 = call i8 @nv_rq_read_candidate_type(ptr %48, i16 0)
  %51 = call i32 @nv_rq_read_candidate_instance_contribution_to_hit_group_index(ptr %48, i16 0)
  %52 = and i32 %51, 8388607
  %53 = lshr i32 %51, 23
  %54 = call i32 @nv_rq_read_candidate_geometry_idx(ptr %48, i16 0)
  %55 = mul i32 %53, %54
  %56 = add i32 %52, %55
  %57 = zext i32 %56 to i64
  %58 = shl i64 %57, 3
  %59 = add i64 256, %58
  %60 = add i64 %29, %59
  %61 = inttoptr i64 %60 to ptr addrspace(1)
  %62 = load i64, ptr addrspace(1) %61, align 8
  %63 = icmp eq i8 %50, 0
  br i1 %63, label %ift.tri.i, label %ift.box.i

ift.tri.i:                                        ; preds = %rq.body.i
  br label %LeafBlock

LeafBlock:                                        ; preds = %ift.tri.i
  %.off = add i64 %62, 1
  %SwitchLeaf = icmp ule i64 %.off, 1
  br i1 %SwitchLeaf, label %rq.commit.i, label %rq.head.i

ift.box.i:                                        ; preds = %rq.body.i
  br label %rq.head.i

rq.commit.i:                                      ; preds = %LeafBlock
  call void @nv_rq_commit_nonopaque_triangle_hit(ptr %48, i16 0)
  br label %rq.head.i

rayTable.exit:                                    ; preds = %rq.head.i
  %64 = call i8 @nv_rq_read_committed_status(ptr %48, i16 0)
  %65 = zext i8 %64 to i32
  %66 = call float @nv_rq_read_committed_ray_tmax(ptr %48, i16 0)
  %67 = call i32 @nv_rq_read_committed_primitive_idx(ptr %48, i16 0)
  %68 = call i32 @nv_rq_read_committed_geometry_idx(ptr %48, i16 0)
  %69 = call float @nv_rq_read_committed_triangle_u(ptr %48, i16 0)
  %70 = insertelement <2 x float> undef, float %69, i64 0
  %71 = call float @nv_rq_read_committed_triangle_v(ptr %48, i16 0)
  %72 = insertelement <2 x float> %70, float %71, i64 1
  %73 = call i1 @nv_rq_read_committed_triangle_face(ptr %48, i16 0)
  %74 = icmp eq i32 %65, 1
  %75 = zext i1 %74 to i32
  %76 = load i32, ptr %.first, align 4, !tbaa !3
  %77 = icmp eq i32 %76, 0
  %78 = select i1 %77, i32 0, i32 2
  %79 = or i32 %78, %75
  %80 = zext i32 %43 to i64
  %81 = getelementptr inbounds i32, ptr addrspace(1) %27, i64 %80
  store i32 %79, ptr addrspace(1) %81, align 4, !tbaa !8, !alias.scope !9, !noalias !12
  call void @llvm.lifetime.end.p0(i64 4, ptr nonnull %0) #1
  ret void
}

; Function Attrs: nounwind
declare ptr addrspace(4) @nv.glv.accesschain._p4_i64._p4.NVMTLTable.3_i(ptr addrspace(4), %NVMTLTable, i32, i32, i32) #1

; Function Attrs: nounwind
declare i64 @nv.glv.load_i64_p4_i(ptr addrspace(4), i32, i32, i32, i32, i32) #1

; Function Attrs: nounwind memory(none)
declare i32 @llvm.nvvm.read.sreg.i32(i32) #3

; Function Attrs: nounwind
declare <3 x i32> @nv.glv.adjust_workgroup_id(<3 x i32>) #1

; Function Attrs: nounwind
declare <3 x i32> @nv.glv.adjust_workgroup_size(<3 x i32>) #1

; Function Attrs: nounwind
declare <3 x i32> @nv.glv.adjust_local_id(<3 x i32>) #1

; Function Attrs: nounwind
declare ptr addrspace(4) @nv.glv.accesschain._p4_i._p4.NVMTLPush.2_i(ptr addrspace(4), %NVMTLPush, i32, i32) #1

; Function Attrs: nounwind
declare i32 @nv.glv.load_i_p4_i(ptr addrspace(4), i32, i32, i32, i32, i32) #1

attributes #0 = { nocallback nofree nosync nounwind willreturn memory(argmem: readwrite) }
attributes #1 = { nounwind }
attributes #2 = { noinline }
attributes #3 = { nounwind memory(none) }

!glvc.epi = !{!0}
!glvc.bindings = !{!1}
!glvc.interfaces = !{!2}

!0 = !{ptr @main_4}
!1 = !{ptr addrspace(4) @nvmtl.table, null, null, ptr addrspace(4) @nvmtl.push, null, null, null, null, null, null, null, null, null, null, null, null}
!2 = !{ptr addrspace(4) @nvmtl.table, ptr addrspace(4) @nvmtl.push}
!3 = !{!4, !5, i64 0}
!4 = !{!"_ZTS9RtPayload", !5, i64 0}
!5 = !{!"int", !6, i64 0}
!6 = !{!"omnipotent char", !7, i64 0}
!7 = !{!"Simple C++ TBAA"}
!8 = !{!5, !5, i64 0}
!9 = !{!10}
!10 = distinct !{!10, !11, !"air-alias-scope-arg(1)"}
!11 = distinct !{!11, !"air-alias-scopes(rayTable)"}
!12 = !{!13, !14}
!13 = distinct !{!13, !11, !"air-alias-scope-arg(0)"}
!14 = distinct !{!14, !11, !"air-alias-scope-arg(2)"}
