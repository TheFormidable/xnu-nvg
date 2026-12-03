; ModuleID = '/tmp/corpus/compute_ssbo_atomic.comp.bc'
source_filename = "SPIR-V"
target datalayout = "e-p:64:64:64-p1:64:64:64-p3:32:32:32-p4:32:32:32-p5:32:32:32-i1:8:8-i8:8:8-i16:16:16-i32:32:32-i64:64:64-f32:32:32-f64:64:64-v16:16:16-v32:32:32-v64:64:64-v128:128:128-n32-a:8:8"
target triple = "nvsass-nvidia-spirv"

%B = type { [0 x i32] }
%C = type { i32 }

@gl_GlobalInvocationID = internal addrspace(1) global <3 x i32> undef
@s = internal addrspace(3) global [64 x i32] undef
@gl_LocalInvocationIndex = internal addrspace(1) global i32 undef
@b = internal addrspace(1) global %B undef
@c = internal addrspace(1) global %C undef

; Function Attrs: noinline
define void @main_4() #0 {
BB-5:
  %i = alloca i32, align 4
  %0 = call ptr addrspace(1) @nv.glv.accesschain._p1_i._p1._v3i.2_i(ptr addrspace(1) @gl_GlobalInvocationID, <3 x i32> undef, i32 0, i32 0)
  %1 = call i32 @llvm.nvvm.read.sreg.i32(i32 44)
  %2 = insertelement <3 x i32> undef, i32 %1, i32 0
  %3 = call i32 @llvm.nvvm.read.sreg.i32(i32 45)
  %4 = insertelement <3 x i32> %2, i32 %3, i32 1
  %5 = call i32 @llvm.nvvm.read.sreg.i32(i32 46)
  %6 = insertelement <3 x i32> %4, i32 %5, i32 2
  %7 = call <3 x i32> @nv.glv.adjust_workgroup_id(<3 x i32> %6)
  %8 = call <3 x i32> @nv.glv.work.group.offset()
  %9 = call i32 @llvm.nvvm.read.sreg.i32(i32 41)
  %10 = insertelement <3 x i32> undef, i32 %9, i32 0
  %11 = call i32 @llvm.nvvm.read.sreg.i32(i32 42)
  %12 = insertelement <3 x i32> %10, i32 %11, i32 1
  %13 = call i32 @llvm.nvvm.read.sreg.i32(i32 43)
  %14 = insertelement <3 x i32> %12, i32 %13, i32 2
  %15 = call <3 x i32> @nv.glv.adjust_workgroup_size(<3 x i32> %14)
  %16 = call i32 @llvm.nvvm.read.sreg.i32(i32 38)
  %17 = insertelement <3 x i32> undef, i32 %16, i32 0
  %18 = call i32 @llvm.nvvm.read.sreg.i32(i32 39)
  %19 = insertelement <3 x i32> %17, i32 %18, i32 1
  %20 = call i32 @llvm.nvvm.read.sreg.i32(i32 40)
  %21 = insertelement <3 x i32> %19, i32 %20, i32 2
  %22 = call <3 x i32> @nv.glv.adjust_local_id(<3 x i32> %21)
  %23 = mul <3 x i32> %7, %15
  %24 = add <3 x i32> %23, %22
  %25 = extractelement <3 x i32> %24, i32 0
  store i32 %25, ptr %i, align 4
  %26 = call i32 @llvm.nvvm.read.sreg.i32(i32 38)
  %27 = insertelement <3 x i32> undef, i32 %26, i32 0
  %28 = call i32 @llvm.nvvm.read.sreg.i32(i32 39)
  %29 = insertelement <3 x i32> %27, i32 %28, i32 1
  %30 = call i32 @llvm.nvvm.read.sreg.i32(i32 40)
  %31 = insertelement <3 x i32> %29, i32 %30, i32 2
  %32 = call <3 x i32> @nv.glv.adjust_local_id(<3 x i32> %31)
  %33 = call i32 @llvm.nvvm.read.sreg.i32(i32 41)
  %34 = insertelement <3 x i32> undef, i32 %33, i32 0
  %35 = call i32 @llvm.nvvm.read.sreg.i32(i32 42)
  %36 = insertelement <3 x i32> %34, i32 %35, i32 1
  %37 = call i32 @llvm.nvvm.read.sreg.i32(i32 43)
  %38 = insertelement <3 x i32> %36, i32 %37, i32 2
  %39 = call <3 x i32> @nv.glv.adjust_workgroup_size(<3 x i32> %38)
  %40 = extractelement <3 x i32> %32, i32 2
  %41 = extractelement <3 x i32> %39, i32 1
  %42 = extractelement <3 x i32> %32, i32 1
  %43 = extractelement <3 x i32> %39, i32 0
  %44 = extractelement <3 x i32> %32, i32 0
  %45 = mul i32 %40, %41
  %46 = add i32 %45, %42
  %47 = mul i32 %46, %43
  %48 = add i32 %47, %44
  %49 = load i32, ptr %i, align 4
  %50 = call ptr addrspace(1) @nv.glv.accesschain._p1_i._p1.B.3_i(ptr addrspace(1) @b, %B undef, i32 0, i32 0, i32 %49)
  %51 = call i32 @nv.glv.load_i_p1_i(ptr addrspace(1) %50, i32 0, i32 2147483647, i32 0, i32 0, i32 undef)
  %52 = mul i32 %51, 3
  %53 = load i32, ptr %i, align 4
  %54 = add i32 %52, %53
  %55 = call ptr addrspace(3) @nv.glv.accesschain._p3_i._p3._a64_i.2_i(ptr addrspace(3) @s, [64 x i32] undef, i32 0, i32 %48)
  call void @nv.glv.store_p3_i_i(ptr addrspace(3) %55, i32 %54, i32 0, i32 2147483647, i32 0, i32 0, i32 undef)
  call void @llvm.nvvm.barrier0()
  call void @llvm.nvvm.membar(i32 17)
  %56 = load i32, ptr %i, align 4
  %57 = call i32 @llvm.nvvm.read.sreg.i32(i32 38)
  %58 = insertelement <3 x i32> undef, i32 %57, i32 0
  %59 = call i32 @llvm.nvvm.read.sreg.i32(i32 39)
  %60 = insertelement <3 x i32> %58, i32 %59, i32 1
  %61 = call i32 @llvm.nvvm.read.sreg.i32(i32 40)
  %62 = insertelement <3 x i32> %60, i32 %61, i32 2
  %63 = call <3 x i32> @nv.glv.adjust_local_id(<3 x i32> %62)
  %64 = call i32 @llvm.nvvm.read.sreg.i32(i32 41)
  %65 = insertelement <3 x i32> undef, i32 %64, i32 0
  %66 = call i32 @llvm.nvvm.read.sreg.i32(i32 42)
  %67 = insertelement <3 x i32> %65, i32 %66, i32 1
  %68 = call i32 @llvm.nvvm.read.sreg.i32(i32 43)
  %69 = insertelement <3 x i32> %67, i32 %68, i32 2
  %70 = call <3 x i32> @nv.glv.adjust_workgroup_size(<3 x i32> %69)
  %71 = extractelement <3 x i32> %63, i32 2
  %72 = extractelement <3 x i32> %70, i32 1
  %73 = extractelement <3 x i32> %63, i32 1
  %74 = extractelement <3 x i32> %70, i32 0
  %75 = extractelement <3 x i32> %63, i32 0
  %76 = mul i32 %71, %72
  %77 = add i32 %76, %73
  %78 = mul i32 %77, %74
  %79 = add i32 %78, %75
  %80 = sub i32 63, %79
  %81 = call ptr addrspace(3) @nv.glv.accesschain._p3_i._p3._a64_i.2_i(ptr addrspace(3) @s, [64 x i32] undef, i32 0, i32 %80)
  %82 = call i32 @nv.glv.load_i_p3_i(ptr addrspace(3) %81, i32 0, i32 2147483647, i32 0, i32 0, i32 undef)
  %83 = call ptr addrspace(1) @nv.glv.accesschain._p1_i._p1.B.3_i(ptr addrspace(1) @b, %B undef, i32 0, i32 0, i32 %56)
  call void @nv.glv.store_p1_i_i(ptr addrspace(1) %83, i32 %82, i32 0, i32 2147483647, i32 0, i32 0, i32 undef)
  %84 = call ptr addrspace(1) @nv.glv.accesschain._p1_i._p1.C.2_i(ptr addrspace(1) @c, %C undef, i32 0, i32 0)
  %85 = call i32 @nv.glv.atomic_p1_i(ptr addrspace(1) %84, i32 1, i32 65537, i32 undef)
  ret void
}

declare ptr addrspace(1) @nv.glv.accesschain._p1_i._p1._v3i.2_i(ptr addrspace(1), <3 x i32>, i32, i32)

; Function Attrs: nocallback nofree nosync nounwind willreturn memory(inaccessiblemem: readwrite)
declare noundef i32 @llvm.nvvm.read.sreg.i32(i32 immarg) #1

declare <3 x i32> @nv.glv.adjust_workgroup_id(<3 x i32>)

declare <3 x i32> @nv.glv.work.group.offset()

declare <3 x i32> @nv.glv.adjust_workgroup_size(<3 x i32>)

declare <3 x i32> @nv.glv.adjust_local_id(<3 x i32>)

declare ptr addrspace(1) @nv.glv.accesschain._p1_i._p1.B.3_i(ptr addrspace(1), %B, i32, i32, i32)

declare i32 @nv.glv.load_i_p1_i(ptr addrspace(1), i32, i32, i32, i32, i32)

declare ptr addrspace(3) @nv.glv.accesschain._p3_i._p3._a64_i.2_i(ptr addrspace(3), [64 x i32], i32, i32)

declare void @nv.glv.store_p3_i_i(ptr addrspace(3), i32, i32, i32, i32, i32, i32)

; Function Attrs: convergent nocallback nounwind
declare void @llvm.nvvm.barrier0() #2

; Function Attrs: nounwind
declare void @llvm.nvvm.membar(i32 immarg) #3

declare i32 @nv.glv.load_i_p3_i(ptr addrspace(3), i32, i32, i32, i32, i32)

declare void @nv.glv.store_p1_i_i(ptr addrspace(1), i32, i32, i32, i32, i32, i32)

declare ptr addrspace(1) @nv.glv.accesschain._p1_i._p1.C.2_i(ptr addrspace(1), %C, i32, i32)

declare i32 @nv.glv.atomic_p1_i(ptr addrspace(1), i32, i32, i32)

attributes #0 = { noinline }
attributes #1 = { nocallback nofree nosync nounwind willreturn memory(inaccessiblemem: readwrite) }
attributes #2 = { convergent nocallback nounwind }
attributes #3 = { nounwind }
