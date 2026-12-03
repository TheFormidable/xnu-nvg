; ModuleID = '/tmp/corpus/raygen.rgen.bc'
source_filename = "SPIR-V"
target datalayout = "e-p:64:64:64-p1:64:64:64-p3:32:32:32-p4:32:32:32-p5:32:32:32-i1:8:8-i8:8:8-i16:16:16-i32:32:32-i64:64:64-f32:32:32-f64:64:64-v16:16:16-v32:32:32-v64:64:64-v128:128:128-n32-a:8:8"
target triple = "nvptx64-nvidia-cuda"

@gl_LaunchIDEXT = internal addrspace(1) global <3 x i32> undef
@gl_LaunchSizeEXT = internal addrspace(1) global <3 x i32> undef
@tlas = internal addrspace(4) constant i64 undef
@hit = internal addrspace(5) global <3 x float> undef
@img = internal addrspace(4) constant i32 undef

; Function Attrs: noinline
define void @main_4() #0 {
BB-5:
  %uv = alloca <2 x float>, align 8
  %0 = call ptr @nv.glv.globalvaraddrspacecasthit(ptr addrspace(5) @hit)
  %1 = call i32 @nv.rt.read.launch.idx.x()
  %2 = insertelement <3 x i32> undef, i32 %1, i32 0
  %3 = call i32 @nv.rt.read.launch.idx.y()
  %4 = insertelement <3 x i32> %2, i32 %3, i32 1
  %5 = call i32 @nv.rt.read.launch.idx.z()
  %6 = insertelement <3 x i32> %4, i32 %5, i32 2
  %7 = extractelement <3 x i32> %6, i32 0
  %8 = insertelement <2 x i32> undef, i32 %7, i32 0
  %9 = extractelement <3 x i32> %6, i32 1
  %10 = insertelement <2 x i32> %8, i32 %9, i32 1
  %11 = uitofp <2 x i32> %10 to <2 x float>
  %12 = fadd fast <2 x float> %11, undef
  %13 = call i32 @nv.rt.read.launch.dim.x()
  %14 = insertelement <3 x i32> undef, i32 %13, i32 0
  %15 = call i32 @nv.rt.read.launch.dim.y()
  %16 = insertelement <3 x i32> %14, i32 %15, i32 1
  %17 = call i32 @nv.rt.read.launch.dim.z()
  %18 = insertelement <3 x i32> %16, i32 %17, i32 2
  %19 = extractelement <3 x i32> %18, i32 0
  %20 = insertelement <2 x i32> undef, i32 %19, i32 0
  %21 = extractelement <3 x i32> %18, i32 1
  %22 = insertelement <2 x i32> %20, i32 %21, i32 1
  %23 = uitofp <2 x i32> %22 to <2 x float>
  %24 = fdiv fast <2 x float> %12, %23
  store <2 x float> %24, ptr %uv, align 8
  %25 = call i64 @nv.glv.load_i64_p4_i(ptr addrspace(4) @tlas, i32 0, i32 2147483647, i32 0, i32 0, i32 undef)
  %26 = load <2 x float>, ptr %uv, align 8
  %27 = fmul fast <2 x float> %26, undef
  %28 = fsub fast <2 x float> %27, undef
  %29 = extractelement <2 x float> %28, i32 0
  %30 = extractelement <2 x float> %28, i32 1
  %31 = insertelement <3 x float> undef, float %29, i32 0
  %32 = insertelement <3 x float> %31, float %30, i32 1
  %33 = insertelement <3 x float> %32, float -1.000000e+00, i32 2
  call void @nv.glv.rt.trace.51(ptr %0, i32 -1, i64 %25, i32 1, i32 255, i32 0, i32 0, i32 0, <3 x float> %33, float 0x3F50624DE0000000, <3 x float> <float 0.000000e+00, float 0.000000e+00, float 1.000000e+00>, float 1.000000e+02)
  %34 = call i32 @nv.glv.load_i_p4_i(ptr addrspace(4) @img, i32 0, i32 2147483647, i32 0, i32 0, i32 undef)
  %35 = call i32 @nv.rt.read.launch.idx.x()
  %36 = insertelement <3 x i32> undef, i32 %35, i32 0
  %37 = call i32 @nv.rt.read.launch.idx.y()
  %38 = insertelement <3 x i32> %36, i32 %37, i32 1
  %39 = call i32 @nv.rt.read.launch.idx.z()
  %40 = insertelement <3 x i32> %38, i32 %39, i32 2
  %41 = extractelement <3 x i32> %40, i32 0
  %42 = insertelement <2 x i32> undef, i32 %41, i32 0
  %43 = extractelement <3 x i32> %40, i32 1
  %44 = insertelement <2 x i32> %42, i32 %43, i32 1
  %45 = load <3 x float>, ptr %0, align 16
  %46 = extractelement <3 x float> %45, i32 0
  %47 = extractelement <3 x float> %45, i32 1
  %48 = extractelement <3 x float> %45, i32 2
  %49 = insertelement <4 x float> undef, float %46, i32 0
  %50 = insertelement <4 x float> %49, float %47, i32 1
  %51 = insertelement <4 x float> %50, float %48, i32 2
  %52 = insertelement <4 x float> %51, float 1.000000e+00, i32 3
  %53 = zext i32 %34 to i64
  %54 = extractelement <2 x i32> %44, i32 0
  %55 = extractelement <2 x i32> %44, i32 1
  call void @llvm.nvvm.surface.store.v4f32(i64 3395, i64 %53, i32 %54, i32 %55, i32 undef, i32 undef, <4 x float> %52)
  ret void
}

; Function Attrs: nounwind memory(none)
declare i32 @nv.rt.read.launch.idx.x() #1

; Function Attrs: nounwind memory(none)
declare i32 @nv.rt.read.launch.idx.y() #1

; Function Attrs: nounwind memory(none)
declare i32 @nv.rt.read.launch.idx.z() #1

; Function Attrs: nounwind memory(none)
declare i32 @nv.rt.read.launch.dim.x() #1

; Function Attrs: nounwind memory(none)
declare i32 @nv.rt.read.launch.dim.y() #1

; Function Attrs: nounwind memory(none)
declare i32 @nv.rt.read.launch.dim.z() #1

declare i64 @nv.glv.load_i64_p4_i(ptr addrspace(4), i32, i32, i32, i32, i32)

declare ptr @nv.glv.globalvaraddrspacecasthit(ptr addrspace(5))

declare void @nv.glv.rt.trace.51(ptr, i32, i64, i32, i32, i32, i32, i32, <3 x float>, float, <3 x float>, float)

declare i32 @nv.glv.load_i_p4_i(ptr addrspace(4), i32, i32, i32, i32, i32)

; Function Attrs: nocallback nofree nosync nounwind willreturn memory(write)
declare void @llvm.nvvm.surface.store.v4f32(i64 immarg, i64, i32, i32, i32, i32, <4 x float>) #2

attributes #0 = { noinline }
attributes #1 = { nounwind memory(none) }
attributes #2 = { nocallback nofree nosync nounwind willreturn memory(write) }
