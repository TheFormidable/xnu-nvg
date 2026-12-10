; ModuleID = '/tmp/rq-out/rq_object.comp.bc'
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
  %o2w = alloca [4 x <3 x float>], align 16
  %w2o = alloca [4 x <3 x float>], align 16
  %dd = alloca <3 x float>, align 16
  %o = alloca <3 x float>, align 16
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
  call void @nv_rq_trace(ptr %0, i16 0, i16 2, i64 %36, i16 1, i8 -1, float %55, float %56, float %57, float %45, float %58, float %59, float %60, float %54)
  br label %BB-58

BB-58:                                            ; preds = %BB-61, %BB-5
  br label %BB-62

BB-62:                                            ; preds = %BB-58
  %61 = call i1 @nv_rq_proceed(ptr %0, i16 0, i16 2)
  %62 = zext i1 %61 to i32
  br i1 %61, label %BB-59, label %BB-60

BB-59:                                            ; preds = %BB-62
  br label %BB-61

BB-60:                                            ; preds = %BB-62
  %63 = call float @nv_rq_read_committed_object_ray_origin_x(ptr %0, i16 0)
  %64 = call float @nv_rq_read_committed_object_ray_origin_y(ptr %0, i16 0)
  %65 = call float @nv_rq_read_committed_object_ray_origin_z(ptr %0, i16 0)
  %66 = insertelement <3 x float> undef, float %63, i32 0
  %67 = insertelement <3 x float> %66, float %64, i32 1
  %68 = insertelement <3 x float> %67, float %65, i32 2
  store <3 x float> %68, ptr %o, align 16
  %69 = call float @nv_rq_read_committed_object_ray_direction_x(ptr %0, i16 0)
  %70 = call float @nv_rq_read_committed_object_ray_direction_y(ptr %0, i16 0)
  %71 = call float @nv_rq_read_committed_object_ray_direction_z(ptr %0, i16 0)
  %72 = insertelement <3 x float> undef, float %69, i32 0
  %73 = insertelement <3 x float> %72, float %70, i32 1
  %74 = insertelement <3 x float> %73, float %71, i32 2
  store <3 x float> %74, ptr %dd, align 16
  %75 = call <4 x float> @nv_rq_load_committed_world_to_object_row_0(ptr %0, i16 0)
  %76 = call <4 x float> @nv_rq_load_committed_world_to_object_row_1(ptr %0, i16 0)
  %77 = call <4 x float> @nv_rq_load_committed_world_to_object_row_2(ptr %0, i16 0)
  %78 = extractelement <4 x float> %75, i32 0
  %79 = insertelement <3 x float> undef, float %78, i32 0
  %80 = extractelement <4 x float> %76, i32 0
  %81 = insertelement <3 x float> %79, float %80, i32 1
  %82 = extractelement <4 x float> %77, i32 0
  %83 = insertelement <3 x float> %81, float %82, i32 2
  %84 = insertvalue [4 x <3 x float>] undef, <3 x float> %83, 0
  %85 = extractelement <4 x float> %75, i32 1
  %86 = insertelement <3 x float> undef, float %85, i32 0
  %87 = extractelement <4 x float> %76, i32 1
  %88 = insertelement <3 x float> %86, float %87, i32 1
  %89 = extractelement <4 x float> %77, i32 1
  %90 = insertelement <3 x float> %88, float %89, i32 2
  %91 = insertvalue [4 x <3 x float>] %84, <3 x float> %90, 1
  %92 = extractelement <4 x float> %75, i32 2
  %93 = insertelement <3 x float> undef, float %92, i32 0
  %94 = extractelement <4 x float> %76, i32 2
  %95 = insertelement <3 x float> %93, float %94, i32 1
  %96 = extractelement <4 x float> %77, i32 2
  %97 = insertelement <3 x float> %95, float %96, i32 2
  %98 = insertvalue [4 x <3 x float>] %91, <3 x float> %97, 2
  %99 = extractelement <4 x float> %75, i32 3
  %100 = insertelement <3 x float> undef, float %99, i32 0
  %101 = extractelement <4 x float> %76, i32 3
  %102 = insertelement <3 x float> %100, float %101, i32 1
  %103 = extractelement <4 x float> %77, i32 3
  %104 = insertelement <3 x float> %102, float %103, i32 2
  %105 = insertvalue [4 x <3 x float>] %98, <3 x float> %104, 3
  store [4 x <3 x float>] %105, ptr %w2o, align 16
  %106 = call <4 x float> @nv_rq_load_committed_object_to_world_row_0(ptr %0, i16 0)
  %107 = call <4 x float> @nv_rq_load_committed_object_to_world_row_1(ptr %0, i16 0)
  %108 = call <4 x float> @nv_rq_load_committed_object_to_world_row_2(ptr %0, i16 0)
  %109 = extractelement <4 x float> %106, i32 0
  %110 = insertelement <3 x float> undef, float %109, i32 0
  %111 = extractelement <4 x float> %107, i32 0
  %112 = insertelement <3 x float> %110, float %111, i32 1
  %113 = extractelement <4 x float> %108, i32 0
  %114 = insertelement <3 x float> %112, float %113, i32 2
  %115 = insertvalue [4 x <3 x float>] undef, <3 x float> %114, 0
  %116 = extractelement <4 x float> %106, i32 1
  %117 = insertelement <3 x float> undef, float %116, i32 0
  %118 = extractelement <4 x float> %107, i32 1
  %119 = insertelement <3 x float> %117, float %118, i32 1
  %120 = extractelement <4 x float> %108, i32 1
  %121 = insertelement <3 x float> %119, float %120, i32 2
  %122 = insertvalue [4 x <3 x float>] %115, <3 x float> %121, 1
  %123 = extractelement <4 x float> %106, i32 2
  %124 = insertelement <3 x float> undef, float %123, i32 0
  %125 = extractelement <4 x float> %107, i32 2
  %126 = insertelement <3 x float> %124, float %125, i32 1
  %127 = extractelement <4 x float> %108, i32 2
  %128 = insertelement <3 x float> %126, float %127, i32 2
  %129 = insertvalue [4 x <3 x float>] %122, <3 x float> %128, 2
  %130 = extractelement <4 x float> %106, i32 3
  %131 = insertelement <3 x float> undef, float %130, i32 0
  %132 = extractelement <4 x float> %107, i32 3
  %133 = insertelement <3 x float> %131, float %132, i32 1
  %134 = extractelement <4 x float> %108, i32 3
  %135 = insertelement <3 x float> %133, float %134, i32 2
  %136 = insertvalue [4 x <3 x float>] %129, <3 x float> %135, 3
  store [4 x <3 x float>] %136, ptr %o2w, align 16
  %137 = load i32, ptr %i, align 4
  %138 = call ptr @nv.glv.accesschain._p0_f._p0._v3f.2_i(ptr %o, <3 x float> undef, i32 0, i32 0)
  %139 = load float, ptr %138, align 4
  %140 = call ptr @nv.glv.accesschain._p0_f._p0._v3f.2_i(ptr %dd, <3 x float> undef, i32 0, i32 1)
  %141 = load float, ptr %140, align 4
  %142 = fadd fast float %139, %141
  %143 = call ptr @nv.glv.accesschain._p0_f._p0._a4_v3f.3_i(ptr %w2o, [4 x <3 x float>] undef, i32 0, i32 3, i32 0)
  %144 = load float, ptr %143, align 4
  %145 = fadd fast float %142, %144
  %146 = bitcast float %145 to i32
  %147 = call ptr @nv.glv.accesschain._p0_f._p0._a4_v3f.3_i(ptr %o2w, [4 x <3 x float>] undef, i32 0, i32 3, i32 1)
  %148 = load float, ptr %147, align 4
  %149 = bitcast float %148 to i32
  %150 = insertelement <4 x i32> undef, i32 %146, i32 0
  %151 = insertelement <4 x i32> %150, i32 %149, i32 1
  %152 = insertelement <4 x i32> %151, i32 0, i32 2
  %153 = insertelement <4 x i32> %152, i32 0, i32 3
  %154 = call ptr addrspace(1) @nv.glv.accesschain._p1_v4i._p1.O.3_i(ptr addrspace(1) @res, %O undef, i32 0, i32 0, i32 %137)
  call void @nv.glv.store_p1_v4i_i(ptr addrspace(1) %154, <4 x i32> %153, i32 0, i32 2147483647, i32 0, i32 0, i32 undef)
  ret void

BB-61:                                            ; preds = %BB-59
  br label %BB-58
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

declare float @nv_rq_read_committed_object_ray_origin_x(ptr, i16)

declare float @nv_rq_read_committed_object_ray_origin_y(ptr, i16)

declare float @nv_rq_read_committed_object_ray_origin_z(ptr, i16)

declare float @nv_rq_read_committed_object_ray_direction_x(ptr, i16)

declare float @nv_rq_read_committed_object_ray_direction_y(ptr, i16)

declare float @nv_rq_read_committed_object_ray_direction_z(ptr, i16)

declare <4 x float> @nv_rq_load_committed_world_to_object_row_0(ptr, i16)

declare <4 x float> @nv_rq_load_committed_world_to_object_row_1(ptr, i16)

declare <4 x float> @nv_rq_load_committed_world_to_object_row_2(ptr, i16)

declare <4 x float> @nv_rq_load_committed_object_to_world_row_0(ptr, i16)

declare <4 x float> @nv_rq_load_committed_object_to_world_row_1(ptr, i16)

declare <4 x float> @nv_rq_load_committed_object_to_world_row_2(ptr, i16)

declare ptr @nv.glv.accesschain._p0_f._p0._v3f.2_i(ptr, <3 x float>, i32, i32)

declare ptr @nv.glv.accesschain._p0_f._p0._a4_v3f.3_i(ptr, [4 x <3 x float>], i32, i32, i32)

declare ptr addrspace(1) @nv.glv.accesschain._p1_v4i._p1.O.3_i(ptr addrspace(1), %O, i32, i32, i32)

declare void @nv.glv.store_p1_v4i_i(ptr addrspace(1), <4 x i32>, i32, i32, i32, i32, i32)

attributes #0 = { noinline }
attributes #1 = { nocallback nofree nosync nounwind willreturn memory(inaccessiblemem: readwrite) }
