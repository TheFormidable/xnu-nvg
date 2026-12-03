; ModuleID = '/tmp/corpus/rayquery.frag.bc'
source_filename = "SPIR-V"
target datalayout = "e-p:64:64:64-p1:64:64:64-p3:32:32:32-p4:32:32:32-p5:32:32:32-i1:8:8-i8:8:8-i16:16:16-i32:32:32-i64:64:64-f32:32:32-f64:64:64-v16:16:16-v32:32:32-v64:64:64-v128:128:128-n32-a:8:8"
target triple = "nvsass-nvidia-spirv"

%struct.RTCRayQuery = type { i64, [12 x i32], [3 x float], float, [3 x float], float, i16, i8, i8, i8, i8, i8, i8, float, i32, i32, i32, i32, i32, i32, i32, i32, [3 x float], [3 x float], [3 x float], [3 x float], float, float, float, float, i32, i64, [2 x i32], [2 x i32] }

@q = internal addrspace(5) global %struct.RTCRayQuery undef
@tlas = internal addrspace(4) constant i64 undef
@wp = internal addrspace(1) global <3 x float> undef
@o = internal addrspace(1) global <4 x float> undef
@glv.shadow.o = internal addrspace(5) global <4 x float> undef

; Function Attrs: noinline
define void @main_4() #0 {
BB-5:
  %0 = call ptr @nv.glv.globalvaraddrspacecastq(ptr addrspace(5) @q)
  %1 = call ptr @nv.glv.globalvaraddrspacecastglv.shadow.o(ptr addrspace(5) @glv.shadow.o)
  %2 = call i64 @nv.glv.load_i64_p4_i(ptr addrspace(4) @tlas, i32 0, i32 2147483647, i32 0, i32 0, i32 undef)
  %3 = call <3 x float> @llvm.nvvm.read.attribute.v3f32(i32 0, i32 19, i32 0, i32 undef, i32 undef)
  %4 = extractelement <3 x float> %3, i32 0
  %5 = extractelement <3 x float> %3, i32 1
  %6 = extractelement <3 x float> %3, i32 2
  call void @nv_rq_trace(ptr %0, i16 0, i16 2, i64 %2, i16 4, i8 -1, float %4, float %5, float %6, float 0x3F847AE140000000, float 0.000000e+00, float 1.000000e+00, float 0.000000e+00, float 1.000000e+02)
  br label %BB-26

BB-26:                                            ; preds = %BB-29, %BB-5
  br label %BB-30

BB-30:                                            ; preds = %BB-26
  %7 = call i1 @nv_rq_proceed(ptr %0, i16 0, i16 2)
  %8 = zext i1 %7 to i32
  br i1 %7, label %BB-27, label %BB-28

BB-27:                                            ; preds = %BB-30
  br label %BB-29

BB-28:                                            ; preds = %BB-30
  %9 = call i8 @nv_rq_read_committed_status(ptr %0, i16 0)
  %10 = zext i8 %9 to i32
  %11 = icmp eq i32 %10, 0
  %12 = zext i1 %11 to i32
  %13 = select i1 %11, float 1.000000e+00, float 0x3FC99999A0000000
  %14 = insertelement <4 x float> undef, float %13, i32 0
  %15 = insertelement <4 x float> %14, float %13, i32 1
  %16 = insertelement <4 x float> %15, float %13, i32 2
  %17 = insertelement <4 x float> %16, float %13, i32 3
  store <4 x float> %17, ptr %1, align 16
  ret void

BB-29:                                            ; preds = %BB-27
  br label %BB-26
}

declare i64 @nv.glv.load_i64_p4_i(ptr addrspace(4), i32, i32, i32, i32, i32)

; Function Attrs: nounwind memory(read)
declare <3 x float> @llvm.nvvm.read.attribute.v3f32(i32 immarg, i32 immarg, i32, i32, i32) #1

declare ptr @nv.glv.globalvaraddrspacecastq(ptr addrspace(5))

declare void @nv_rq_trace(ptr, i16, i16, i64, i16, i8, float, float, float, float, float, float, float, float)

declare i1 @nv_rq_proceed(ptr, i16, i16)

declare i8 @nv_rq_read_committed_status(ptr, i16)

; Function Attrs: nounwind
declare void @llvm.nvvm.write.render.target.comp.f32(i32 immarg, i8 immarg, float) #2

declare ptr @nv.glv.globalvaraddrspacecastglv.shadow.o(ptr addrspace(5))

attributes #0 = { noinline }
attributes #1 = { nounwind memory(read) }
attributes #2 = { nounwind }

!nvvm.annotations = !{!0}

!0 = !{ptr @main_4, !"attribute_properties", !1}
!1 = !{!2}
!2 = !{i32 19, i32 4, i32 1}
