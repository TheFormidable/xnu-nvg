; ModuleID = 'k1-results/m36-curve-20261222/ir/rayCurve.bc'
source_filename = "AIR"
target datalayout = "e-p:64:64:64-p1:64:64:64-p3:32:32:32-p4:32:32:32-p5:32:32:32-i1:8:8-i8:8:8-i16:16:16-i32:32:32-i64:64:64-f32:32:32-f64:64:64-v16:16:16-v32:32:32-v64:64:64-v128:128:128-n32-a:8:8"
target triple = "nvsass-nvidia-spirv"

%NVMTLTable = type { [31 x i64] }
%NVMTLPush = type { i32, i32, i32, i32, i32, i32, i32, i32, i32, i32, i32, i32 }
%struct.RTCRayQuery = type { i64, [12 x i32], [3 x float], float, [3 x float], float, i16, i8, i8, i8, i8, i8, i8, float, i32, i32, i32, i32, i32, i32, i32, i32, [3 x float], [3 x float], [3 x float], [3 x float], float, float, float, float, i32, i64, [2 x i32], [2 x i32] }
%struct.V3 = type { i64, i64, i64 }
%struct.entry = type { i64, i64, i64, i32, i32, i32, i32 }

@nvmtl.table = internal addrspace(4) constant %NVMTLTable undef
@nvmtl.push = internal addrspace(4) constant %NVMTLPush undef
@nvmtl.rq = internal addrspace(5) global %struct.RTCRayQuery undef

; Function Attrs: noinline
define void @main_4() #0 {
entry:
  %0 = alloca float, align 4
  %1 = alloca float, align 4
  %2 = alloca i32, align 4
  %3 = alloca i32, align 4
  %4 = alloca i32, align 4
  %5 = alloca i64, align 8
  %6 = alloca i32, align 4
  %7 = alloca float, align 4
  %8 = call i32 @llvm.nvvm.read.sreg.i32(i32 38)
  %9 = insertelement <3 x i32> undef, i32 %8, i64 0
  %10 = call i32 @llvm.nvvm.read.sreg.i32(i32 39)
  %11 = insertelement <3 x i32> %9, i32 %10, i64 1
  %12 = call i32 @llvm.nvvm.read.sreg.i32(i32 40)
  %13 = insertelement <3 x i32> %11, i32 %12, i64 2
  %14 = call <3 x i32> @nv.glv.adjust_local_id(<3 x i32> %13)
  %15 = call i32 @llvm.nvvm.read.sreg.i32(i32 41)
  %16 = insertelement <3 x i32> undef, i32 %15, i64 0
  %17 = call i32 @llvm.nvvm.read.sreg.i32(i32 42)
  %18 = insertelement <3 x i32> %16, i32 %17, i64 1
  %19 = call i32 @llvm.nvvm.read.sreg.i32(i32 43)
  %20 = insertelement <3 x i32> %18, i32 %19, i64 2
  %21 = call <3 x i32> @nv.glv.adjust_workgroup_size(<3 x i32> %20)
  %22 = call i32 @llvm.nvvm.read.sreg.i32(i32 44)
  %23 = insertelement <3 x i32> undef, i32 %22, i64 0
  %24 = call i32 @llvm.nvvm.read.sreg.i32(i32 45)
  %25 = insertelement <3 x i32> %23, i32 %24, i64 1
  %26 = call i32 @llvm.nvvm.read.sreg.i32(i32 46)
  %27 = insertelement <3 x i32> %25, i32 %26, i64 2
  %28 = call <3 x i32> @nv.glv.adjust_workgroup_id(<3 x i32> %27)
  %29 = call ptr addrspace(4) @nv.glv.accesschain._p4_i64._p4.NVMTLTable.3_i(ptr addrspace(4) @nvmtl.table, %NVMTLTable undef, i32 0, i32 0, i32 0)
  %30 = call i64 @nv.glv.load_i64_p4_i(ptr addrspace(4) %29, i32 0, i32 2147483647, i32 0, i32 0, i32 undef)
  %31 = inttoptr i64 %30 to ptr addrspace(1)
  %32 = call ptr addrspace(4) @nv.glv.accesschain._p4_i64._p4.NVMTLTable.3_i(ptr addrspace(4) @nvmtl.table, %NVMTLTable undef, i32 0, i32 0, i32 1)
  %33 = call i64 @nv.glv.load_i64_p4_i(ptr addrspace(4) %32, i32 0, i32 2147483647, i32 0, i32 0, i32 undef)
  %34 = inttoptr i64 %33 to ptr addrspace(1)
  %35 = call ptr addrspace(4) @nv.glv.accesschain._p4_i._p4.NVMTLPush.2_i(ptr addrspace(4) @nvmtl.push, %NVMTLPush undef, i32 0, i32 3)
  %36 = call i32 @nv.glv.load_i_p4_i(ptr addrspace(4) %35, i32 0, i32 2147483647, i32 0, i32 0, i32 undef)
  %37 = insertelement <3 x i32> undef, i32 %36, i64 0
  %38 = call ptr addrspace(4) @nv.glv.accesschain._p4_i._p4.NVMTLPush.2_i(ptr addrspace(4) @nvmtl.push, %NVMTLPush undef, i32 0, i32 4)
  %39 = call i32 @nv.glv.load_i_p4_i(ptr addrspace(4) %38, i32 0, i32 2147483647, i32 0, i32 0, i32 undef)
  %40 = insertelement <3 x i32> %37, i32 %39, i64 1
  %41 = call ptr addrspace(4) @nv.glv.accesschain._p4_i._p4.NVMTLPush.2_i(ptr addrspace(4) @nvmtl.push, %NVMTLPush undef, i32 0, i32 5)
  %42 = call i32 @nv.glv.load_i_p4_i(ptr addrspace(4) %41, i32 0, i32 2147483647, i32 0, i32 0, i32 undef)
  %43 = insertelement <3 x i32> %40, i32 %42, i64 2
  %44 = mul <3 x i32> %28, %21
  %45 = add <3 x i32> %44, %14
  %46 = add <3 x i32> %45, %43
  %47 = extractelement <3 x i32> %46, i64 0
  %48 = and i32 %47, 1
  %49 = icmp eq i32 %48, 0
  %50 = select fast i1 %49, float 0.000000e+00, float 3.000000e+00
  %51 = insertelement <3 x float> <float poison, float 0.000000e+00, float 1.000000e+00>, float %50, i64 0
  %52 = call ptr @nv.glv.globalvaraddrspacecastnvmtl.rq(ptr addrspace(5) @nvmtl.rq)
  %53 = ptrtoint ptr addrspace(1) %31 to i64
  store i64 %53, ptr %5, align 8
  store i32 0, ptr %6, align 4
  store float 0.000000e+00, ptr %1, align 4
  store i32 -1, ptr %4, align 4
  %54 = ptrtoint ptr addrspace(1) %31 to i64
  %55 = extractelement <3 x float> %51, i64 0
  %56 = extractelement <3 x float> %51, i64 1
  %57 = extractelement <3 x float> %51, i64 2
  call void @nv_rq_trace(ptr %52, i16 0, i16 2, i64 %54, i16 0, i8 -1, float %55, float %56, float %57, float 0x3F50624DE0000000, float 0.000000e+00, float 0.000000e+00, float -1.000000e+00, float 1.000000e+01)
  br label %rq.head

rq.head:                                          ; preds = %curve.commit, %rq.commit, %LeafBlock, %LeafBlock1, %rq.other, %entry
  %58 = call i1 @nv_rq_proceed(ptr %52, i16 0, i16 2)
  br i1 %58, label %rq.body, label %rq.done

rq.body:                                          ; preds = %rq.head
  %59 = call i8 @nv_rq_read_candidate_type(ptr %52, i16 0)
  %60 = icmp eq i8 %59, 0
  br i1 %60, label %rq.other, label %rq.curve

rq.other:                                         ; preds = %LeafBlock, %rq.body
  %61 = icmp eq i8 %59, 0
  br i1 %61, label %rq.commit, label %rq.head

rq.curve:                                         ; preds = %rq.body
  %62 = call i32 @nv_rq_read_candidate_instance_idx(ptr %52, i16 0)
  %63 = call i32 @nv_rq_read_candidate_geometry_idx(ptr %52, i16 0)
  %64 = call i32 @nv_rq_read_candidate_primitive_idx(ptr %52, i16 0)
  %65 = load i64, ptr %5, align 8
  %66 = load i32, ptr %6, align 4
  %67 = call float @nv_rq_read_candidate_object_ray_origin_x(ptr %52, i16 0)
  %68 = call float @nv_rq_read_candidate_object_ray_origin_y(ptr %52, i16 0)
  %69 = call float @nv_rq_read_candidate_object_ray_origin_z(ptr %52, i16 0)
  %70 = call float @nv_rq_read_candidate_object_ray_direction_x(ptr %52, i16 0)
  %71 = call float @nv_rq_read_candidate_object_ray_direction_y(ptr %52, i16 0)
  %72 = call float @nv_rq_read_candidate_object_ray_direction_z(ptr %52, i16 0)
  %73 = call float @nv_rq_read_ray_tmin(ptr %52, i16 0)
  %74 = call float @nv_rq_read_committed_ray_tmax(ptr %52, i16 0)
  %75 = call i32 @__nvg_curve(i64 %65, i32 %66, i32 %62, i32 %63, i32 %64, float %67, float %68, float %69, float %70, float %71, float %72, float %73, float %74, ptr %7, ptr %0)
  br label %NodeBlock

NodeBlock:                                        ; preds = %rq.curve
  %Pivot = icmp slt i32 %75, 1
  br i1 %Pivot, label %LeafBlock, label %LeafBlock1

LeafBlock1:                                       ; preds = %NodeBlock
  %SwitchLeaf2 = icmp eq i32 %75, 1
  br i1 %SwitchLeaf2, label %curve.commit, label %rq.head

LeafBlock:                                        ; preds = %NodeBlock
  %SwitchLeaf = icmp eq i32 %75, 0
  br i1 %SwitchLeaf, label %rq.other, label %rq.head

rq.commit:                                        ; preds = %rq.other
  call void @nv_rq_commit_nonopaque_triangle_hit(ptr %52, i16 0)
  br label %rq.head

rq.done:                                          ; preds = %rq.head
  %76 = call i8 @nv_rq_read_committed_status(ptr %52, i16 0)
  %77 = zext i8 %76 to i32
  %78 = icmp eq i32 %77, 2
  %79 = call i32 @nv_rq_read_committed_instance_idx(ptr %52, i16 0)
  %80 = load i32, ptr %2, align 4
  %81 = icmp eq i32 %79, %80
  %82 = and i1 %78, %81
  %83 = call i32 @nv_rq_read_committed_geometry_idx(ptr %52, i16 0)
  %84 = load i32, ptr %3, align 4
  %85 = icmp eq i32 %83, %84
  %86 = and i1 %82, %85
  %87 = call i32 @nv_rq_read_committed_primitive_idx(ptr %52, i16 0)
  %88 = load i32, ptr %4, align 4
  %89 = icmp eq i32 %87, %88
  %90 = and i1 %86, %89
  %91 = select i1 %90, i32 3, i32 %77
  %92 = call float @nv_rq_read_committed_ray_tmax(ptr %52, i16 0)
  %93 = call i32 @nv_rq_read_committed_primitive_idx(ptr %52, i16 0)
  %94 = call i32 @nv_rq_read_committed_geometry_idx(ptr %52, i16 0)
  %95 = load float, ptr %1, align 4
  %96 = insertvalue { i32, float, i32, i32, ptr addrspace(1), float } undef, i32 %91, 0
  %97 = insertvalue { i32, float, i32, i32, ptr addrspace(1), float } %96, float %92, 1
  %98 = insertvalue { i32, float, i32, i32, ptr addrspace(1), float } %97, i32 %93, 2
  %99 = insertvalue { i32, float, i32, i32, ptr addrspace(1), float } %98, i32 %94, 3
  %100 = insertvalue { i32, float, i32, i32, ptr addrspace(1), float } %99, ptr addrspace(1) null, 4
  %101 = insertvalue { i32, float, i32, i32, ptr addrspace(1), float } %100, float %95, 5
  %102 = extractvalue { i32, float, i32, i32, ptr addrspace(1), float } %101, 0
  %103 = icmp eq i32 %102, 3
  br i1 %103, label %104, label %rayCurve.exit

104:                                              ; preds = %rq.done
  %105 = extractvalue { i32, float, i32, i32, ptr addrspace(1), float } %101, 1
  %106 = fadd fast float %105, 0xBFECCCCCC0000000
  %107 = call fast float @llvm.fabs.f32(float %106)
  %108 = fcmp fast olt float %107, 0x3F847AE140000000
  br i1 %108, label %109, label %rayCurve.exit

109:                                              ; preds = %104
  %110 = extractvalue { i32, float, i32, i32, ptr addrspace(1), float } %101, 5
  %111 = fadd fast float %110, -5.000000e-01
  %112 = call fast float @llvm.fabs.f32(float %111)
  %113 = fcmp fast olt float %112, 0x3FB1EB8520000000
  %114 = zext i1 %113 to i32
  br label %rayCurve.exit

rayCurve.exit:                                    ; preds = %109, %104, %rq.done
  %115 = phi i32 [ 0, %104 ], [ 0, %rq.done ], [ %114, %109 ]
  %116 = zext i32 %47 to i64
  %117 = getelementptr inbounds i32, ptr addrspace(1) %34, i64 %116
  store i32 %115, ptr addrspace(1) %117, align 4, !tbaa !3, !alias.scope !7, !noalias !10
  ret void

curve.commit:                                     ; preds = %LeafBlock1
  %118 = load float, ptr %0, align 4
  store float %118, ptr %1, align 4
  store i32 %62, ptr %2, align 4
  store i32 %63, ptr %3, align 4
  store i32 %64, ptr %4, align 4
  %119 = load float, ptr %7, align 4
  call void @nv_rq_commit_procedural_primitive_hit(ptr %52, i16 0, float %119)
  br label %rq.head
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
declare i32 @nv_rq_read_candidate_instance_idx(ptr, i16) #1

; Function Attrs: nounwind
declare i32 @nv_rq_read_candidate_geometry_idx(ptr, i16) #1

; Function Attrs: nounwind
declare i32 @nv_rq_read_candidate_primitive_idx(ptr, i16) #1

; Function Attrs: nounwind
declare float @nv_rq_read_candidate_object_ray_origin_x(ptr, i16) #1

; Function Attrs: nounwind
declare float @nv_rq_read_candidate_object_ray_origin_y(ptr, i16) #1

; Function Attrs: nounwind
declare float @nv_rq_read_candidate_object_ray_origin_z(ptr, i16) #1

; Function Attrs: nounwind
declare float @nv_rq_read_candidate_object_ray_direction_x(ptr, i16) #1

; Function Attrs: nounwind
declare float @nv_rq_read_candidate_object_ray_direction_y(ptr, i16) #1

; Function Attrs: nounwind
declare float @nv_rq_read_candidate_object_ray_direction_z(ptr, i16) #1

; Function Attrs: nounwind
declare float @nv_rq_read_ray_tmin(ptr, i16) #1

; Function Attrs: nounwind
declare float @nv_rq_read_committed_ray_tmax(ptr, i16) #1

; Function Attrs: nounwind
declare void @nv_rq_commit_procedural_primitive_hit(ptr, i16, float) #1

; Function Attrs: nounwind
declare void @nv_rq_commit_nonopaque_triangle_hit(ptr, i16) #1

; Function Attrs: nounwind
declare i8 @nv_rq_read_committed_status(ptr, i16) #1

; Function Attrs: nounwind
declare i32 @nv_rq_read_committed_instance_idx(ptr, i16) #1

; Function Attrs: nounwind
declare i32 @nv_rq_read_committed_geometry_idx(ptr, i16) #1

; Function Attrs: nounwind
declare i32 @nv_rq_read_committed_primitive_idx(ptr, i16) #1

; Function Attrs: nocallback nofree nosync nounwind speculatable willreturn memory(none)
declare float @llvm.fabs.f32(float) #3

; Function Attrs: nofree norecurse nosync nounwind memory(read, argmem: readwrite, inaccessiblemem: none)
define dso_local noundef i32 @__nvg_curve(i64 noundef %0, i32 noundef %1, i32 noundef %2, i32 noundef %3, i32 noundef %4, float noundef %5, float noundef %6, float noundef %7, float noundef %8, float noundef %9, float noundef %10, float noundef %11, float noundef %12, ptr nocapture noundef writeonly %13, ptr nocapture noundef writeonly %14) #4 {
  %16 = alloca [17 x %struct.V3], align 8
  %17 = alloca [17 x i64], align 8
  %18 = add i64 %0, -256
  %19 = inttoptr i64 %18 to ptr addrspace(1)
  %20 = load i64, ptr addrspace(1) %19, align 8, !tbaa !12
  %21 = icmp eq i64 %20, 0
  br i1 %21, label %1428, label %22

22:                                               ; preds = %15
  %23 = inttoptr i64 %20 to ptr addrspace(1)
  %24 = zext i32 %2 to i64
  %25 = getelementptr inbounds i64, ptr addrspace(1) %23, i64 %24
  %26 = load i64, ptr addrspace(1) %25, align 8, !tbaa !12
  %27 = icmp eq i64 %26, 0
  br i1 %27, label %1428, label %28

28:                                               ; preds = %22
  %29 = inttoptr i64 %26 to ptr addrspace(1)
  %30 = zext i32 %3 to i64
  %31 = getelementptr inbounds %struct.entry, ptr addrspace(1) %29, i64 %30
  %32 = getelementptr inbounds %struct.entry, ptr addrspace(1) %29, i64 %30, i32 5
  %33 = load i32, ptr addrspace(1) %32, align 8, !tbaa !16
  %34 = icmp eq i32 %33, 0
  br i1 %34, label %1428, label %35

35:                                               ; preds = %28
  %36 = and i32 %1, 64
  %37 = icmp eq i32 %36, 0
  br i1 %37, label %38, label %1428

38:                                               ; preds = %35
  %39 = getelementptr inbounds %struct.entry, ptr addrspace(1) %29, i64 %30, i32 6
  %40 = load i32, ptr addrspace(1) %39, align 4, !tbaa !19
  %41 = icmp ugt i32 %40, %4
  br i1 %41, label %42, label %1428

42:                                               ; preds = %38
  %43 = lshr i32 %33, 2
  %44 = and i32 %43, 7
  %45 = and i32 %33, 256
  %46 = icmp eq i32 %45, 0
  %47 = select i1 %46, i32 4, i32 2
  %48 = and i32 %33, 1024
  %49 = icmp eq i32 %48, 0
  %50 = getelementptr inbounds %struct.entry, ptr addrspace(1) %29, i64 %30, i32 2
  %51 = load i64, ptr addrspace(1) %50, align 8, !tbaa !20
  %52 = inttoptr i64 %51 to ptr addrspace(1)
  %53 = zext i32 %4 to i64
  br i1 %49, label %57, label %54

54:                                               ; preds = %42
  %55 = getelementptr inbounds i32, ptr addrspace(1) %52, i64 %53
  %56 = load i32, ptr addrspace(1) %55, align 4, !tbaa !21
  br label %61

57:                                               ; preds = %42
  %58 = getelementptr inbounds i16, ptr addrspace(1) %52, i64 %53
  %59 = load i16, ptr addrspace(1) %58, align 2, !tbaa !22
  %60 = zext i16 %59 to i32
  br label %61

61:                                               ; preds = %57, %54
  %62 = phi i32 [ %56, %54 ], [ %60, %57 ]
  %63 = load i64, ptr addrspace(1) %31, align 8, !tbaa !24
  %64 = getelementptr inbounds %struct.entry, ptr addrspace(1) %29, i64 %30, i32 3
  %65 = load i32, ptr addrspace(1) %64, align 8, !tbaa !25
  %66 = zext i32 %65 to i64
  %67 = zext nneg i32 %47 to i64
  %68 = shl nuw nsw i32 %47, 1
  %69 = zext nneg i32 %68 to i64
  %70 = getelementptr inbounds %struct.entry, ptr addrspace(1) %29, i64 %30, i32 1
  %71 = load i64, ptr addrspace(1) %70, align 8, !tbaa !26
  %72 = getelementptr inbounds %struct.entry, ptr addrspace(1) %29, i64 %30, i32 4
  %73 = load i32, ptr addrspace(1) %72, align 4, !tbaa !27
  %74 = zext i32 %73 to i64
  %75 = and i32 %33, 512
  %76 = icmp eq i32 %75, 0
  %77 = zext i32 %62 to i64
  %78 = mul nuw i64 %66, %77
  %79 = add i64 %78, %63
  %80 = inttoptr i64 %79 to ptr addrspace(1)
  br i1 %46, label %1242, label %1239

81:                                               ; preds = %323
  %82 = zext i32 %1403 to i64
  %83 = select i1 %1409, float 0x3FEFDF43E0000000, float 0x3FEFEF9DC0000000
  %84 = select i1 %1410, float 0x3FEFCEF260000000, float %83
  %85 = select i1 %1411, float 0x3FDFDF43E0000000, float %84
  %86 = select i1 %1409, float 0x3F7059EA60000000, float 0x3F60624DE0000000
  %87 = select i1 %1410, float 0x3F787A50E0000000, float %86
  %88 = select i1 %1411, float 0x3FE01059E0000000, float %87
  %89 = select i1 %1409, float 0x3ED0C6F7C0000000, float 0.000000e+00
  %90 = select i1 %1410, float 0x3EE91D9120000000, float %89
  %91 = select i1 %1411, float 0x3EC0C6F7C0000000, float %90
  %92 = select i1 %1410, float 0x3E412E0C20000000, float 0.000000e+00
  %93 = select i1 %1409, float 0x3ED0C6DB60000000, float 0x3F60624000000000
  %94 = select i1 %1410, float 0x3E412DE080000000, float %93
  %95 = select i1 %1411, float 0x3EC0C6DB60000000, float %94
  %96 = select i1 %1409, float 0x3F7059DCA0000000, float 0x3FEFEF9DC0000000
  %97 = select i1 %1410, float 0x3EE91D6680000000, float %96
  %98 = select i1 %1411, float 0x3FE01059E0000000, float %97
  %99 = select i1 %1409, float 0x3FEFDF43E0000000, float 0.000000e+00
  %100 = select i1 %1410, float 0x3F787A3C00000000, float %99
  %101 = select i1 %1411, float 0x3FDFDF43E0000000, float %100
  %102 = select i1 %1410, float 0x3FEFCEF260000000, float 0.000000e+00
  %103 = select i1 %1412, float 0x3FC534A1A0000000, float %85
  %104 = select i1 %1413, float 0xBF50518B20000000, float %103
  %105 = fmul float %104, %1245
  %106 = fmul float %104, %1254
  %107 = fmul float %104, %1263
  %108 = fadd float %105, 0.000000e+00
  %109 = fadd float %106, 0.000000e+00
  %110 = fadd float %107, 0.000000e+00
  %111 = select i1 %1412, float 0x3E16E7D600000000, float %95
  %112 = select i1 %1413, float 0xBEC0C00000000000, float %111
  %113 = fmul float %112, %1245
  %114 = fmul float %112, %1254
  %115 = fmul float %112, %1263
  %116 = fadd float %113, 0.000000e+00
  %117 = fadd float %114, 0.000000e+00
  %118 = fadd float %115, 0.000000e+00
  %119 = select i1 %1412, float 0x3FE5554D00000000, float %88
  %120 = select i1 %1413, float 0x3FEFFFEB00000000, float %119
  %121 = fmul float %120, %1287
  %122 = fmul float %120, %1296
  %123 = fmul float %120, %1305
  %124 = fadd float %108, %121
  %125 = fadd float %109, %122
  %126 = fadd float %110, %123
  %127 = select i1 %1412, float 0x3FC5762AC0000000, float %98
  %128 = select i1 %1413, float 0x3F50840000000000, float %127
  %129 = fmul float %128, %1287
  %130 = fmul float %128, %1296
  %131 = fmul float %128, %1305
  %132 = fadd float %116, %129
  %133 = fadd float %117, %130
  %134 = fadd float %118, %131
  %135 = select i1 %1412, float 0x3FC5762AC0000000, float %91
  %136 = select i1 %1413, float 0x3F5083CEE0000000, float %135
  %137 = fmul float %136, %1329
  %138 = fmul float %136, %1338
  %139 = fmul float %136, %1347
  %140 = fadd float %124, %137
  %141 = fadd float %125, %138
  %142 = fadd float %126, %139
  %143 = select i1 %1412, float 0x3FE5554D00000000, float %101
  %144 = select i1 %1413, float 0x3FEFFFEB20000000, float %143
  %145 = fmul float %144, %1329
  %146 = fmul float %144, %1338
  %147 = fmul float %144, %1347
  %148 = fadd float %132, %145
  %149 = fadd float %133, %146
  %150 = fadd float %134, %147
  %151 = select i1 %1412, float 0x3E16E81040000000, float %92
  %152 = select i1 %1413, float 0xBEC0BE60C0000000, float %151
  %153 = fmul float %152, %1371
  %154 = fmul float %152, %1380
  %155 = fmul float %152, %1389
  %156 = fadd float %140, %153
  %157 = fadd float %141, %154
  %158 = fadd float %142, %155
  %159 = select i1 %1412, float 0x3FC534A1A0000000, float %102
  %160 = select i1 %1413, float 0xBF50518000000000, float %159
  %161 = fmul float %160, %1371
  %162 = fmul float %160, %1380
  %163 = fmul float %160, %1389
  %164 = fadd float %148, %161
  %165 = fadd float %149, %162
  %166 = fadd float %150, %163
  %167 = load i64, ptr %16, align 8
  %168 = trunc i64 %167 to i32
  %169 = bitcast i32 %168 to float
  %170 = fsub float %156, %169
  %171 = getelementptr inbounds %struct.V3, ptr %16, i64 0, i32 1
  %172 = load i64, ptr %171, align 8
  %173 = trunc i64 %172 to i32
  %174 = bitcast i32 %173 to float
  %175 = fsub float %157, %174
  %176 = getelementptr inbounds %struct.V3, ptr %16, i64 0, i32 2
  %177 = load i64, ptr %176, align 8
  %178 = trunc i64 %177 to i32
  %179 = bitcast i32 %178 to float
  %180 = fsub float %158, %179
  %181 = getelementptr inbounds [17 x %struct.V3], ptr %16, i64 0, i64 16
  %182 = load i64, ptr %181, align 8
  %183 = trunc i64 %182 to i32
  %184 = bitcast i32 %183 to float
  %185 = fsub float %184, %164
  %186 = getelementptr inbounds [17 x %struct.V3], ptr %16, i64 0, i64 16, i32 1
  %187 = load i64, ptr %186, align 8
  %188 = trunc i64 %187 to i32
  %189 = bitcast i32 %188 to float
  %190 = fsub float %189, %165
  %191 = getelementptr inbounds [17 x %struct.V3], ptr %16, i64 0, i64 16, i32 2
  %192 = load i64, ptr %191, align 8
  %193 = trunc i64 %192 to i32
  %194 = bitcast i32 %193 to float
  %195 = fsub float %194, %166
  %196 = fmul float %170, %170
  %197 = fmul float %175, %175
  %198 = fadd float %196, %197
  %199 = fmul float %180, %180
  %200 = fadd float %198, %199
  %201 = tail call float @llvm.sqrt.f32(float %200)
  %202 = fmul float %185, %185
  %203 = fmul float %190, %190
  %204 = fadd float %202, %203
  %205 = fmul float %195, %195
  %206 = fadd float %204, %205
  %207 = tail call float @llvm.sqrt.f32(float %206)
  %208 = fcmp ule float %201, 0x3EB0C6F7A0000000
  %209 = fcmp ule float %207, 0x3EB0C6F7A0000000
  %210 = fdiv float 1.000000e+00, %201
  %211 = select i1 %208, float 1.000000e+00, float %210
  %212 = fmul float %170, %211
  %213 = fmul float %175, %211
  %214 = fmul float %180, %211
  %215 = fdiv float 1.000000e+00, %207
  %216 = select i1 %209, float 1.000000e+00, float %215
  %217 = fmul float %185, %216
  %218 = fmul float %190, %216
  %219 = fmul float %195, %216
  %220 = icmp eq i32 %1402, 0
  %221 = getelementptr inbounds [17 x i64], ptr %17, i64 0, i64 16
  %222 = load i64, ptr %221, align 8
  %223 = load i64, ptr %17, align 8
  %224 = fsub float %5, %169
  %225 = fsub float %6, %174
  %226 = fsub float %7, %179
  %227 = fmul float %212, %8
  %228 = fmul float %213, %9
  %229 = fadd float %227, %228
  %230 = fmul float %214, %10
  %231 = fadd float %230, %229
  %232 = tail call float @llvm.fabs.f32(float %231)
  %233 = fcmp ogt float %232, 0x3E112E0BE0000000
  %234 = fmul float %224, %212
  %235 = fmul float %225, %213
  %236 = fadd float %234, %235
  %237 = fmul float %226, %214
  %238 = fadd float %237, %236
  %239 = fsub float 0.000000e+00, %238
  %240 = select i1 %233, float %231, float 1.000000e+00
  %241 = fdiv float %239, %240
  %242 = fmul float %241, %8
  %243 = fmul float %241, %9
  %244 = fmul float %241, %10
  %245 = fadd float %224, %242
  %246 = fadd float %225, %243
  %247 = fadd float %226, %244
  %248 = fcmp ogt float %231, 0.000000e+00
  %249 = fmul float %245, %245
  %250 = fmul float %246, %246
  %251 = fadd float %249, %250
  %252 = fmul float %247, %247
  %253 = fadd float %252, %251
  %254 = trunc i64 %223 to i32
  %255 = bitcast i32 %254 to float
  %256 = fmul float %255, %255
  %257 = fcmp ole float %253, %256
  %258 = fcmp oge float %241, %11
  %259 = and i1 %258, %257
  %260 = and i1 %248, %259
  %261 = and i1 %220, %260
  %262 = and i1 %233, %261
  %263 = tail call float @llvm.minnum.f32(float %12, float %241)
  %264 = bitcast float %263 to i32
  %265 = zext i32 %264 to i64
  %266 = select i1 %262, i64 %265, i64 %82
  %267 = fsub float %5, %184
  %268 = fsub float %6, %189
  %269 = fsub float %7, %194
  %270 = fmul float %217, %8
  %271 = fmul float %218, %9
  %272 = fadd float %270, %271
  %273 = fmul float %219, %10
  %274 = fadd float %273, %272
  %275 = tail call float @llvm.fabs.f32(float %274)
  %276 = fcmp ogt float %275, 0x3E112E0BE0000000
  %277 = fmul float %267, %217
  %278 = fmul float %268, %218
  %279 = fadd float %277, %278
  %280 = fmul float %269, %219
  %281 = fadd float %280, %279
  %282 = fsub float 0.000000e+00, %281
  %283 = select i1 %276, float %274, float 1.000000e+00
  %284 = fdiv float %282, %283
  %285 = fmul float %284, %8
  %286 = fmul float %284, %9
  %287 = fmul float %284, %10
  %288 = fadd float %267, %285
  %289 = fadd float %268, %286
  %290 = fadd float %269, %287
  %291 = fcmp olt float %274, 0.000000e+00
  %292 = fmul float %288, %288
  %293 = fmul float %289, %289
  %294 = fadd float %292, %293
  %295 = fmul float %290, %290
  %296 = fadd float %295, %294
  %297 = trunc i64 %222 to i32
  %298 = bitcast i32 %297 to float
  %299 = fmul float %298, %298
  %300 = fcmp ole float %296, %299
  %301 = fcmp oge float %284, %11
  %302 = and i1 %301, %300
  %303 = and i1 %291, %302
  %304 = and i1 %220, %303
  %305 = and i1 %276, %304
  %306 = trunc i64 %266 to i32
  %307 = bitcast i32 %306 to float
  %308 = tail call float @llvm.minnum.f32(float %307, float %284)
  %309 = bitcast float %308 to i32
  %310 = zext i32 %309 to i64
  %311 = select i1 %305, i64 %310, i64 %266
  %312 = icmp eq i32 %1402, 2
  %313 = zext i1 %312 to i64
  %314 = trunc i64 %311 to i32
  %315 = bitcast i32 %314 to float
  %316 = fmul float %8, %8
  %317 = fmul float %9, %9
  %318 = fadd float %316, %317
  %319 = fmul float %10, %10
  %320 = fadd float %318, %319
  %321 = tail call float @llvm.fabs.f32(float %320)
  %322 = fcmp ogt float %321, 0x3D71979980000000
  br label %439

323:                                              ; preds = %1398, %323
  %324 = phi i32 [ 0, %1398 ], [ %437, %323 ]
  %325 = sitofp i32 %324 to float
  %326 = fmul float %325, 6.250000e-02
  %327 = fsub float 1.000000e+00, %326
  %328 = fmul float %326, %326
  %329 = fmul float %326, %328
  %330 = fmul float %327, %327
  %331 = fmul float %327, %330
  %332 = fmul float %326, %327
  %333 = fmul float %332, 2.000000e+00
  %334 = fmul float %326, %330
  %335 = fmul float %334, 3.000000e+00
  %336 = fmul float %328, %327
  %337 = fmul float %336, 3.000000e+00
  %338 = fmul float %330, 5.000000e-01
  %339 = fmul float %326, 2.000000e+00
  %340 = fadd float %339, 1.000000e+00
  %341 = fmul float %328, 2.000000e+00
  %342 = fsub float %340, %341
  %343 = fmul float %342, 5.000000e-01
  %344 = fmul float %328, 5.000000e-01
  %345 = fmul float %331, 0x3FC5555560000000
  %346 = fmul float %329, 3.000000e+00
  %347 = fmul float %328, 6.000000e+00
  %348 = fsub float %346, %347
  %349 = fadd float %348, 4.000000e+00
  %350 = fmul float %349, 0x3FC5555560000000
  %351 = fsub float 0.000000e+00, %346
  %352 = fmul float %328, 3.000000e+00
  %353 = fadd float %352, %351
  %354 = fmul float %326, 3.000000e+00
  %355 = fadd float %354, 1.000000e+00
  %356 = fadd float %355, %353
  %357 = fmul float %356, 0x3FC5555560000000
  %358 = fmul float %329, 0x3FC5555560000000
  %359 = fsub float 0.000000e+00, %329
  %360 = fsub float %341, %326
  %361 = fadd float %359, %360
  %362 = fmul float %361, 5.000000e-01
  %363 = fmul float %328, 5.000000e+00
  %364 = fsub float %346, %363
  %365 = fadd float %364, 2.000000e+00
  %366 = fmul float %365, 5.000000e-01
  %367 = fmul float %328, 4.000000e+00
  %368 = fadd float %367, %351
  %369 = fadd float %326, %368
  %370 = fmul float %369, 5.000000e-01
  %371 = fsub float %329, %328
  %372 = fmul float %371, 5.000000e-01
  %373 = select i1 %1409, float %330, float %327
  %374 = select i1 %1410, float %331, float %373
  %375 = select i1 %1411, float %338, float %374
  %376 = select i1 %1412, float %345, float %375
  %377 = select i1 %1413, float %362, float %376
  %378 = select i1 %1409, float %333, float %326
  %379 = select i1 %1410, float %335, float %378
  %380 = select i1 %1411, float %343, float %379
  %381 = select i1 %1412, float %350, float %380
  %382 = select i1 %1413, float %366, float %381
  %383 = select i1 %1410, float %329, float 0.000000e+00
  %384 = fmul float %377, %1245
  %385 = fmul float %377, %1254
  %386 = fmul float %377, %1263
  %387 = fadd float %384, 0.000000e+00
  %388 = fadd float %385, 0.000000e+00
  %389 = fadd float %386, 0.000000e+00
  %390 = fmul float %377, %1273
  %391 = fadd float %390, 0.000000e+00
  %392 = fmul float %382, %1287
  %393 = fmul float %382, %1296
  %394 = fmul float %382, %1305
  %395 = fadd float %387, %392
  %396 = fadd float %388, %393
  %397 = fadd float %389, %394
  %398 = fmul float %382, %1315
  %399 = fadd float %391, %398
  %400 = select i1 %1409, float %328, float 0.000000e+00
  %401 = select i1 %1410, float %337, float %400
  %402 = select i1 %1411, float %344, float %401
  %403 = select i1 %1412, float %357, float %402
  %404 = select i1 %1413, float %370, float %403
  %405 = fmul float %404, %1329
  %406 = fmul float %404, %1338
  %407 = fmul float %404, %1347
  %408 = fadd float %395, %405
  %409 = fadd float %396, %406
  %410 = fadd float %397, %407
  %411 = fmul float %404, %1357
  %412 = fadd float %399, %411
  %413 = select i1 %1411, float 0.000000e+00, float %383
  %414 = select i1 %1412, float %358, float %413
  %415 = select i1 %1413, float %372, float %414
  %416 = fmul float %415, %1371
  %417 = fmul float %415, %1380
  %418 = fmul float %415, %1389
  %419 = fadd float %416, %408
  %420 = fadd float %417, %409
  %421 = fadd float %418, %410
  %422 = fmul float %415, %1399
  %423 = fadd float %422, %412
  %424 = bitcast float %423 to i32
  %425 = zext i32 %424 to i64
  %426 = bitcast float %421 to i32
  %427 = zext i32 %426 to i64
  %428 = bitcast float %420 to i32
  %429 = zext i32 %428 to i64
  %430 = bitcast float %419 to i32
  %431 = zext i32 %430 to i64
  %432 = zext nneg i32 %324 to i64
  %433 = getelementptr inbounds [17 x %struct.V3], ptr %16, i64 0, i64 %432
  store i64 %431, ptr %433, align 8, !tbaa.struct !28
  %434 = getelementptr inbounds i8, ptr %433, i64 8
  store i64 %429, ptr %434, align 8, !tbaa.struct !31
  %435 = getelementptr inbounds i8, ptr %433, i64 16
  store i64 %427, ptr %435, align 8, !tbaa.struct !32
  %436 = getelementptr inbounds [17 x i64], ptr %17, i64 0, i64 %432
  store i64 %425, ptr %436, align 8, !tbaa !29
  %437 = add nuw nsw i32 %324, 1
  %438 = icmp eq i32 %437, 17
  br i1 %438, label %81, label %323, !llvm.loop !33

439:                                              ; preds = %728, %81
  %440 = phi i32 [ 0, %81 ], [ %454, %728 ]
  %441 = phi i32 [ 0, %81 ], [ %1120, %728 ]
  %442 = phi i64 [ %82, %81 ], [ %1118, %728 ]
  %443 = phi i64 [ 0, %81 ], [ %1117, %728 ]
  %444 = phi i32 [ 0, %81 ], [ %956, %728 ]
  %445 = phi i64 [ %82, %81 ], [ %955, %728 ]
  %446 = phi i64 [ 0, %81 ], [ %954, %728 ]
  %447 = zext nneg i32 %440 to i64
  %448 = getelementptr inbounds [17 x %struct.V3], ptr %16, i64 0, i64 %447
  %449 = load i64, ptr %448, align 8, !tbaa.struct !28
  %450 = getelementptr inbounds i8, ptr %448, i64 8
  %451 = load i64, ptr %450, align 8, !tbaa.struct !31
  %452 = getelementptr inbounds i8, ptr %448, i64 16
  %453 = load i64, ptr %452, align 8, !tbaa.struct !32
  %454 = add nuw nsw i32 %440, 1
  %455 = zext nneg i32 %454 to i64
  %456 = getelementptr inbounds [17 x %struct.V3], ptr %16, i64 0, i64 %455
  %457 = load i64, ptr %456, align 8, !tbaa.struct !28
  %458 = getelementptr inbounds i8, ptr %456, i64 8
  %459 = load i64, ptr %458, align 8, !tbaa.struct !31
  %460 = getelementptr inbounds i8, ptr %456, i64 16
  %461 = load i64, ptr %460, align 8, !tbaa.struct !32
  %462 = getelementptr inbounds [17 x i64], ptr %17, i64 0, i64 %447
  %463 = load i64, ptr %462, align 8, !tbaa !29
  %464 = getelementptr inbounds [17 x i64], ptr %17, i64 0, i64 %455
  %465 = load i64, ptr %464, align 8, !tbaa !29
  %466 = trunc i64 %457 to i32
  %467 = bitcast i32 %466 to float
  %468 = trunc i64 %449 to i32
  %469 = bitcast i32 %468 to float
  %470 = fsub float %467, %469
  %471 = trunc i64 %459 to i32
  %472 = bitcast i32 %471 to float
  %473 = trunc i64 %451 to i32
  %474 = bitcast i32 %473 to float
  %475 = fsub float %472, %474
  %476 = trunc i64 %461 to i32
  %477 = bitcast i32 %476 to float
  %478 = trunc i64 %453 to i32
  %479 = bitcast i32 %478 to float
  %480 = fsub float %477, %479
  %481 = fmul float %470, %470
  %482 = fmul float %475, %475
  %483 = fadd float %481, %482
  %484 = fmul float %480, %480
  %485 = fadd float %483, %484
  %486 = tail call float @llvm.sqrt.f32(float %485)
  %487 = fcmp ogt float %486, 0x3EB0C6F7A0000000
  %488 = select i1 %487, float %486, float 1.000000e+00
  %489 = fdiv float 1.000000e+00, %488
  %490 = fmul float %470, %489
  %491 = fmul float %475, %489
  %492 = fmul float %480, %489
  %493 = trunc i64 %463 to i32
  %494 = bitcast i32 %493 to float
  %495 = trunc i64 %465 to i32
  %496 = bitcast i32 %495 to float
  %497 = fsub float %494, %496
  %498 = fmul float %497, %489
  %499 = tail call float @llvm.fabs.f32(float %498)
  %500 = fcmp olt float %499, 0x3FEFF7CEE0000000
  %501 = and i1 %487, %500
  %502 = fmul float %498, %498
  %503 = fsub float 1.000000e+00, %502
  %504 = tail call float @llvm.maxnum.f32(float %503, float 0.000000e+00)
  %505 = tail call float @llvm.sqrt.f32(float %504)
  %506 = fmul float %498, %494
  %507 = fmul float %498, %496
  %508 = fadd float %486, %507
  %509 = fmul float %505, %494
  %510 = fmul float %505, %496
  %511 = fsub float %510, %509
  %512 = fsub float %508, %506
  %513 = select i1 %501, float %512, float 1.000000e+00
  %514 = fdiv float %511, %513
  %515 = fsub float %5, %469
  %516 = fsub float %6, %474
  %517 = fsub float %7, %479
  %518 = fmul float %515, %490
  %519 = fmul float %516, %491
  %520 = fadd float %518, %519
  %521 = fmul float %517, %492
  %522 = fadd float %521, %520
  %523 = fmul float %490, %8
  %524 = fmul float %491, %9
  %525 = fadd float %523, %524
  %526 = fmul float %492, %10
  %527 = fadd float %526, %525
  %528 = fmul float %490, %522
  %529 = fmul float %491, %522
  %530 = fmul float %492, %522
  %531 = fsub float %515, %528
  %532 = fsub float %516, %529
  %533 = fsub float %517, %530
  %534 = fmul float %490, %527
  %535 = fmul float %491, %527
  %536 = fmul float %492, %527
  %537 = fsub float %8, %534
  %538 = fsub float %9, %535
  %539 = fsub float %10, %536
  %540 = fsub float %522, %506
  %541 = fmul float %540, %514
  %542 = fadd float %509, %541
  %543 = fmul float %527, %514
  %544 = fmul float %537, %537
  %545 = fmul float %538, %538
  %546 = fadd float %544, %545
  %547 = fmul float %539, %539
  %548 = fadd float %547, %546
  %549 = fmul float %543, %543
  %550 = fsub float %548, %549
  %551 = fmul float %531, %537
  %552 = fmul float %532, %538
  %553 = fadd float %551, %552
  %554 = fmul float %533, %539
  %555 = fadd float %554, %553
  %556 = fmul float %543, %542
  %557 = fsub float %555, %556
  %558 = fmul float %531, %531
  %559 = fmul float %532, %532
  %560 = fadd float %558, %559
  %561 = fmul float %533, %533
  %562 = fadd float %561, %560
  %563 = fmul float %542, %542
  %564 = fsub float %562, %563
  %565 = fmul float %557, %557
  %566 = fmul float %550, %564
  %567 = fsub float %565, %566
  %568 = fcmp oge float %567, 0.000000e+00
  %569 = tail call float @llvm.fabs.f32(float %550)
  %570 = fcmp ogt float %569, 0x3D71979980000000
  %571 = and i1 %570, %568
  %572 = tail call float @llvm.maxnum.f32(float %567, float 0.000000e+00)
  %573 = tail call float @llvm.sqrt.f32(float %572)
  %574 = fsub float 0.000000e+00, %557
  %575 = select i1 %571, float %550, float 1.000000e+00
  %576 = icmp ugt i32 %440, 3
  %577 = icmp ult i32 %440, 12
  %578 = sitofp i32 %440 to float
  %579 = fadd float %574, %573
  %580 = fdiv float %579, %575
  %581 = bitcast float %580 to i32
  %582 = zext i32 %581 to i64
  %583 = fmul float %527, %580
  %584 = fadd float %522, %583
  %585 = fmul float %543, %580
  %586 = fadd float %542, %585
  %587 = fcmp ole float %506, %584
  %588 = fcmp ole float %584, %508
  %589 = and i1 %587, %588
  %590 = fcmp ogt float %586, 0.000000e+00
  %591 = and i1 %590, %589
  %592 = fmul float %580, %8
  %593 = fmul float %580, %9
  %594 = fmul float %580, %10
  %595 = fadd float %592, %5
  %596 = fadd float %593, %6
  %597 = fadd float %594, %7
  br i1 %576, label %609, label %598

598:                                              ; preds = %439
  %599 = fsub float %595, %169
  %600 = fsub float %596, %174
  %601 = fsub float %597, %179
  %602 = fmul float %212, %599
  %603 = fmul float %213, %600
  %604 = fadd float %602, %603
  %605 = fmul float %214, %601
  %606 = fadd float %605, %604
  %607 = fcmp oge float %606, 0.000000e+00
  %608 = zext i1 %607 to i64
  br label %609

609:                                              ; preds = %598, %439
  %610 = phi i64 [ %608, %598 ], [ 1, %439 ]
  br i1 %577, label %624, label %611

611:                                              ; preds = %609
  %612 = fsub float %595, %184
  %613 = fsub float %596, %189
  %614 = fsub float %597, %194
  %615 = fmul float %217, %612
  %616 = fmul float %218, %613
  %617 = fadd float %615, %616
  %618 = fmul float %219, %614
  %619 = fadd float %618, %617
  %620 = fcmp ole float %619, 0.000000e+00
  %621 = icmp ne i64 %610, 0
  %622 = and i1 %620, %621
  %623 = zext i1 %622 to i64
  br label %624

624:                                              ; preds = %611, %609
  %625 = phi i64 [ %623, %611 ], [ %610, %609 ]
  %626 = or i64 %625, %313
  %627 = icmp ne i64 %626, 0
  %628 = and i1 %591, %627
  %629 = fdiv float %584, %488
  %630 = tail call float @llvm.minnum.f32(float %629, float 1.000000e+00)
  %631 = tail call float @llvm.maxnum.f32(float %630, float 0.000000e+00)
  %632 = fadd float %631, %578
  %633 = fmul float %632, 6.250000e-02
  %634 = bitcast float %633 to i32
  %635 = fmul float %550, %580
  %636 = fadd float %557, %635
  %637 = fcmp olt float %636, 0.000000e+00
  %638 = and i1 %637, %628
  %639 = fcmp olt float %580, %315
  %640 = and i1 %639, %638
  %641 = fcmp oge float %580, %11
  %642 = trunc i64 %442 to i32
  %643 = bitcast i32 %642 to float
  %644 = fcmp ole float %580, %643
  %645 = and i1 %644, %641
  %646 = and i1 %645, %640
  %647 = and i1 %571, %646
  %648 = and i1 %501, %647
  %649 = zext i1 %648 to i64
  %650 = or i64 %443, %649
  %651 = select i1 %648, i64 %582, i64 %442
  %652 = select i1 %648, i32 %634, i32 %441
  %653 = fsub float %574, %573
  %654 = fdiv float %653, %575
  %655 = bitcast float %654 to i32
  %656 = zext i32 %655 to i64
  %657 = fmul float %527, %654
  %658 = fadd float %522, %657
  %659 = fmul float %543, %654
  %660 = fadd float %542, %659
  %661 = fcmp ole float %506, %658
  %662 = fcmp ole float %658, %508
  %663 = and i1 %661, %662
  %664 = fcmp ogt float %660, 0.000000e+00
  %665 = and i1 %664, %663
  %666 = fmul float %654, %8
  %667 = fmul float %654, %9
  %668 = fmul float %654, %10
  %669 = fadd float %666, %5
  %670 = fadd float %667, %6
  %671 = fadd float %668, %7
  br i1 %576, label %683, label %672

672:                                              ; preds = %624
  %673 = fsub float %669, %169
  %674 = fsub float %670, %174
  %675 = fsub float %671, %179
  %676 = fmul float %212, %673
  %677 = fmul float %213, %674
  %678 = fadd float %676, %677
  %679 = fmul float %214, %675
  %680 = fadd float %679, %678
  %681 = fcmp oge float %680, 0.000000e+00
  %682 = zext i1 %681 to i64
  br label %683

683:                                              ; preds = %672, %624
  %684 = phi i64 [ %682, %672 ], [ 1, %624 ]
  br i1 %577, label %698, label %685

685:                                              ; preds = %683
  %686 = fsub float %669, %184
  %687 = fsub float %670, %189
  %688 = fsub float %671, %194
  %689 = fmul float %217, %686
  %690 = fmul float %218, %687
  %691 = fadd float %689, %690
  %692 = fmul float %219, %688
  %693 = fadd float %692, %691
  %694 = fcmp ole float %693, 0.000000e+00
  %695 = icmp ne i64 %684, 0
  %696 = and i1 %694, %695
  %697 = zext i1 %696 to i64
  br label %698

698:                                              ; preds = %685, %683
  %699 = phi i64 [ %697, %685 ], [ %684, %683 ]
  %700 = or i64 %699, %313
  %701 = icmp ne i64 %700, 0
  %702 = and i1 %665, %701
  %703 = fdiv float %658, %488
  %704 = tail call float @llvm.minnum.f32(float %703, float 1.000000e+00)
  %705 = tail call float @llvm.maxnum.f32(float %704, float 0.000000e+00)
  %706 = fadd float %705, %578
  %707 = fmul float %706, 6.250000e-02
  %708 = bitcast float %707 to i32
  %709 = fmul float %550, %654
  %710 = fadd float %557, %709
  %711 = fcmp olt float %710, 0.000000e+00
  %712 = and i1 %711, %702
  %713 = fcmp olt float %654, %315
  %714 = and i1 %713, %712
  %715 = fcmp oge float %654, %11
  %716 = trunc i64 %651 to i32
  %717 = bitcast i32 %716 to float
  %718 = fcmp ole float %654, %717
  %719 = and i1 %715, %718
  %720 = and i1 %719, %714
  %721 = and i1 %571, %720
  %722 = and i1 %501, %721
  %723 = zext i1 %722 to i64
  %724 = or i64 %650, %723
  %725 = select i1 %722, i64 %656, i64 %651
  %726 = select i1 %722, i32 %708, i32 %652
  %727 = icmp eq i32 %440, 15
  br label %958

728:                                              ; preds = %1099
  %729 = fmul float %491, %10
  %730 = fmul float %492, %9
  %731 = fsub float %729, %730
  %732 = fmul float %492, %8
  %733 = fmul float %490, %10
  %734 = fsub float %732, %733
  %735 = fmul float %490, %9
  %736 = fmul float %491, %8
  %737 = fsub float %735, %736
  %738 = fmul float %731, %731
  %739 = fmul float %734, %734
  %740 = fadd float %738, %739
  %741 = fmul float %737, %737
  %742 = fadd float %741, %740
  %743 = tail call float @llvm.sqrt.f32(float %742)
  %744 = fcmp ogt float %743, 0x3EB0C6F7A0000000
  %745 = and i1 %487, %744
  %746 = fdiv float 1.000000e+00, %743
  %747 = select i1 %745, float %746, float 1.000000e+00
  %748 = fmul float %731, %747
  %749 = fmul float %734, %747
  %750 = fmul float %737, %747
  %751 = fmul float %748, %494
  %752 = fmul float %749, %494
  %753 = fmul float %750, %494
  %754 = fadd float %751, %469
  %755 = fadd float %752, %474
  %756 = fadd float %753, %479
  %757 = fsub float %469, %751
  %758 = fsub float %474, %752
  %759 = fsub float %479, %753
  %760 = fmul float %748, %496
  %761 = fmul float %749, %496
  %762 = fmul float %750, %496
  %763 = fadd float %760, %467
  %764 = fadd float %761, %472
  %765 = fadd float %762, %477
  %766 = fsub float %467, %760
  %767 = fsub float %472, %761
  %768 = fsub float %477, %762
  %769 = fsub float %757, %754
  %770 = fsub float %758, %755
  %771 = fsub float %759, %756
  %772 = fsub float %763, %754
  %773 = fsub float %764, %755
  %774 = fsub float %765, %756
  %775 = fmul float %774, %9
  %776 = fmul float %773, %10
  %777 = fsub float %775, %776
  %778 = fmul float %772, %10
  %779 = fmul float %774, %8
  %780 = fsub float %778, %779
  %781 = fmul float %773, %8
  %782 = fmul float %772, %9
  %783 = fsub float %781, %782
  %784 = fmul float %769, %777
  %785 = fmul float %770, %780
  %786 = fadd float %784, %785
  %787 = fmul float %771, %783
  %788 = fadd float %787, %786
  %789 = tail call float @llvm.fabs.f32(float %788)
  %790 = fcmp ogt float %789, 0x3D71979980000000
  %791 = and i1 %745, %790
  %792 = fdiv float 1.000000e+00, %788
  %793 = select i1 %791, float %792, float 1.000000e+00
  %794 = fsub float %5, %754
  %795 = fsub float %6, %755
  %796 = fsub float %7, %756
  %797 = fmul float %794, %777
  %798 = fmul float %795, %780
  %799 = fadd float %797, %798
  %800 = fmul float %796, %783
  %801 = fadd float %800, %799
  %802 = fmul float %801, %793
  %803 = fmul float %795, %771
  %804 = fmul float %770, %796
  %805 = fsub float %803, %804
  %806 = fmul float %769, %796
  %807 = fmul float %794, %771
  %808 = fsub float %806, %807
  %809 = fmul float %794, %770
  %810 = fmul float %769, %795
  %811 = fsub float %809, %810
  %812 = fmul float %805, %8
  %813 = fmul float %808, %9
  %814 = fadd float %812, %813
  %815 = fmul float %811, %10
  %816 = fadd float %815, %814
  %817 = fmul float %816, %793
  %818 = fmul float %772, %805
  %819 = fmul float %773, %808
  %820 = fadd float %818, %819
  %821 = fmul float %774, %811
  %822 = fadd float %821, %820
  %823 = fmul float %822, %793
  %824 = bitcast float %823 to i32
  %825 = zext i32 %824 to i64
  %826 = fcmp oge float %802, 0.000000e+00
  %827 = fcmp oge float %817, 0.000000e+00
  %828 = and i1 %826, %827
  %829 = fadd float %802, %817
  %830 = fcmp ole float %829, 1.000000e+00
  %831 = and i1 %828, %830
  %832 = fmul float %823, %8
  %833 = fmul float %823, %9
  %834 = fmul float %823, %10
  %835 = fadd float %832, %5
  %836 = fadd float %833, %6
  %837 = fadd float %834, %7
  %838 = fsub float %835, %469
  %839 = fsub float %836, %474
  %840 = fsub float %837, %479
  %841 = fmul float %490, %838
  %842 = fmul float %491, %839
  %843 = fadd float %841, %842
  %844 = fmul float %492, %840
  %845 = fadd float %844, %843
  %846 = fdiv float %845, %488
  %847 = tail call float @llvm.minnum.f32(float %846, float 1.000000e+00)
  %848 = tail call float @llvm.maxnum.f32(float %847, float 0.000000e+00)
  %849 = fadd float %848, %578
  %850 = fmul float %849, 6.250000e-02
  %851 = bitcast float %850 to i32
  %852 = fcmp oge float %823, %11
  %853 = trunc i64 %445 to i32
  %854 = bitcast i32 %853 to float
  %855 = fcmp ole float %823, %854
  %856 = and i1 %852, %855
  %857 = and i1 %856, %831
  %858 = and i1 %791, %857
  %859 = zext i1 %858 to i64
  %860 = or i64 %446, %859
  %861 = select i1 %858, i64 %825, i64 %445
  %862 = select i1 %858, i32 %851, i32 %444
  %863 = fsub float %757, %763
  %864 = fsub float %758, %764
  %865 = fsub float %759, %765
  %866 = fsub float %766, %763
  %867 = fsub float %767, %764
  %868 = fsub float %768, %765
  %869 = fmul float %868, %9
  %870 = fmul float %867, %10
  %871 = fsub float %869, %870
  %872 = fmul float %866, %10
  %873 = fmul float %868, %8
  %874 = fsub float %872, %873
  %875 = fmul float %867, %8
  %876 = fmul float %866, %9
  %877 = fsub float %875, %876
  %878 = fmul float %863, %871
  %879 = fmul float %864, %874
  %880 = fadd float %878, %879
  %881 = fmul float %865, %877
  %882 = fadd float %881, %880
  %883 = tail call float @llvm.fabs.f32(float %882)
  %884 = fcmp ogt float %883, 0x3D71979980000000
  %885 = and i1 %745, %884
  %886 = fdiv float 1.000000e+00, %882
  %887 = select i1 %885, float %886, float 1.000000e+00
  %888 = fsub float %5, %763
  %889 = fsub float %6, %764
  %890 = fsub float %7, %765
  %891 = fmul float %888, %871
  %892 = fmul float %889, %874
  %893 = fadd float %891, %892
  %894 = fmul float %890, %877
  %895 = fadd float %894, %893
  %896 = fmul float %895, %887
  %897 = fmul float %889, %865
  %898 = fmul float %864, %890
  %899 = fsub float %897, %898
  %900 = fmul float %863, %890
  %901 = fmul float %888, %865
  %902 = fsub float %900, %901
  %903 = fmul float %888, %864
  %904 = fmul float %863, %889
  %905 = fsub float %903, %904
  %906 = fmul float %899, %8
  %907 = fmul float %902, %9
  %908 = fadd float %906, %907
  %909 = fmul float %905, %10
  %910 = fadd float %909, %908
  %911 = fmul float %910, %887
  %912 = fmul float %866, %899
  %913 = fmul float %867, %902
  %914 = fadd float %912, %913
  %915 = fmul float %868, %905
  %916 = fadd float %915, %914
  %917 = fmul float %916, %887
  %918 = bitcast float %917 to i32
  %919 = zext i32 %918 to i64
  %920 = fcmp oge float %896, 0.000000e+00
  %921 = fcmp oge float %911, 0.000000e+00
  %922 = and i1 %920, %921
  %923 = fadd float %896, %911
  %924 = fcmp ole float %923, 1.000000e+00
  %925 = and i1 %922, %924
  %926 = fmul float %917, %8
  %927 = fmul float %917, %9
  %928 = fmul float %917, %10
  %929 = fadd float %926, %5
  %930 = fadd float %927, %6
  %931 = fadd float %928, %7
  %932 = fsub float %929, %469
  %933 = fsub float %930, %474
  %934 = fsub float %931, %479
  %935 = fmul float %490, %932
  %936 = fmul float %491, %933
  %937 = fadd float %935, %936
  %938 = fmul float %492, %934
  %939 = fadd float %938, %937
  %940 = fdiv float %939, %488
  %941 = tail call float @llvm.minnum.f32(float %940, float 1.000000e+00)
  %942 = tail call float @llvm.maxnum.f32(float %941, float 0.000000e+00)
  %943 = fadd float %942, %578
  %944 = fmul float %943, 6.250000e-02
  %945 = bitcast float %944 to i32
  %946 = fcmp oge float %917, %11
  %947 = trunc i64 %861 to i32
  %948 = bitcast i32 %947 to float
  %949 = fcmp ole float %917, %948
  %950 = and i1 %946, %949
  %951 = and i1 %925, %950
  %952 = and i1 %885, %951
  %953 = zext i1 %952 to i64
  %954 = or i64 %860, %953
  %955 = select i1 %952, i64 %919, i64 %861
  %956 = select i1 %952, i32 %945, i32 %862
  %957 = icmp eq i32 %454, 16
  br i1 %957, label %1122, label %439, !llvm.loop !35

958:                                              ; preds = %1099, %698
  %959 = phi i1 [ true, %698 ], [ false, %1099 ]
  %960 = phi i32 [ 0, %698 ], [ 1, %1099 ]
  %961 = phi i32 [ %726, %698 ], [ %1120, %1099 ]
  %962 = phi i64 [ %725, %698 ], [ %1118, %1099 ]
  %963 = phi i64 [ %724, %698 ], [ %1117, %1099 ]
  %964 = select i1 %959, i64 %449, i64 %457
  %965 = select i1 %959, i64 %451, i64 %459
  %966 = select i1 %959, i64 %453, i64 %461
  %967 = select i1 %959, i64 %463, i64 %465
  %968 = trunc i64 %964 to i32
  %969 = bitcast i32 %968 to float
  %970 = fsub float %5, %969
  %971 = trunc i64 %965 to i32
  %972 = bitcast i32 %971 to float
  %973 = fsub float %6, %972
  %974 = trunc i64 %966 to i32
  %975 = bitcast i32 %974 to float
  %976 = fsub float %7, %975
  %977 = fmul float %970, %8
  %978 = fmul float %973, %9
  %979 = fadd float %977, %978
  %980 = fmul float %976, %10
  %981 = fadd float %980, %979
  %982 = fmul float %970, %970
  %983 = fmul float %973, %973
  %984 = fadd float %982, %983
  %985 = fmul float %976, %976
  %986 = fadd float %985, %984
  %987 = trunc i64 %967 to i32
  %988 = bitcast i32 %987 to float
  %989 = fmul float %988, %988
  %990 = fsub float %986, %989
  %991 = fmul float %981, %981
  %992 = fmul float %320, %990
  %993 = fsub float %991, %992
  %994 = fcmp oge float %993, 0.000000e+00
  %995 = and i1 %322, %994
  %996 = tail call float @llvm.maxnum.f32(float %993, float 0.000000e+00)
  %997 = tail call float @llvm.sqrt.f32(float %996)
  %998 = fsub float 0.000000e+00, %981
  %999 = select i1 %995, float %320, float 1.000000e+00
  %1000 = add nuw nsw i32 %960, %440
  %1001 = icmp ugt i32 %1000, 4
  %1002 = icmp ult i32 %1000, 12
  %1003 = sitofp i32 %1000 to float
  %1004 = fmul float %1003, 6.250000e-02
  %1005 = bitcast float %1004 to i32
  %1006 = fadd float %998, %997
  %1007 = fdiv float %1006, %999
  %1008 = bitcast float %1007 to i32
  %1009 = zext i32 %1008 to i64
  %1010 = fmul float %1007, %8
  %1011 = fmul float %1007, %9
  %1012 = fmul float %1007, %10
  %1013 = fadd float %1010, %5
  %1014 = fadd float %1011, %6
  %1015 = fadd float %1012, %7
  br i1 %1001, label %1027, label %1016

1016:                                             ; preds = %958
  %1017 = fsub float %1013, %169
  %1018 = fsub float %1014, %174
  %1019 = fsub float %1015, %179
  %1020 = fmul float %212, %1017
  %1021 = fmul float %213, %1018
  %1022 = fadd float %1020, %1021
  %1023 = fmul float %214, %1019
  %1024 = fadd float %1023, %1022
  %1025 = fcmp oge float %1024, 0.000000e+00
  %1026 = zext i1 %1025 to i64
  br label %1027

1027:                                             ; preds = %1016, %958
  %1028 = phi i64 [ %1026, %1016 ], [ 1, %958 ]
  br i1 %1002, label %1042, label %1029

1029:                                             ; preds = %1027
  %1030 = fsub float %1013, %184
  %1031 = fsub float %1014, %189
  %1032 = fsub float %1015, %194
  %1033 = fmul float %217, %1030
  %1034 = fmul float %218, %1031
  %1035 = fadd float %1033, %1034
  %1036 = fmul float %219, %1032
  %1037 = fadd float %1036, %1035
  %1038 = fcmp ole float %1037, 0.000000e+00
  %1039 = icmp ne i64 %1028, 0
  %1040 = and i1 %1038, %1039
  %1041 = zext i1 %1040 to i64
  br label %1042

1042:                                             ; preds = %1029, %1027
  %1043 = phi i64 [ %1041, %1029 ], [ %1028, %1027 ]
  %1044 = or i64 %1043, %313
  %1045 = icmp ne i64 %1044, 0
  %1046 = fmul float %320, %1007
  %1047 = fadd float %981, %1046
  %1048 = fcmp olt float %1047, 0.000000e+00
  %1049 = and i1 %1048, %1045
  %1050 = fcmp olt float %1007, %315
  %1051 = and i1 %1050, %1049
  %1052 = fcmp oge float %1007, %11
  %1053 = trunc i64 %962 to i32
  %1054 = bitcast i32 %1053 to float
  %1055 = fcmp ole float %1007, %1054
  %1056 = and i1 %1055, %1052
  %1057 = and i1 %1056, %1051
  %1058 = and i1 %995, %1057
  %1059 = zext i1 %1058 to i64
  %1060 = or i64 %963, %1059
  %1061 = icmp ne i64 %1060, 0
  %1062 = select i1 %1058, i64 %1009, i64 %962
  %1063 = fsub float %998, %997
  %1064 = fdiv float %1063, %999
  %1065 = bitcast float %1064 to i32
  %1066 = zext i32 %1065 to i64
  %1067 = fmul float %1064, %8
  %1068 = fmul float %1064, %9
  %1069 = fmul float %1064, %10
  %1070 = fadd float %1067, %5
  %1071 = fadd float %1068, %6
  %1072 = fadd float %1069, %7
  br i1 %1001, label %1084, label %1073

1073:                                             ; preds = %1042
  %1074 = fsub float %1070, %169
  %1075 = fsub float %1071, %174
  %1076 = fsub float %1072, %179
  %1077 = fmul float %212, %1074
  %1078 = fmul float %213, %1075
  %1079 = fadd float %1077, %1078
  %1080 = fmul float %214, %1076
  %1081 = fadd float %1080, %1079
  %1082 = fcmp oge float %1081, 0.000000e+00
  %1083 = zext i1 %1082 to i64
  br label %1084

1084:                                             ; preds = %1073, %1042
  %1085 = phi i64 [ %1083, %1073 ], [ 1, %1042 ]
  br i1 %1002, label %1099, label %1086

1086:                                             ; preds = %1084
  %1087 = fsub float %1070, %184
  %1088 = fsub float %1071, %189
  %1089 = fsub float %1072, %194
  %1090 = fmul float %217, %1087
  %1091 = fmul float %218, %1088
  %1092 = fadd float %1090, %1091
  %1093 = fmul float %219, %1089
  %1094 = fadd float %1093, %1092
  %1095 = fcmp ole float %1094, 0.000000e+00
  %1096 = icmp ne i64 %1085, 0
  %1097 = and i1 %1095, %1096
  %1098 = zext i1 %1097 to i64
  br label %1099

1099:                                             ; preds = %1086, %1084
  %1100 = phi i64 [ %1098, %1086 ], [ %1085, %1084 ]
  %1101 = or i64 %1100, %313
  %1102 = icmp ne i64 %1101, 0
  %1103 = fmul float %320, %1064
  %1104 = fadd float %981, %1103
  %1105 = fcmp olt float %1104, 0.000000e+00
  %1106 = and i1 %1105, %1102
  %1107 = fcmp olt float %1064, %315
  %1108 = and i1 %1107, %1106
  %1109 = fcmp oge float %1064, %11
  %1110 = trunc i64 %1062 to i32
  %1111 = bitcast i32 %1110 to float
  %1112 = fcmp ole float %1064, %1111
  %1113 = and i1 %1109, %1112
  %1114 = and i1 %1113, %1108
  %1115 = and i1 %995, %1114
  %1116 = or i1 %1061, %1115
  %1117 = zext i1 %1116 to i64
  %1118 = select i1 %1115, i64 %1066, i64 %1062
  %1119 = select i1 %1114, i1 %995, i1 %1058
  %1120 = select i1 %1119, i32 %1005, i32 %961
  %1121 = and i1 %727, %959
  br i1 %1121, label %958, label %728, !llvm.loop !36

1122:                                             ; preds = %728
  %1123 = icmp eq i32 %1402, 1
  %1124 = bitcast float %241 to i32
  %1125 = zext i32 %1124 to i64
  %1126 = trunc i64 %1118 to i32
  %1127 = bitcast i32 %1126 to float
  %1128 = fcmp ole float %241, %1127
  %1129 = and i1 %248, %1128
  %1130 = and i1 %257, %1129
  %1131 = and i1 %1123, %1130
  %1132 = and i1 %258, %1131
  %1133 = and i1 %233, %1132
  %1134 = select i1 %1133, i64 %1125, i64 %1118
  %1135 = trunc i64 %1134 to i32
  %1136 = bitcast i32 %1135 to float
  %1137 = fcmp ole float %284, %1136
  %1138 = and i1 %291, %1137
  %1139 = and i1 %300, %1138
  %1140 = and i1 %1123, %1139
  %1141 = and i1 %301, %1140
  %1142 = and i1 %276, %1141
  %1143 = fcmp ogt float %320, 0x3BC79CA100000000
  %1144 = select i1 %1143, float %320, float 1.000000e+00
  %1145 = fsub float %169, %5
  %1146 = fsub float %174, %6
  %1147 = fsub float %179, %7
  %1148 = fmul float %1145, %8
  %1149 = fmul float %1146, %9
  %1150 = fadd float %1148, %1149
  %1151 = fmul float %1147, %10
  %1152 = fadd float %1150, %1151
  %1153 = fdiv float %1152, %1144
  %1154 = bitcast float %1153 to i32
  %1155 = zext i32 %1154 to i64
  %1156 = fmul float %1153, %8
  %1157 = fmul float %1153, %9
  %1158 = fmul float %1153, %10
  %1159 = fadd float %1156, %5
  %1160 = fadd float %1157, %6
  %1161 = fadd float %1158, %7
  %1162 = fsub float %1159, %169
  %1163 = fsub float %1160, %174
  %1164 = fsub float %1161, %179
  %1165 = fmul float %255, 0x3F50624DE0000000
  %1166 = fmul float %1162, %212
  %1167 = fmul float %1163, %213
  %1168 = fadd float %1166, %1167
  %1169 = fmul float %1164, %214
  %1170 = fadd float %1169, %1168
  %1171 = fcmp ole float %1170, %1165
  %1172 = fmul float %1162, %1162
  %1173 = fmul float %1163, %1163
  %1174 = fadd float %1172, %1173
  %1175 = fmul float %1164, %1164
  %1176 = fadd float %1175, %1174
  %1177 = fcmp ole float %1176, %256
  %1178 = and i1 %1177, %1171
  %1179 = fcmp oge float %1153, %11
  %1180 = trunc i64 %955 to i32
  %1181 = bitcast i32 %1180 to float
  %1182 = fcmp ole float %1153, %1181
  %1183 = and i1 %1179, %1182
  %1184 = and i1 %1178, %1183
  %1185 = and i1 %312, %1184
  %1186 = and i1 %1143, %1185
  %1187 = select i1 %1186, i64 %1155, i64 %955
  %1188 = fsub float %184, %5
  %1189 = fsub float %189, %6
  %1190 = fsub float %194, %7
  %1191 = fmul float %1188, %8
  %1192 = fmul float %1189, %9
  %1193 = fadd float %1191, %1192
  %1194 = fmul float %1190, %10
  %1195 = fadd float %1193, %1194
  %1196 = fdiv float %1195, %1144
  %1197 = fmul float %1196, %8
  %1198 = fmul float %1196, %9
  %1199 = fmul float %1196, %10
  %1200 = fadd float %1197, %5
  %1201 = fadd float %1198, %6
  %1202 = fadd float %1199, %7
  %1203 = fsub float %1200, %184
  %1204 = fsub float %1201, %189
  %1205 = fsub float %1202, %194
  %1206 = fmul float %298, 0x3F50624DE0000000
  %1207 = fmul float %1203, %217
  %1208 = fmul float %1204, %218
  %1209 = fadd float %1207, %1208
  %1210 = fmul float %1205, %219
  %1211 = fadd float %1210, %1209
  %1212 = fsub float 0.000000e+00, %1206
  %1213 = fcmp ole float %1212, %1211
  %1214 = fmul float %1203, %1203
  %1215 = fmul float %1204, %1204
  %1216 = fadd float %1214, %1215
  %1217 = fmul float %1205, %1205
  %1218 = fadd float %1217, %1216
  %1219 = fcmp ole float %1218, %299
  %1220 = and i1 %1219, %1213
  %1221 = fcmp oge float %1196, %11
  %1222 = trunc i64 %1187 to i32
  %1223 = bitcast i32 %1222 to float
  %1224 = fcmp ole float %1196, %1223
  %1225 = and i1 %1221, %1224
  %1226 = and i1 %1220, %1225
  %1227 = and i1 %312, %1226
  %1228 = and i1 %1143, %1227
  %1229 = or i1 %1186, %1228
  %1230 = zext i1 %1229 to i64
  %1231 = or i64 %954, %1230
  %1232 = or i1 %1116, %1133
  %1233 = or i1 %1232, %1142
  %1234 = zext i1 %1233 to i64
  %1235 = and i32 %33, 32
  %1236 = icmp eq i32 %1235, 0
  %1237 = select i1 %1236, i64 %1234, i64 %1231
  call void @llvm.lifetime.end.p0(i64 136, ptr nonnull %17) #1
  call void @llvm.lifetime.end.p0(i64 408, ptr nonnull %16) #1
  %1238 = icmp eq i64 %1237, 0
  br i1 %1238, label %1428, label %1414

1239:                                             ; preds = %61
  %1240 = load i16, ptr addrspace(1) %80, align 2, !tbaa !37
  %1241 = tail call float @llvm.convert.from.fp16.f32(i16 %1240)
  br label %1244

1242:                                             ; preds = %61
  %1243 = load float, ptr addrspace(1) %80, align 4, !tbaa !39
  br label %1244

1244:                                             ; preds = %1242, %1239
  %1245 = phi float [ %1241, %1239 ], [ %1243, %1242 ]
  %1246 = add i64 %79, %67
  %1247 = inttoptr i64 %1246 to ptr addrspace(1)
  br i1 %46, label %1251, label %1248

1248:                                             ; preds = %1244
  %1249 = load i16, ptr addrspace(1) %1247, align 2, !tbaa !37
  %1250 = tail call float @llvm.convert.from.fp16.f32(i16 %1249)
  br label %1253

1251:                                             ; preds = %1244
  %1252 = load float, ptr addrspace(1) %1247, align 4, !tbaa !39
  br label %1253

1253:                                             ; preds = %1251, %1248
  %1254 = phi float [ %1250, %1248 ], [ %1252, %1251 ]
  %1255 = add i64 %79, %69
  %1256 = inttoptr i64 %1255 to ptr addrspace(1)
  br i1 %46, label %1260, label %1257

1257:                                             ; preds = %1253
  %1258 = load i16, ptr addrspace(1) %1256, align 2, !tbaa !37
  %1259 = tail call float @llvm.convert.from.fp16.f32(i16 %1258)
  br label %1262

1260:                                             ; preds = %1253
  %1261 = load float, ptr addrspace(1) %1256, align 4, !tbaa !39
  br label %1262

1262:                                             ; preds = %1260, %1257
  %1263 = phi float [ %1259, %1257 ], [ %1261, %1260 ]
  %1264 = mul nuw i64 %74, %77
  %1265 = add i64 %1264, %71
  %1266 = inttoptr i64 %1265 to ptr addrspace(1)
  br i1 %76, label %1270, label %1267

1267:                                             ; preds = %1262
  %1268 = load i16, ptr addrspace(1) %1266, align 2, !tbaa !37
  %1269 = tail call float @llvm.convert.from.fp16.f32(i16 %1268)
  br label %1272

1270:                                             ; preds = %1262
  %1271 = load float, ptr addrspace(1) %1266, align 4, !tbaa !39
  br label %1272

1272:                                             ; preds = %1270, %1267
  %1273 = phi float [ %1269, %1267 ], [ %1271, %1270 ]
  %1274 = icmp ugt i32 %44, 1
  %1275 = zext i1 %1274 to i32
  %1276 = add i32 %62, %1275
  %1277 = zext i32 %1276 to i64
  %1278 = mul nuw i64 %66, %1277
  %1279 = add i64 %1278, %63
  %1280 = inttoptr i64 %1279 to ptr addrspace(1)
  br i1 %46, label %1284, label %1281

1281:                                             ; preds = %1272
  %1282 = load i16, ptr addrspace(1) %1280, align 2, !tbaa !37
  %1283 = tail call float @llvm.convert.from.fp16.f32(i16 %1282)
  br label %1286

1284:                                             ; preds = %1272
  %1285 = load float, ptr addrspace(1) %1280, align 4, !tbaa !39
  br label %1286

1286:                                             ; preds = %1284, %1281
  %1287 = phi float [ %1283, %1281 ], [ %1285, %1284 ]
  %1288 = add i64 %1279, %67
  %1289 = inttoptr i64 %1288 to ptr addrspace(1)
  br i1 %46, label %1293, label %1290

1290:                                             ; preds = %1286
  %1291 = load i16, ptr addrspace(1) %1289, align 2, !tbaa !37
  %1292 = tail call float @llvm.convert.from.fp16.f32(i16 %1291)
  br label %1295

1293:                                             ; preds = %1286
  %1294 = load float, ptr addrspace(1) %1289, align 4, !tbaa !39
  br label %1295

1295:                                             ; preds = %1293, %1290
  %1296 = phi float [ %1292, %1290 ], [ %1294, %1293 ]
  %1297 = add i64 %1279, %69
  %1298 = inttoptr i64 %1297 to ptr addrspace(1)
  br i1 %46, label %1302, label %1299

1299:                                             ; preds = %1295
  %1300 = load i16, ptr addrspace(1) %1298, align 2, !tbaa !37
  %1301 = tail call float @llvm.convert.from.fp16.f32(i16 %1300)
  br label %1304

1302:                                             ; preds = %1295
  %1303 = load float, ptr addrspace(1) %1298, align 4, !tbaa !39
  br label %1304

1304:                                             ; preds = %1302, %1299
  %1305 = phi float [ %1301, %1299 ], [ %1303, %1302 ]
  %1306 = mul nuw i64 %74, %1277
  %1307 = add i64 %1306, %71
  %1308 = inttoptr i64 %1307 to ptr addrspace(1)
  br i1 %76, label %1312, label %1309

1309:                                             ; preds = %1304
  %1310 = load i16, ptr addrspace(1) %1308, align 2, !tbaa !37
  %1311 = tail call float @llvm.convert.from.fp16.f32(i16 %1310)
  br label %1314

1312:                                             ; preds = %1304
  %1313 = load float, ptr addrspace(1) %1308, align 4, !tbaa !39
  br label %1314

1314:                                             ; preds = %1312, %1309
  %1315 = phi float [ %1311, %1309 ], [ %1313, %1312 ]
  %1316 = icmp ugt i32 %44, 2
  %1317 = select i1 %1316, i32 2, i32 0
  %1318 = add i32 %1317, %62
  %1319 = zext i32 %1318 to i64
  %1320 = mul nuw i64 %66, %1319
  %1321 = add i64 %1320, %63
  %1322 = inttoptr i64 %1321 to ptr addrspace(1)
  br i1 %46, label %1326, label %1323

1323:                                             ; preds = %1314
  %1324 = load i16, ptr addrspace(1) %1322, align 2, !tbaa !37
  %1325 = tail call float @llvm.convert.from.fp16.f32(i16 %1324)
  br label %1328

1326:                                             ; preds = %1314
  %1327 = load float, ptr addrspace(1) %1322, align 4, !tbaa !39
  br label %1328

1328:                                             ; preds = %1326, %1323
  %1329 = phi float [ %1325, %1323 ], [ %1327, %1326 ]
  %1330 = add i64 %1321, %67
  %1331 = inttoptr i64 %1330 to ptr addrspace(1)
  br i1 %46, label %1335, label %1332

1332:                                             ; preds = %1328
  %1333 = load i16, ptr addrspace(1) %1331, align 2, !tbaa !37
  %1334 = tail call float @llvm.convert.from.fp16.f32(i16 %1333)
  br label %1337

1335:                                             ; preds = %1328
  %1336 = load float, ptr addrspace(1) %1331, align 4, !tbaa !39
  br label %1337

1337:                                             ; preds = %1335, %1332
  %1338 = phi float [ %1334, %1332 ], [ %1336, %1335 ]
  %1339 = add i64 %1321, %69
  %1340 = inttoptr i64 %1339 to ptr addrspace(1)
  br i1 %46, label %1344, label %1341

1341:                                             ; preds = %1337
  %1342 = load i16, ptr addrspace(1) %1340, align 2, !tbaa !37
  %1343 = tail call float @llvm.convert.from.fp16.f32(i16 %1342)
  br label %1346

1344:                                             ; preds = %1337
  %1345 = load float, ptr addrspace(1) %1340, align 4, !tbaa !39
  br label %1346

1346:                                             ; preds = %1344, %1341
  %1347 = phi float [ %1343, %1341 ], [ %1345, %1344 ]
  %1348 = mul nuw i64 %74, %1319
  %1349 = add i64 %1348, %71
  %1350 = inttoptr i64 %1349 to ptr addrspace(1)
  br i1 %76, label %1354, label %1351

1351:                                             ; preds = %1346
  %1352 = load i16, ptr addrspace(1) %1350, align 2, !tbaa !37
  %1353 = tail call float @llvm.convert.from.fp16.f32(i16 %1352)
  br label %1356

1354:                                             ; preds = %1346
  %1355 = load float, ptr addrspace(1) %1350, align 4, !tbaa !39
  br label %1356

1356:                                             ; preds = %1354, %1351
  %1357 = phi float [ %1353, %1351 ], [ %1355, %1354 ]
  %1358 = icmp ugt i32 %44, 3
  %1359 = select i1 %1358, i32 3, i32 0
  %1360 = add i32 %1359, %62
  %1361 = zext i32 %1360 to i64
  %1362 = mul nuw i64 %66, %1361
  %1363 = add i64 %1362, %63
  %1364 = inttoptr i64 %1363 to ptr addrspace(1)
  br i1 %46, label %1368, label %1365

1365:                                             ; preds = %1356
  %1366 = load i16, ptr addrspace(1) %1364, align 2, !tbaa !37
  %1367 = tail call float @llvm.convert.from.fp16.f32(i16 %1366)
  br label %1370

1368:                                             ; preds = %1356
  %1369 = load float, ptr addrspace(1) %1364, align 4, !tbaa !39
  br label %1370

1370:                                             ; preds = %1368, %1365
  %1371 = phi float [ %1367, %1365 ], [ %1369, %1368 ]
  %1372 = add i64 %1363, %67
  %1373 = inttoptr i64 %1372 to ptr addrspace(1)
  br i1 %46, label %1377, label %1374

1374:                                             ; preds = %1370
  %1375 = load i16, ptr addrspace(1) %1373, align 2, !tbaa !37
  %1376 = tail call float @llvm.convert.from.fp16.f32(i16 %1375)
  br label %1379

1377:                                             ; preds = %1370
  %1378 = load float, ptr addrspace(1) %1373, align 4, !tbaa !39
  br label %1379

1379:                                             ; preds = %1377, %1374
  %1380 = phi float [ %1376, %1374 ], [ %1378, %1377 ]
  %1381 = add i64 %1363, %69
  %1382 = inttoptr i64 %1381 to ptr addrspace(1)
  br i1 %46, label %1386, label %1383

1383:                                             ; preds = %1379
  %1384 = load i16, ptr addrspace(1) %1382, align 2, !tbaa !37
  %1385 = tail call float @llvm.convert.from.fp16.f32(i16 %1384)
  br label %1388

1386:                                             ; preds = %1379
  %1387 = load float, ptr addrspace(1) %1382, align 4, !tbaa !39
  br label %1388

1388:                                             ; preds = %1386, %1383
  %1389 = phi float [ %1385, %1383 ], [ %1387, %1386 ]
  %1390 = mul nuw i64 %74, %1361
  %1391 = add i64 %1390, %71
  %1392 = inttoptr i64 %1391 to ptr addrspace(1)
  br i1 %76, label %1396, label %1393

1393:                                             ; preds = %1388
  %1394 = load i16, ptr addrspace(1) %1392, align 2, !tbaa !37
  %1395 = tail call float @llvm.convert.from.fp16.f32(i16 %1394)
  br label %1398

1396:                                             ; preds = %1388
  %1397 = load float, ptr addrspace(1) %1392, align 4, !tbaa !39
  br label %1398

1398:                                             ; preds = %1396, %1393
  %1399 = phi float [ %1395, %1393 ], [ %1397, %1396 ]
  %1400 = and i32 %33, 3
  %1401 = lshr i32 %33, 6
  %1402 = and i32 %1401, 3
  %1403 = bitcast float %12 to i32
  call void @llvm.lifetime.start.p0(i64 408, ptr nonnull %16) #1
  call void @llvm.lifetime.start.p0(i64 136, ptr nonnull %17) #1
  %1404 = icmp eq i32 %1400, 3
  %1405 = icmp eq i32 %1400, 0
  %1406 = icmp eq i32 %1400, 1
  %1407 = icmp eq i32 %44, 3
  %1408 = icmp eq i32 %44, 4
  %1409 = and i1 %1404, %1407
  %1410 = and i1 %1404, %1408
  %1411 = and i1 %1405, %1407
  %1412 = and i1 %1405, %1408
  %1413 = and i1 %1406, %1408
  br label %323

1414:                                             ; preds = %1122
  %1415 = select i1 %1133, i32 0, i32 %1120
  %1416 = select i1 %1142, i32 1065353216, i32 %1415
  %1417 = select i1 %1186, i32 0, i32 %956
  %1418 = select i1 %1228, i32 1065353216, i32 %1417
  %1419 = select i1 %1236, i32 %1416, i32 %1418
  %1420 = bitcast float %284 to i32
  %1421 = zext i32 %1420 to i64
  %1422 = select i1 %1142, i64 %1421, i64 %1134
  %1423 = bitcast float %1196 to i32
  %1424 = zext i32 %1423 to i64
  %1425 = select i1 %1228, i64 %1424, i64 %1187
  %1426 = select i1 %1236, i64 %1422, i64 %1425
  %1427 = trunc i64 %1426 to i32
  store i32 %1427, ptr %13, align 4, !tbaa !39
  store i32 %1419, ptr %14, align 4, !tbaa !39
  br label %1428

1428:                                             ; preds = %1414, %1122, %38, %35, %28, %22, %15
  %1429 = phi i32 [ 0, %15 ], [ 0, %22 ], [ 0, %28 ], [ 2, %35 ], [ 2, %38 ], [ 1, %1414 ], [ 2, %1122 ]
  ret i32 %1429
}

; Function Attrs: nocallback nofree nosync nounwind speculatable willreturn memory(none)
declare float @llvm.sqrt.f32(float) #3

; Function Attrs: nocallback nofree nosync nounwind speculatable willreturn memory(none)
declare float @llvm.minnum.f32(float, float) #3

; Function Attrs: nocallback nofree nosync nounwind speculatable willreturn memory(none)
declare float @llvm.maxnum.f32(float, float) #3

; Function Attrs: nocallback nofree nosync nounwind willreturn memory(argmem: readwrite)
declare void @llvm.lifetime.end.p0(i64 immarg, ptr nocapture) #5

; Function Attrs: nocallback nofree nosync nounwind willreturn memory(none)
declare float @llvm.convert.from.fp16.f32(i16) #6

; Function Attrs: nocallback nofree nosync nounwind willreturn memory(argmem: readwrite)
declare void @llvm.lifetime.start.p0(i64 immarg, ptr nocapture) #5

attributes #0 = { noinline }
attributes #1 = { nounwind }
attributes #2 = { nounwind memory(none) }
attributes #3 = { nocallback nofree nosync nounwind speculatable willreturn memory(none) }
attributes #4 = { nofree norecurse nosync nounwind memory(read, argmem: readwrite, inaccessiblemem: none) "no-trapping-math"="true" }
attributes #5 = { nocallback nofree nosync nounwind willreturn memory(argmem: readwrite) }
attributes #6 = { nocallback nofree nosync nounwind willreturn memory(none) }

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
!9 = distinct !{!9, !"air-alias-scopes(rayCurve)"}
!10 = !{!11}
!11 = distinct !{!11, !9, !"air-alias-scope-arg(0)"}
!12 = !{!13, !13, i64 0}
!13 = !{!"long long", !14, i64 0}
!14 = !{!"omnipotent char", !15, i64 0}
!15 = !{!"Simple C/C++ TBAA"}
!16 = !{!17, !18, i64 32}
!17 = !{!"entry", !13, i64 0, !13, i64 8, !13, i64 16, !18, i64 24, !18, i64 28, !18, i64 32, !18, i64 36}
!18 = !{!"int", !14, i64 0}
!19 = !{!17, !18, i64 36}
!20 = !{!17, !13, i64 16}
!21 = !{!18, !18, i64 0}
!22 = !{!23, !23, i64 0}
!23 = !{!"short", !14, i64 0}
!24 = !{!17, !13, i64 0}
!25 = !{!17, !18, i64 24}
!26 = !{!17, !13, i64 8}
!27 = !{!17, !18, i64 28}
!28 = !{i64 0, i64 8, !29, i64 8, i64 8, !29, i64 16, i64 8, !29}
!29 = !{!30, !30, i64 0}
!30 = !{!"long", !14, i64 0}
!31 = !{i64 0, i64 8, !29, i64 8, i64 8, !29}
!32 = !{i64 0, i64 8, !29}
!33 = distinct !{!33, !34}
!34 = !{!"llvm.loop.mustprogress"}
!35 = distinct !{!35, !34}
!36 = distinct !{!36, !34}
!37 = !{!38, !38, i64 0}
!38 = !{!"__fp16", !14, i64 0}
!39 = !{!40, !40, i64 0}
!40 = !{!"float", !14, i64 0}
