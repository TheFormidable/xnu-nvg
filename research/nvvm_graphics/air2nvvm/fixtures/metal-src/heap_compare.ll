; own reproducer (18-dic): a depth2d from an argument buffer read by sample_compare (No Man's Sky PCF shadows refused
; "texture type comparedepth_2d<float>" on the heap path). Derived from metaltest/argument.ll.
; ModuleID = 'src/metaltest/argument.metal'
source_filename = "src/metaltest/argument.metal"
target datalayout = "e-p:64:64:64-i1:8:8-i8:8:8-i16:16:16-i32:32:32-i64:64:64-f32:32:32-f64:64:64-v16:16:16-v24:32:32-v32:32:32-v48:64:64-v64:64:64-v96:128:128-v128:128:128-v192:256:256-v256:256:256-v512:512:512-v1024:1024:1024-n8:16:32"
target triple = "air64_v28-apple-macosx26.0.0"

%struct.Args = type { i32 addrspace(1)*, i32 addrspace(1)*, %"struct.metal::texture2d", %"struct.metal::sampler" }
%"struct.metal::texture2d" = type { %struct._depth_2d_t addrspace(1)* }
%struct._depth_2d_t = type opaque
%"struct.metal::sampler" = type { %struct._sampler_t addrspace(2)* }
%struct._sampler_t = type opaque

; Function Attrs: convergent mustprogress nofree nounwind willreturn
define void @argumentOracle(%struct.Args addrspace(2)* nocapture noundef readonly align 8 dereferenceable(32) "air-buffer-no-alias" %0, i32 noundef %1) local_unnamed_addr #0 {
  %3 = getelementptr inbounds %struct.Args, %struct.Args addrspace(2)* %0, i64 0, i32 3, i32 0
  %4 = load %struct._sampler_t addrspace(2)*, %struct._sampler_t addrspace(2)* addrspace(2)* %3, align 8, !tbaa.struct !26, !alias.scope !31
  %5 = getelementptr inbounds %struct.Args, %struct.Args addrspace(2)* %0, i64 0, i32 2, i32 0
  %6 = load %struct._depth_2d_t addrspace(1)*, %struct._depth_2d_t addrspace(1)* addrspace(2)* %5, align 8, !tbaa !34, !alias.scope !31
  %7 = tail call { float, i8 } @air.sample_compare_depth_2d.f32(%struct._depth_2d_t addrspace(1)* nocapture readonly %6, %struct._sampler_t addrspace(2)* nocapture readonly %4, i32 1, <2 x float> <float 5.000000e-01, float 5.000000e-01>, float 5.000000e-01, i1 true, <2 x i32> zeroinitializer, i1 false, float 0.000000e+00, float 0.000000e+00, i32 0) #3
  %9 = extractvalue { float, i8 } %7, 0
  %10 = getelementptr inbounds %struct.Args, %struct.Args addrspace(2)* %0, i64 0, i32 0
  %11 = load i32 addrspace(1)*, i32 addrspace(1)* addrspace(2)* %10, align 8, !tbaa !37, !alias.scope !31
  %12 = zext i32 %1 to i64
  %13 = getelementptr inbounds i32, i32 addrspace(1)* %11, i64 %12
  %14 = load i32, i32 addrspace(1)* %13, align 4, !tbaa !41
  %15 = mul i32 %14, 3
  %16 = fmul float %9, 2.550000e+02
  %17 = tail call float @air.round.f32(float %16) #4
  %18 = tail call i32 @air.convert.u.i32.f.f32(float %17) #4
  %19 = add i32 %18, %15
  %20 = getelementptr inbounds %struct.Args, %struct.Args addrspace(2)* %0, i64 0, i32 1
  %21 = load i32 addrspace(1)*, i32 addrspace(1)* addrspace(2)* %20, align 8, !tbaa !43, !alias.scope !31
  %22 = getelementptr inbounds i32, i32 addrspace(1)* %21, i64 %12
  store i32 %19, i32 addrspace(1)* %22, align 4, !tbaa !41
  ret void
}

; Function Attrs: mustprogress nofree nosync nounwind readnone willreturn
declare i32 @air.convert.u.i32.f.f32(float) local_unnamed_addr #1

; Function Attrs: mustprogress nofree nosync nounwind readnone willreturn
declare float @air.round.f32(float) local_unnamed_addr #1

; Function Attrs: argmemonly convergent mustprogress nofree nounwind readonly willreturn
declare { float, i8 } @air.sample_compare_depth_2d.f32(%struct._depth_2d_t addrspace(1)* nocapture readonly, %struct._sampler_t addrspace(2)* nocapture readonly, i32, <2 x float>, float, i1, <2 x i32>, i1, float, float, i32) local_unnamed_addr #2

attributes #0 = { convergent mustprogress nofree nounwind willreturn "frame-pointer"="all" "min-legal-vector-width"="128" "no-builtins" "no-trapping-math"="true" "stack-protector-buffer-size"="8" }
attributes #1 = { mustprogress nofree nosync nounwind readnone willreturn }
attributes #2 = { argmemonly convergent mustprogress nofree nounwind readonly willreturn }
attributes #3 = { argmemonly convergent nounwind readonly willreturn }
attributes #4 = { nounwind readnone willreturn }

!llvm.module.flags = !{!0, !1, !2, !3, !4, !5, !6, !7, !8}
!air.kernel = !{!9}
!air.compile_options = !{!19, !20, !21}
!llvm.ident = !{!22}
!air.version = !{!23}
!air.language_version = !{!24}
!air.source_file_name = !{!25}

!0 = !{i32 2, !"SDK Version", [2 x i32] [i32 26, i32 5]}
!1 = !{i32 1, !"wchar_size", i32 4}
!2 = !{i32 7, !"frame-pointer", i32 2}
!3 = !{i32 7, !"air.max_device_buffers", i32 31}
!4 = !{i32 7, !"air.max_constant_buffers", i32 31}
!5 = !{i32 7, !"air.max_threadgroup_buffers", i32 31}
!6 = !{i32 7, !"air.max_textures", i32 128}
!7 = !{i32 7, !"air.max_read_write_textures", i32 8}
!8 = !{i32 7, !"air.max_samplers", i32 16}
!9 = !{void (%struct.Args addrspace(2)*, i32)* @argumentOracle, !10, !11}
!10 = !{}
!11 = !{!12, !18}
!12 = !{i32 0, !"air.indirect_buffer", !"air.buffer_size", i32 32, !"air.location_index", i32 0, i32 1, !"air.read", !"air.address_space", i32 2, !"air.struct_type_info", !13, !"air.arg_type_size", i32 32, !"air.arg_type_align_size", i32 8, !"air.arg_type_name", !"Args", !"air.arg_name", !"a"}
!13 = !{i32 0, i32 8, i32 0, !"uint", !"input", !"air.indirect_argument", !14, i32 8, i32 8, i32 0, !"uint", !"output", !"air.indirect_argument", !15, i32 16, i32 8, i32 0, !"depth2d<float, sample>", !"tex", !"air.indirect_argument", !16, i32 24, i32 8, i32 0, !"sampler", !"samp", !"air.indirect_argument", !17}
!14 = !{i32 0, !"air.buffer", !"air.location_index", i32 0, i32 1, !"air.read", !"air.address_space", i32 1, !"air.arg_type_size", i32 4, !"air.arg_type_align_size", i32 4, !"air.arg_type_name", !"uint", !"air.arg_name", !"input"}
!15 = !{i32 1, !"air.buffer", !"air.location_index", i32 1, i32 1, !"air.read_write", !"air.address_space", i32 1, !"air.arg_type_size", i32 4, !"air.arg_type_align_size", i32 4, !"air.arg_type_name", !"uint", !"air.arg_name", !"output"}
!16 = !{i32 2, !"air.texture", !"air.location_index", i32 2, i32 1, !"air.sample", !"air.arg_type_name", !"depth2d<float, sample>", !"air.arg_name", !"tex"}
!17 = !{i32 3, !"air.sampler", !"air.location_index", i32 3, i32 1, !"air.arg_type_name", !"sampler", !"air.arg_name", !"samp"}
!18 = !{i32 1, !"air.thread_position_in_grid", !"air.arg_type_name", !"uint", !"air.arg_name", !"i"}
!19 = !{!"air.compile.denorms_disable"}
!20 = !{!"air.compile.fast_math_disable"}
!21 = !{!"air.compile.framebuffer_fetch_enable"}
!22 = !{!"Apple metal version 32023.883 (metalfe-32023.883)"}
!23 = !{i32 2, i32 8, i32 0}
!24 = !{!"Metal", i32 3, i32 2, i32 0}
!25 = !{!"/Users/ike/Downloads/air-corpus-r3/src/metaltest/argument.metal"}
!26 = !{i64 0, i64 8, !27}
!27 = !{!28, !28, i64 0}
!28 = !{!"__metal_sampler_t", !29, i64 0}
!29 = !{!"omnipotent char", !30, i64 0}
!30 = !{!"Simple C++ TBAA"}
!31 = !{!32}
!32 = distinct !{!32, !33, !"air-alias-scope-arg(0)"}
!33 = distinct !{!33, !"air-alias-scopes(argumentOracle)"}
!34 = !{!35, !36, i64 0}
!35 = !{!"_ZTSN5metal9texture2dIfLNS_6accessE0ELNS_16memory_coherenceE0EvEE", !36, i64 0}
!36 = !{!"__metal_texture_2d_t", !29, i64 0}
!37 = !{!38, !39, i64 0}
!38 = !{!"_ZTS4Args", !39, i64 0, !39, i64 8, !35, i64 16, !40, i64 24}
!39 = !{!"any pointer", !29, i64 0}
!40 = !{!"_ZTSN5metal7samplerE", !28, i64 0}
!41 = !{!42, !42, i64 0}
!42 = !{!"int", !29, i64 0}
!43 = !{!38, !39, i64 8}
