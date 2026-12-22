; ModuleID = 'k1-results/m36-curve-20261222/ir/rayOracle.bc'
source_filename = "AIR"
target datalayout = "e-p:64:64:64-p1:64:64:64-p3:32:32:32-p4:32:32:32-p5:32:32:32-i1:8:8-i8:8:8-i16:16:16-i32:32:32-i64:64:64-f32:32:32-f64:64:64-v16:16:16-v32:32:32-v64:64:64-v128:128:128-n32-a:8:8"
target triple = "nvsass-nvidia-spirv"

%NVMTLTable = type { [31 x i64] }
%NVMTLPush = type { i32, i32, i32, i32, i32, i32, i32, i32, i32, i32, i32, i32 }
%struct.RTCRayQuery = type { i64, [12 x i32], [3 x float], float, [3 x float], float, i16, i8, i8, i8, i8, i8, i8, float, i32, i32, i32, i32, i32, i32, i32, i32, [3 x float], [3 x float], [3 x float], [3 x float], float, float, float, float, i32, i64, [2 x i32], [2 x i32] }

@nvmtl.table = internal addrspace(4) constant %NVMTLTable undef
@nvmtl.push = internal addrspace(4) constant %NVMTLPush undef
@nvmtl.rq = internal addrspace(5) global %struct.RTCRayQuery undef

; Function Attrs: noinline
define void @main_4() #0 {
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
  %27 = call ptr addrspace(4) @nv.glv.accesschain._p4_i._p4.NVMTLPush.2_i(ptr addrspace(4) @nvmtl.push, %NVMTLPush undef, i32 0, i32 3)
  %28 = call i32 @nv.glv.load_i_p4_i(ptr addrspace(4) %27, i32 0, i32 2147483647, i32 0, i32 0, i32 undef)
  %29 = insertelement <3 x i32> undef, i32 %28, i64 0
  %30 = call ptr addrspace(4) @nv.glv.accesschain._p4_i._p4.NVMTLPush.2_i(ptr addrspace(4) @nvmtl.push, %NVMTLPush undef, i32 0, i32 4)
  %31 = call i32 @nv.glv.load_i_p4_i(ptr addrspace(4) %30, i32 0, i32 2147483647, i32 0, i32 0, i32 undef)
  %32 = insertelement <3 x i32> %29, i32 %31, i64 1
  %33 = call ptr addrspace(4) @nv.glv.accesschain._p4_i._p4.NVMTLPush.2_i(ptr addrspace(4) @nvmtl.push, %NVMTLPush undef, i32 0, i32 5)
  %34 = call i32 @nv.glv.load_i_p4_i(ptr addrspace(4) %33, i32 0, i32 2147483647, i32 0, i32 0, i32 undef)
  %35 = insertelement <3 x i32> %32, i32 %34, i64 2
  %36 = mul <3 x i32> %20, %13
  %37 = add <3 x i32> %36, %6
  %38 = add <3 x i32> %37, %35
  %39 = extractelement <3 x i32> %38, i64 0
  %40 = and i32 %39, 1
  %41 = icmp eq i32 %40, 0
  %42 = select fast i1 %41, float 0.000000e+00, float 3.000000e+00
  %43 = insertelement <3 x float> <float poison, float 0.000000e+00, float 1.000000e+00>, float %42, i64 0
  %44 = call ptr @nv.glv.globalvaraddrspacecastnvmtl.rq(ptr addrspace(5) @nvmtl.rq)
  %45 = ptrtoint ptr addrspace(1) %23 to i64
  %46 = extractelement <3 x float> %43, i64 0
  %47 = extractelement <3 x float> %43, i64 1
  %48 = extractelement <3 x float> %43, i64 2
  call void @nv_rq_trace(ptr %44, i16 0, i16 2, i64 %45, i16 0, i8 -1, float %46, float %47, float %48, float 0x3F50624DE0000000, float 0.000000e+00, float 0.000000e+00, float -1.000000e+00, float 1.000000e+01)
  br label %rq.head

rq.head:                                          ; preds = %rq.commit, %rq.body, %entry
  %49 = call i1 @nv_rq_proceed(ptr %44, i16 0, i16 2)
  br i1 %49, label %rq.body, label %rq.done

rq.body:                                          ; preds = %rq.head
  %50 = call i8 @nv_rq_read_candidate_type(ptr %44, i16 0)
  %51 = icmp eq i8 %50, 0
  br i1 %51, label %rq.commit, label %rq.head

rq.commit:                                        ; preds = %rq.body
  call void @nv_rq_commit_nonopaque_triangle_hit(ptr %44, i16 0)
  br label %rq.head

rq.done:                                          ; preds = %rq.head
  %52 = call i8 @nv_rq_read_committed_status(ptr %44, i16 0)
  %53 = zext i8 %52 to i32
  %54 = call float @nv_rq_read_committed_ray_tmax(ptr %44, i16 0)
  %55 = call i32 @nv_rq_read_committed_primitive_idx(ptr %44, i16 0)
  %56 = call i32 @nv_rq_read_committed_geometry_idx(ptr %44, i16 0)
  %57 = call float @nv_rq_read_committed_triangle_u(ptr %44, i16 0)
  %58 = insertelement <2 x float> undef, float %57, i64 0
  %59 = call float @nv_rq_read_committed_triangle_v(ptr %44, i16 0)
  %60 = insertelement <2 x float> %58, float %59, i64 1
  %61 = call i1 @nv_rq_read_committed_triangle_face(ptr %44, i16 0)
  %62 = xor i1 %61, false
  %63 = insertvalue { i32, float, i32, i32, ptr addrspace(1), <2 x float>, i1 } undef, i32 %53, 0
  %64 = insertvalue { i32, float, i32, i32, ptr addrspace(1), <2 x float>, i1 } %63, float %54, 1
  %65 = insertvalue { i32, float, i32, i32, ptr addrspace(1), <2 x float>, i1 } %64, i32 %55, 2
  %66 = insertvalue { i32, float, i32, i32, ptr addrspace(1), <2 x float>, i1 } %65, i32 %56, 3
  %67 = insertvalue { i32, float, i32, i32, ptr addrspace(1), <2 x float>, i1 } %66, ptr addrspace(1) null, 4
  %68 = insertvalue { i32, float, i32, i32, ptr addrspace(1), <2 x float>, i1 } %67, <2 x float> %60, 5
  %69 = insertvalue { i32, float, i32, i32, ptr addrspace(1), <2 x float>, i1 } %68, i1 %62, 6
  %70 = extractvalue { i32, float, i32, i32, ptr addrspace(1), <2 x float>, i1 } %69, 0
  %71 = icmp eq i32 %70, 1
  br i1 %71, label %72, label %rayOracle.exit

72:                                               ; preds = %rq.done
  %73 = extractvalue { i32, float, i32, i32, ptr addrspace(1), <2 x float>, i1 } %69, 1
  %74 = fadd fast float %73, -1.000000e+00
  %75 = call fast float @llvm.fabs.f32(float %74)
  %76 = fcmp fast olt float %75, 0x3F50624DE0000000
  %77 = zext i1 %76 to i32
  br label %rayOracle.exit

rayOracle.exit:                                   ; preds = %72, %rq.done
  %78 = phi i32 [ %77, %72 ], [ 0, %rq.done ]
  %79 = zext i32 %39 to i64
  %80 = getelementptr inbounds i32, ptr addrspace(1) %26, i64 %79
  store i32 %78, ptr addrspace(1) %80, align 4, !tbaa !3, !alias.scope !7, !noalias !10
  ret void
}

; Function Attrs: nounwind
declare ptr addrspace(4) @nv.glv.accesschain._p4_i64._p4.NVMTLTable.3_i(ptr addrspace(4), %NVMTLTable, i32, i32, i32) #1

; Function Attrs: nounwind
declare i64 @nv.glv.load_i64_p4_i(ptr addrspace(4), i32, i32, i32, i32, i32) #1

; Function Attrs: nounwind memory(none)
declare i32 @llvm.nvvm.read.sreg.i32(i32) #2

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

; Function Attrs: nounwind
declare ptr @nv.glv.globalvaraddrspacecastnvmtl.rq(ptr addrspace(5)) #1

; Function Attrs: nounwind
declare void @nv_rq_trace(ptr, i16, i16, i64, i16, i8, float, float, float, float, float, float, float, float) #1

; Function Attrs: nounwind
declare i1 @nv_rq_proceed(ptr, i16, i16) #1

; Function Attrs: nounwind
declare i8 @nv_rq_read_candidate_type(ptr, i16) #1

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

; Function Attrs: nocallback nofree nosync nounwind speculatable willreturn memory(none)
declare float @llvm.fabs.f32(float) #3

attributes #0 = { noinline }
attributes #1 = { nounwind }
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
!9 = distinct !{!9, !"air-alias-scopes(rayOracle)"}
!10 = !{!11}
!11 = distinct !{!11, !9, !"air-alias-scope-arg(0)"}
