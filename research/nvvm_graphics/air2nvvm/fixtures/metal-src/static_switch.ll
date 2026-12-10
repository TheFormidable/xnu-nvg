; static_switch: special.air with a switch in air.static_init (VideoToolbox's VTMTSComputeFunction, 28th K1); the
; switch reads @_ZL3src, which the second initializer writes from the function constant (as VTMetalTransferSessionShaders
; reads _FC_src0CVFourCC), listed first so it has to wait for the writer. A third one turns the bool constant flag into
; a float with air.convert.f.f32.u.i1 (VTMTSComputeFunction, 29th K1), and flag may be left unset (QuartzCore's
; fc_perspective): not defined, so it reads as false and the kernel adds 40; flag=1 adds 41
source_filename = "static_switch.metal"
target datalayout = "e-p:64:64:64-i1:8:8-i8:8:8-i16:16:16-i32:32:32-i64:64:64-f32:32:32-f64:64:64-v16:16:16-v24:32:32-v32:32:32-v48:64:64-v64:64:64-v96:128:128-v128:128:128-v192:256:256-v256:256:256-v512:512:512-v1024:1024:1024-n8:16:32"
target triple = "air64_v28-apple-macosx26.0.0"

@_ZL10multiplier = internal unnamed_addr addrspace(2) global i32 undef, align 4
@_Z10multiplier.MTL_FC_INIT_0_j = linkonce_odr hidden local_unnamed_addr addrspace(2) externally_initialized constant i32 undef, section "air.fc_initializer", align 4
@_Z4flag.MTL_FC_INIT_1_b = linkonce_odr hidden local_unnamed_addr addrspace(2) externally_initialized constant i8 undef, section "air.fc_initializer", align 1
@_ZL4bias = internal unnamed_addr addrspace(2) global float undef, align 4
@_ZL3src = internal unnamed_addr addrspace(2) global i32 undef, align 4
@llvm.global_ctors = appending global [3 x { i32, ptr, ptr }] [{ i32, ptr, ptr } { i32 65535, ptr @_GLOBAL__sub_I_special.metal, ptr null }, { i32, ptr, ptr } { i32 65535, ptr @_GLOBAL__sub_I_src.metal, ptr null }, { i32, ptr, ptr } { i32 65535, ptr @_GLOBAL__sub_I_bias.metal, ptr null }]

; Function Attrs: mustprogress nofree norecurse nosync nounwind willreturn
define void @specialize(ptr addrspace(1) nocapture noundef writeonly "air-buffer-no-alias" %0, i32 noundef %1) local_unnamed_addr #0 {
  %3 = load i32, ptr addrspace(2) @_ZL10multiplier, align 4, !tbaa !22
  %4 = mul i32 %3, %1
  %b = load float, ptr addrspace(2) @_ZL4bias, align 4
  %bi = fptoui float %b to i32
  %bj = add i32 %bi, 40
  %5 = add i32 %4, %bj
  %6 = zext i32 %1 to i64
  %7 = getelementptr inbounds i32, ptr addrspace(1) %0, i64 %6
  store i32 %5, ptr addrspace(1) %7, align 4, !tbaa !22, !alias.scope !26
  ret void
}

; Function Attrs: mustprogress nofree norecurse nosync nounwind willreturn memory(write)
define internal void @_GLOBAL__sub_I_special.metal() #1 section "air.static_init" {
  %1 = load i32, ptr addrspace(2) @_ZL3src, align 4
  switch i32 %1, label %d [
    i32 1, label %a
    i32 2, label %b
  ]
a:
  br label %e
b:
  br label %e
d:
  br label %e
e:
  %v = phi i32 [ 3, %a ], [ 5, %b ], [ 7, %d ]
  store i32 %v, ptr addrspace(2) @_ZL10multiplier, align 4
  ret void
}

define internal void @_GLOBAL__sub_I_src.metal() #1 section "air.static_init" {
  %1 = load i32, ptr addrspace(2) @_Z10multiplier.MTL_FC_INIT_0_j, align 4
  store i32 %1, ptr addrspace(2) @_ZL3src, align 4
  ret void
}

define internal void @_GLOBAL__sub_I_bias.metal() #1 section "air.static_init" {
  %d = call i1 @air.is_function_constant_defined(ptr addrspace(2) @_Z4flag.MTL_FC_INIT_1_b)
  %l = load i8, ptr addrspace(2) @_Z4flag.MTL_FC_INIT_1_b, align 1
  %t = trunc i8 %l to i1
  %v = select i1 %d, i1 %t, i1 false
  %f = call float @air.convert.f.f32.u.i1(i1 %v)
  store float %f, ptr addrspace(2) @_ZL4bias, align 4
  ret void
}

declare i1 @air.is_function_constant_defined(ptr addrspace(2))
declare float @air.convert.f.f32.u.i1(i1)

attributes #0 = { mustprogress nofree norecurse nosync nounwind willreturn "frame-pointer"="all" "min-legal-vector-width"="0" "no-builtins" "no-trapping-math"="true" "stack-protector-buffer-size"="8" }
attributes #1 = { mustprogress nofree norecurse nosync nounwind willreturn memory(write) "frame-pointer"="all" "min-legal-vector-width"="0" "no-builtins" "no-trapping-math"="true" "stack-protector-buffer-size"="8" }

!llvm.module.flags = !{!0, !1, !2, !3, !4, !5, !6, !7, !8}
!air.kernel = !{!9}
!air.compile_options = !{!14, !15, !16}
!air.function_constants = !{!17, !29}
!llvm.ident = !{!18}
!air.version = !{!19}
!air.language_version = !{!20}
!air.source_file_name = !{!21}

!0 = !{i32 2, !"SDK Version", [2 x i32] [i32 26, i32 5]}
!1 = !{i32 1, !"wchar_size", i32 4}
!2 = !{i32 7, !"frame-pointer", i32 2}
!3 = !{i32 7, !"air.max_device_buffers", i32 31}
!4 = !{i32 7, !"air.max_constant_buffers", i32 31}
!5 = !{i32 7, !"air.max_threadgroup_buffers", i32 31}
!6 = !{i32 7, !"air.max_textures", i32 128}
!7 = !{i32 7, !"air.max_read_write_textures", i32 8}
!8 = !{i32 7, !"air.max_samplers", i32 16}
!9 = !{ptr @specialize, !10, !11}
!10 = !{}
!11 = !{!12, !13}
!12 = !{i32 0, !"air.buffer", !"air.location_index", i32 0, i32 1, !"air.read_write", !"air.address_space", i32 1, !"air.arg_type_size", i32 4, !"air.arg_type_align_size", i32 4, !"air.arg_type_name", !"uint", !"air.arg_name", !"out"}
!13 = !{i32 1, !"air.thread_position_in_grid", !"air.arg_type_name", !"uint", !"air.arg_name", !"i"}
!14 = !{!"air.compile.denorms_disable"}
!15 = !{!"air.compile.fast_math_disable"}
!16 = !{!"air.compile.framebuffer_fetch_enable"}
!17 = !{ptr addrspace(2) @_Z10multiplier.MTL_FC_INIT_0_j, !"uint", !"multiplier", i32 0}
!18 = !{!"Apple metal version 32023.883 (metalfe-32023.883)"}
!19 = !{i32 2, i32 8, i32 0}
!20 = !{!"Metal", i32 3, i32 2, i32 0}
!21 = !{!"static_switch.metal"}
!22 = !{!23, !23, i64 0}
!23 = !{!"int", !24, i64 0}
!24 = !{!"omnipotent char", !25, i64 0}
!25 = !{!"Simple C++ TBAA"}
!26 = !{!27}
!27 = distinct !{!27, !28, !"air-alias-scope-arg(0)"}
!28 = distinct !{!28, !"air-alias-scopes(specialize)"}
!29 = !{ptr addrspace(2) @_Z4flag.MTL_FC_INIT_1_b, !"bool", !"flag", i32 1}
