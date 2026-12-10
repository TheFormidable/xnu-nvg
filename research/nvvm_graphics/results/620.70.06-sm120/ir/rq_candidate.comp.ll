; ModuleID = '/tmp/rq-out/rq_candidate.comp.bc'
source_filename = "SPIR-V"
target datalayout = "e-p:64:64:64-p1:64:64:64-p3:32:32:32-p4:32:32:32-p5:32:32:32-i1:8:8-i8:8:8-i16:16:16-i32:32:32-i64:64:64-f32:32:32-f64:64:64-v16:16:16-v32:32:32-v64:64:64-v128:128:128-n32-a:8:8"
target triple = "nvsass-nvidia-spirv"

%R = type { [0 x <4 x float>] }
%struct.RTCRayQuery = type { i64, [12 x i32], [3 x float], float, [3 x float], float, i16, i8, i8, i8, i8, i8, i8, float, i32, i32, i32, i32, i32, i32, i32, i32, [3 x float], [3 x float], [3 x float], [3 x float], float, float, float, float, i32, i64, [2 x i32], [2 x i32] }
%O = type { [0 x <4 x i32>] }

@gl_GlobalInvocationID = internal addrspace(1) global <3 x i32> undef
@rays = internal addrspace(1) global %R undef
@q = internal addrspace(5) global %struct.RTCRayQuery undef
@tlas = internal addrspace(4) constant i64 undef
@res = internal addrspace(1) global %O undef

; Function Attrs: noinline
define void @main_4() #0 {
BB-5:
  %tb = alloca float, align 4
  %box = alloca i32, align 4
  %tri = alloca i32, align 4
  %n = alloca i32, align 4
  %d = alloca <4 x float>, align 16
  %a = alloca <4 x float>, align 16
  %i = alloca i32, align 4
  %0 = call ptr @nv.glv.globalvaraddrspacecastq(ptr addrspace(5) @q)
  %1 = call ptr addrspace(1) @nv.glv.accesschain._p1_i._p1._v3i.2_i(ptr addrspace(1) @gl_GlobalInvocationID, <3 x i32> undef, i32 0, i32 0)
  %2 = call i32 @llvm.nvvm.read.sreg.i32(i32 44)
  %3 = insertelement <3 x i32> undef, i32 %2, i32 0
  %4 = call i32 @llvm.nvvm.read.sreg.i32(i32 45)
  %5 = insertelement <3 x i32> %3, i32 %4, i32 1
  %6 = call i32 @llvm.nvvm.read.sreg.i32(i32 46)
  %7 = insertelement <3 x i32> %5, i32 %6, i32 2
  %8 = call <3 x i32> @nv.glv.adjust_workgroup_id(<3 x i32> %7)
  %9 = call <3 x i32> @nv.glv.work.group.offset()
  %10 = call i32 @llvm.nvvm.read.sreg.i32(i32 41)
  %11 = insertelement <3 x i32> undef, i32 %10, i32 0
  %12 = call i32 @llvm.nvvm.read.sreg.i32(i32 42)
  %13 = insertelement <3 x i32> %11, i32 %12, i32 1
  %14 = call i32 @llvm.nvvm.read.sreg.i32(i32 43)
  %15 = insertelement <3 x i32> %13, i32 %14, i32 2
  %16 = call <3 x i32> @nv.glv.adjust_workgroup_size(<3 x i32> %15)
  %17 = call i32 @llvm.nvvm.read.sreg.i32(i32 38)
  %18 = insertelement <3 x i32> undef, i32 %17, i32 0
  %19 = call i32 @llvm.nvvm.read.sreg.i32(i32 39)
  %20 = insertelement <3 x i32> %18, i32 %19, i32 1
  %21 = call i32 @llvm.nvvm.read.sreg.i32(i32 40)
  %22 = insertelement <3 x i32> %20, i32 %21, i32 2
  %23 = call <3 x i32> @nv.glv.adjust_local_id(<3 x i32> %22)
  %24 = mul <3 x i32> %8, %16
  %25 = add <3 x i32> %24, %23
  %26 = extractelement <3 x i32> %25, i32 0
  store i32 %26, ptr %i, align 4
  %27 = load i32, ptr %i, align 4
  %28 = mul i32 2, %27
  %29 = call ptr addrspace(1) @nv.glv.accesschain._p1_v4f._p1.R.3_i(ptr addrspace(1) @rays, %R undef, i32 0, i32 0, i32 %28)
  %30 = call <4 x float> @nv.glv.load_v4f_p1_i(ptr addrspace(1) %29, i32 0, i32 2147483647, i32 0, i32 0, i32 undef)
  store <4 x float> %30, ptr %a, align 16
  %31 = load i32, ptr %i, align 4
  %32 = mul i32 2, %31
  %33 = add i32 %32, 1
  %34 = call ptr addrspace(1) @nv.glv.accesschain._p1_v4f._p1.R.3_i(ptr addrspace(1) @rays, %R undef, i32 0, i32 0, i32 %33)
  %35 = call <4 x float> @nv.glv.load_v4f_p1_i(ptr addrspace(1) %34, i32 0, i32 2147483647, i32 0, i32 0, i32 undef)
  store <4 x float> %35, ptr %d, align 16
  %36 = call i64 @nv.glv.load_i64_p4_i(ptr addrspace(4) @tlas, i32 0, i32 2147483647, i32 0, i32 0, i32 undef)
  %37 = load <4 x float>, ptr %a, align 16
  %38 = extractelement <4 x float> %37, i32 0
  %39 = insertelement <3 x float> undef, float %38, i32 0
  %40 = extractelement <4 x float> %37, i32 1
  %41 = insertelement <3 x float> %39, float %40, i32 1
  %42 = extractelement <4 x float> %37, i32 2
  %43 = insertelement <3 x float> %41, float %42, i32 2
  %44 = call ptr @nv.glv.accesschain._p0_f._p0._v4f.2_i(ptr %a, <4 x float> undef, i32 0, i32 3)
  %45 = load float, ptr %44, align 4
  %46 = load <4 x float>, ptr %d, align 16
  %47 = extractelement <4 x float> %46, i32 0
  %48 = insertelement <3 x float> undef, float %47, i32 0
  %49 = extractelement <4 x float> %46, i32 1
  %50 = insertelement <3 x float> %48, float %49, i32 1
  %51 = extractelement <4 x float> %46, i32 2
  %52 = insertelement <3 x float> %50, float %51, i32 2
  %53 = call ptr @nv.glv.accesschain._p0_f._p0._v4f.2_i(ptr %d, <4 x float> undef, i32 0, i32 3)
  %54 = load float, ptr %53, align 4
  %55 = extractelement <3 x float> %43, i32 0
  %56 = extractelement <3 x float> %43, i32 1
  %57 = extractelement <3 x float> %43, i32 2
  %58 = extractelement <3 x float> %52, i32 0
  %59 = extractelement <3 x float> %52, i32 1
  %60 = extractelement <3 x float> %52, i32 2
  call void @nv_rq_trace(ptr %0, i16 0, i16 2, i64 %36, i16 0, i8 -1, float %55, float %56, float %57, float %45, float %58, float %59, float %60, float %54)
  store i32 0, ptr %n, align 4
  store i32 0, ptr %tri, align 4
  store i32 0, ptr %box, align 4
  store float 0.000000e+00, ptr %tb, align 4
  br label %BB-63

BB-63:                                            ; preds = %BB-66, %BB-5
  br label %BB-67

BB-67:                                            ; preds = %BB-63
  %61 = call i1 @nv_rq_proceed(ptr %0, i16 0, i16 2)
  %62 = zext i1 %61 to i32
  br i1 %61, label %BB-64, label %BB-65

BB-64:                                            ; preds = %BB-67
  %63 = load i32, ptr %n, align 4
  %64 = add i32 %63, 1
  store i32 %64, ptr %n, align 4
  %65 = call i8 @nv_rq_read_candidate_type(ptr %0, i16 0)
  %66 = zext i8 %65 to i32
  %67 = icmp eq i32 %66, 0
  %68 = zext i1 %67 to i32
  br i1 %67, label %BB-76, label %BB-80

BB-65:                                            ; preds = %BB-67
  %69 = load i32, ptr %i, align 4
  %70 = load i32, ptr %n, align 4
  %71 = load i32, ptr %tri, align 4
  %72 = load i32, ptr %box, align 4
  %73 = load float, ptr %tb, align 4
  %74 = bitcast float %73 to i32
  %75 = insertelement <4 x i32> undef, i32 %70, i32 0
  %76 = insertelement <4 x i32> %75, i32 %71, i32 1
  %77 = insertelement <4 x i32> %76, i32 %72, i32 2
  %78 = insertelement <4 x i32> %77, i32 %74, i32 3
  %79 = call ptr addrspace(1) @nv.glv.accesschain._p1_v4i._p1.O.3_i(ptr addrspace(1) @res, %O undef, i32 0, i32 0, i32 %69)
  call void @nv.glv.store_p1_v4i_i(ptr addrspace(1) %79, <4 x i32> %78, i32 0, i32 2147483647, i32 0, i32 0, i32 undef)
  ret void

BB-76:                                            ; preds = %BB-64
  %80 = load i32, ptr %tri, align 4
  %81 = add i32 %80, 1
  store i32 %81, ptr %tri, align 4
  call void @nv_rq_commit_nonopaque_triangle_hit(ptr %0, i16 0)
  br label %BB-77

BB-80:                                            ; preds = %BB-64
  %82 = load i32, ptr %box, align 4
  %83 = add i32 %82, 1
  store i32 %83, ptr %box, align 4
  %84 = call i1 @nv_rq_read_candidate_nonopaque(ptr %0, i16 0)
  %85 = xor i1 %84, true
  %86 = select i1 %85, float 1.000000e+00, float 0.000000e+00
  store float %86, ptr %tb, align 4
  %87 = call float @nv_rq_read_candidate_ray_tmax(ptr %0, i16 0)
  %88 = fadd fast float %87, 5.000000e-01
  call void @nv_rq_commit_procedural_primitive_hit(ptr %0, i16 0, float %88)
  br label %BB-77

BB-77:                                            ; preds = %BB-80, %BB-76
  %89 = load i32, ptr %n, align 4
  %90 = icmp ugt i32 %89, 8
  %91 = zext i1 %90 to i32
  br i1 %90, label %BB-92, label %BB-93

BB-92:                                            ; preds = %BB-77
  call void @nv_rq_abort(ptr %0, i16 0)
  br label %BB-93

BB-93:                                            ; preds = %BB-92, %BB-77
  br label %BB-66

BB-66:                                            ; preds = %BB-93
  br label %BB-63
}

declare ptr addrspace(1) @nv.glv.accesschain._p1_i._p1._v3i.2_i(ptr addrspace(1), <3 x i32>, i32, i32)

; Function Attrs: nocallback nofree nosync nounwind willreturn memory(inaccessiblemem: readwrite)
declare noundef i32 @llvm.nvvm.read.sreg.i32(i32 immarg) #1

declare <3 x i32> @nv.glv.adjust_workgroup_id(<3 x i32>)

declare <3 x i32> @nv.glv.work.group.offset()

declare <3 x i32> @nv.glv.adjust_workgroup_size(<3 x i32>)

declare <3 x i32> @nv.glv.adjust_local_id(<3 x i32>)

declare ptr addrspace(1) @nv.glv.accesschain._p1_v4f._p1.R.3_i(ptr addrspace(1), %R, i32, i32, i32)

declare <4 x float> @nv.glv.load_v4f_p1_i(ptr addrspace(1), i32, i32, i32, i32, i32)

declare i64 @nv.glv.load_i64_p4_i(ptr addrspace(4), i32, i32, i32, i32, i32)

declare ptr @nv.glv.accesschain._p0_f._p0._v4f.2_i(ptr, <4 x float>, i32, i32)

declare ptr @nv.glv.globalvaraddrspacecastq(ptr addrspace(5))

declare void @nv_rq_trace(ptr, i16, i16, i64, i16, i8, float, float, float, float, float, float, float, float)

declare i1 @nv_rq_proceed(ptr, i16, i16)

declare i8 @nv_rq_read_candidate_type(ptr, i16)

declare void @nv_rq_commit_nonopaque_triangle_hit(ptr, i16)

declare i1 @nv_rq_read_candidate_nonopaque(ptr, i16)

declare float @nv_rq_read_candidate_ray_tmax(ptr, i16)

declare void @nv_rq_commit_procedural_primitive_hit(ptr, i16, float)

declare void @nv_rq_abort(ptr, i16)

declare ptr addrspace(1) @nv.glv.accesschain._p1_v4i._p1.O.3_i(ptr addrspace(1), %O, i32, i32, i32)

declare void @nv.glv.store_p1_v4i_i(ptr addrspace(1), <4 x i32>, i32, i32, i32, i32, i32)

attributes #0 = { noinline }
attributes #1 = { nocallback nofree nosync nounwind willreturn memory(inaccessiblemem: readwrite) }
