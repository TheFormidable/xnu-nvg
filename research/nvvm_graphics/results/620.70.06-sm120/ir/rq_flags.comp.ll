; ModuleID = '/tmp/rq-out/rq_flags.comp.bc'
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
  %37 = load i32, ptr %i, align 4
  %38 = and i32 %37, 7
  %39 = load i32, ptr %i, align 4
  %40 = lshr i32 %39, 3
  %41 = and i32 %40, 255
  %42 = load <4 x float>, ptr %a, align 16
  %43 = extractelement <4 x float> %42, i32 0
  %44 = insertelement <3 x float> undef, float %43, i32 0
  %45 = extractelement <4 x float> %42, i32 1
  %46 = insertelement <3 x float> %44, float %45, i32 1
  %47 = extractelement <4 x float> %42, i32 2
  %48 = insertelement <3 x float> %46, float %47, i32 2
  %49 = call ptr @nv.glv.accesschain._p0_f._p0._v4f.2_i(ptr %a, <4 x float> undef, i32 0, i32 3)
  %50 = load float, ptr %49, align 4
  %51 = load <4 x float>, ptr %d, align 16
  %52 = extractelement <4 x float> %51, i32 0
  %53 = insertelement <3 x float> undef, float %52, i32 0
  %54 = extractelement <4 x float> %51, i32 1
  %55 = insertelement <3 x float> %53, float %54, i32 1
  %56 = extractelement <4 x float> %51, i32 2
  %57 = insertelement <3 x float> %55, float %56, i32 2
  %58 = call ptr @nv.glv.accesschain._p0_f._p0._v4f.2_i(ptr %d, <4 x float> undef, i32 0, i32 3)
  %59 = load float, ptr %58, align 4
  %60 = trunc i32 %38 to i16
  %61 = trunc i32 %41 to i8
  %62 = extractelement <3 x float> %48, i32 0
  %63 = extractelement <3 x float> %48, i32 1
  %64 = extractelement <3 x float> %48, i32 2
  %65 = extractelement <3 x float> %57, i32 0
  %66 = extractelement <3 x float> %57, i32 1
  %67 = extractelement <3 x float> %57, i32 2
  call void @nv_rq_trace(ptr %0, i16 0, i16 2, i64 %36, i16 %60, i8 %61, float %62, float %63, float %64, float %50, float %65, float %66, float %67, float %59)
  br label %BB-65

BB-65:                                            ; preds = %BB-68, %BB-5
  br label %BB-69

BB-69:                                            ; preds = %BB-65
  %68 = call i1 @nv_rq_proceed(ptr %0, i16 0, i16 2)
  %69 = zext i1 %68 to i32
  br i1 %68, label %BB-66, label %BB-67

BB-66:                                            ; preds = %BB-69
  br label %BB-68

BB-67:                                            ; preds = %BB-69
  %70 = load i32, ptr %i, align 4
  %71 = call i8 @nv_rq_read_committed_status(ptr %0, i16 0)
  %72 = zext i8 %71 to i32
  %73 = insertelement <4 x i32> undef, i32 %72, i32 0
  %74 = insertelement <4 x i32> %73, i32 0, i32 1
  %75 = insertelement <4 x i32> %74, i32 0, i32 2
  %76 = insertelement <4 x i32> %75, i32 0, i32 3
  %77 = call ptr addrspace(1) @nv.glv.accesschain._p1_v4i._p1.O.3_i(ptr addrspace(1) @res, %O undef, i32 0, i32 0, i32 %70)
  call void @nv.glv.store_p1_v4i_i(ptr addrspace(1) %77, <4 x i32> %76, i32 0, i32 2147483647, i32 0, i32 0, i32 undef)
  ret void

BB-68:                                            ; preds = %BB-66
  br label %BB-65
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

declare i8 @nv_rq_read_committed_status(ptr, i16)

declare ptr addrspace(1) @nv.glv.accesschain._p1_v4i._p1.O.3_i(ptr addrspace(1), %O, i32, i32, i32)

declare void @nv.glv.store_p1_v4i_i(ptr addrspace(1), <4 x i32>, i32, i32, i32, i32, i32)

attributes #0 = { noinline }
attributes #1 = { nocallback nofree nosync nounwind willreturn memory(inaccessiblemem: readwrite) }
