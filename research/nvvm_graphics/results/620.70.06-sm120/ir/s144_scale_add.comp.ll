; ModuleID = '/tmp/corpus/s144_scale_add.comp.bc'
source_filename = "SPIR-V"
target datalayout = "e-p:64:64:64-p1:64:64:64-p3:32:32:32-p4:32:32:32-p5:32:32:32-i1:8:8-i8:8:8-i16:16:16-i32:32:32-i64:64:64-f32:32:32-f64:64:64-v16:16:16-v32:32:32-v64:64:64-v128:128:128-n32-a:8:8"
target triple = "nvsass-nvidia-spirv"

%__id11 = type { [0 x i32] }

@__id12 = internal addrspace(1) global %__id11 undef
@__id8 = internal addrspace(1) global <3 x i32> undef

; Function Attrs: noinline
define void @__id7_7() #0 {
BB-18:
  %0 = call i32 @llvm.nvvm.read.sreg.i32(i32 44)
  %1 = insertelement <3 x i32> undef, i32 %0, i32 0
  %2 = call i32 @llvm.nvvm.read.sreg.i32(i32 45)
  %3 = insertelement <3 x i32> %1, i32 %2, i32 1
  %4 = call i32 @llvm.nvvm.read.sreg.i32(i32 46)
  %5 = insertelement <3 x i32> %3, i32 %4, i32 2
  %6 = call <3 x i32> @nv.glv.adjust_workgroup_id(<3 x i32> %5)
  %7 = call <3 x i32> @nv.glv.work.group.offset()
  %8 = call i32 @llvm.nvvm.read.sreg.i32(i32 41)
  %9 = insertelement <3 x i32> undef, i32 %8, i32 0
  %10 = call i32 @llvm.nvvm.read.sreg.i32(i32 42)
  %11 = insertelement <3 x i32> %9, i32 %10, i32 1
  %12 = call i32 @llvm.nvvm.read.sreg.i32(i32 43)
  %13 = insertelement <3 x i32> %11, i32 %12, i32 2
  %14 = call <3 x i32> @nv.glv.adjust_workgroup_size(<3 x i32> %13)
  %15 = call i32 @llvm.nvvm.read.sreg.i32(i32 38)
  %16 = insertelement <3 x i32> undef, i32 %15, i32 0
  %17 = call i32 @llvm.nvvm.read.sreg.i32(i32 39)
  %18 = insertelement <3 x i32> %16, i32 %17, i32 1
  %19 = call i32 @llvm.nvvm.read.sreg.i32(i32 40)
  %20 = insertelement <3 x i32> %18, i32 %19, i32 2
  %21 = call <3 x i32> @nv.glv.adjust_local_id(<3 x i32> %20)
  %22 = mul <3 x i32> %6, %14
  %23 = add <3 x i32> %22, %21
  %24 = extractelement <3 x i32> %23, i32 0
  %25 = call ptr addrspace(1) @nv.glv.accesschain._p1_i._p1.__id11.3_i(ptr addrspace(1) @__id12, %__id11 undef, i32 0, i32 0, i32 %24)
  %26 = call i32 @nv.glv.load_i_p1_i(ptr addrspace(1) %25, i32 0, i32 2147483647, i32 0, i32 0, i32 undef)
  %27 = mul i32 %26, 1
  %28 = add i32 %27, %24
  call void @nv.glv.store_p1_i_i(ptr addrspace(1) %25, i32 %28, i32 0, i32 2147483647, i32 0, i32 0, i32 undef)
  ret void
}

; Function Attrs: nocallback nofree nosync nounwind willreturn memory(inaccessiblemem: readwrite)
declare noundef i32 @llvm.nvvm.read.sreg.i32(i32 immarg) #1

declare <3 x i32> @nv.glv.adjust_workgroup_id(<3 x i32>)

declare <3 x i32> @nv.glv.work.group.offset()

declare <3 x i32> @nv.glv.adjust_workgroup_size(<3 x i32>)

declare <3 x i32> @nv.glv.adjust_local_id(<3 x i32>)

declare ptr addrspace(1) @nv.glv.accesschain._p1_i._p1.__id11.3_i(ptr addrspace(1), %__id11, i32, i32, i32)

declare i32 @nv.glv.load_i_p1_i(ptr addrspace(1), i32, i32, i32, i32, i32)

declare void @nv.glv.store_p1_i_i(ptr addrspace(1), i32, i32, i32, i32, i32, i32)

attributes #0 = { noinline }
attributes #1 = { nocallback nofree nosync nounwind willreturn memory(inaccessiblemem: readwrite) }
