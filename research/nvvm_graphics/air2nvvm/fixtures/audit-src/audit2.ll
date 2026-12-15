; ModuleID = '/private/tmp/claude-501/s/185310762557/scratchpad/audit2out/audit2.air'
source_filename = "audit-src/audit2.metal"
target datalayout = "e-p:64:64:64-i1:8:8-i8:8:8-i16:16:16-i32:32:32-i64:64:64-f32:32:32-f64:64:64-v16:16:16-v24:32:32-v32:32:32-v48:64:64-v64:64:64-v96:128:128-v128:128:128-v192:256:256-v256:256:256-v512:512:512-v1024:1024:1024-n8:16:32"
target triple = "air64_v27-apple-macosx15.0.0"

; Function Attrs: mustprogress nofree nosync nounwind willreturn memory(argmem: write)
define void @m_stagein(<4 x float> %0, <2 x i32> %1, <2 x half> %2, ptr addrspace(1) nocapture noundef writeonly "air-buffer-no-alias" %3, i32 noundef %4) local_unnamed_addr #0 {
  %6 = extractelement <2 x i32> %1, i64 0
  %7 = tail call fast float @air.convert.f.f32.u.i32(i32 %6) #6
  %8 = insertelement <4 x float> undef, float %7, i64 0
  %9 = extractelement <2 x i32> %1, i64 1
  %10 = tail call fast float @air.convert.f.f32.u.i32(i32 %9) #6
  %11 = insertelement <4 x float> %8, float %10, i64 1
  %12 = extractelement <2 x half> %2, i64 0
  %13 = fpext half %12 to float
  %14 = insertelement <4 x float> %11, float %13, i64 2
  %15 = extractelement <2 x half> %2, i64 1
  %16 = fpext half %15 to float
  %17 = insertelement <4 x float> %14, float %16, i64 3
  %18 = fadd fast <4 x float> %17, %0
  %19 = zext i32 %4 to i64
  %20 = getelementptr inbounds <4 x float>, ptr addrspace(1) %3, i64 %19
  store <4 x float> %18, ptr addrspace(1) %20, align 16, !tbaa !45, !alias.scope !48
  ret void
}

; Function Attrs: mustprogress nofree nosync nounwind willreturn memory(none)
declare float @air.convert.f.f32.u.i32(i32) local_unnamed_addr #1

; Function Attrs: mustprogress nofree norecurse nosync nounwind willreturn memory(none)
define float @m_twice(float noundef %0) local_unnamed_addr #2 {
  %2 = fmul fast float %0, 2.000000e+00
  ret float %2
}

; Function Attrs: mustprogress nofree norecurse nosync nounwind willreturn memory(none)
define float @m_plus1(float noundef %0) local_unnamed_addr #2 {
  %2 = fadd fast float %0, 1.000000e+00
  ret float %2
}

; Function Attrs: convergent mustprogress nounwind
define void @m_vft(ptr addrspace(1) nocapture readonly %0, ptr addrspace(1) nocapture noundef writeonly "air-buffer-no-alias" %1, ptr addrspace(2) nocapture noundef readonly align 4 dereferenceable(4) "air-buffer-no-alias" %2, i32 noundef %3) local_unnamed_addr #3 {
  %5 = load i32, ptr addrspace(2) %2, align 4, !tbaa !51, !alias.scope !53, !noalias !56
  %6 = tail call ptr @air.get_function_pointer_visible_function_table(ptr addrspace(1) nocapture readonly %0, i32 %5) #7, !alias.scope !59, !noalias !60
  %7 = bitcast ptr %6 to ptr
  %8 = tail call fast float @air.convert.f.f32.u.i32(i32 %3) #6
  %9 = tail call fast float %7(float noundef %8) #8
  %10 = zext i32 %3 to i64
  %11 = getelementptr inbounds float, ptr addrspace(1) %1, i64 %10
  store float %9, ptr addrspace(1) %11, align 4, !tbaa !61, !alias.scope !63, !noalias !64
  ret void
}

; Function Attrs: mustprogress nofree nosync nounwind willreturn memory(none)
define <{ <4 x float>, i32, <4 x float> }> @m_amp(i32 noundef %0, i16 noundef %1, i16 noundef %2) local_unnamed_addr #4 {
  %4 = shl i32 %0, 1
  %5 = and i32 %4, 2
  %6 = tail call fast float @air.convert.f.f32.u.i32(i32 %5) #6
  %7 = insertelement <2 x float> undef, float %6, i64 0
  %8 = and i32 %0, 2
  %9 = tail call fast float @air.convert.f.f32.u.i32(i32 %8) #6
  %10 = insertelement <2 x float> %7, float %9, i64 1
  %11 = fmul fast <2 x float> %10, splat (float 2.000000e+00)
  %12 = fadd fast <2 x float> %11, splat (float -1.000000e+00)
  %13 = shufflevector <2 x float> %12, <2 x float> poison, <4 x i32> <i32 0, i32 1, i32 poison, i32 poison>
  %14 = shufflevector <4 x float> %13, <4 x float> <float poison, float poison, float 5.000000e-01, float 1.000000e+00>, <4 x i32> <i32 0, i32 1, i32 6, i32 7>
  %15 = zext i16 %1 to i32
  %16 = tail call fast float @air.convert.f.f32.u.i16(i16 %1) #6
  %17 = tail call fast float @air.convert.f.f32.u.i16(i16 %2) #6
  %18 = fdiv fast float %16, %17
  %19 = insertelement <4 x float> <float poison, float 0.000000e+00, float 0.000000e+00, float 1.000000e+00>, float %18, i64 0
  %20 = insertvalue <{ <4 x float>, i32, <4 x float> }> undef, <4 x float> %14, 0
  %21 = insertvalue <{ <4 x float>, i32, <4 x float> }> %20, i32 %15, 1
  %22 = insertvalue <{ <4 x float>, i32, <4 x float> }> %21, <4 x float> %19, 2
  ret <{ <4 x float>, i32, <4 x float> }> %22
}

; Function Attrs: mustprogress nofree nosync nounwind willreturn memory(none)
declare float @air.convert.f.f32.u.i16(i16) local_unnamed_addr #1

; Function Attrs: mustprogress nofree nounwind willreturn memory(argmem: read)
declare ptr @air.get_function_pointer_visible_function_table(ptr addrspace(1) nocapture readonly, i32) local_unnamed_addr #5

attributes #0 = { mustprogress nofree nosync nounwind willreturn memory(argmem: write) "approx-func-fp-math"="true" "frame-pointer"="all" "min-legal-vector-width"="128" "no-builtins" "no-infs-fp-math"="true" "no-nans-fp-math"="true" "no-signed-zeros-fp-math"="true" "no-trapping-math"="true" "stack-protector-buffer-size"="8" "unsafe-fp-math"="true" }
attributes #1 = { mustprogress nofree nosync nounwind willreturn memory(none) }
attributes #2 = { mustprogress nofree norecurse nosync nounwind willreturn memory(none) "approx-func-fp-math"="true" "frame-pointer"="all" "min-legal-vector-width"="0" "no-builtins" "no-infs-fp-math"="true" "no-nans-fp-math"="true" "no-signed-zeros-fp-math"="true" "no-trapping-math"="true" "stack-protector-buffer-size"="8" "unsafe-fp-math"="true" }
attributes #3 = { convergent mustprogress nounwind "approx-func-fp-math"="true" "frame-pointer"="all" "min-legal-vector-width"="0" "no-builtins" "no-infs-fp-math"="true" "no-nans-fp-math"="true" "no-signed-zeros-fp-math"="true" "no-trapping-math"="true" "stack-protector-buffer-size"="8" "unsafe-fp-math"="true" }
attributes #4 = { mustprogress nofree nosync nounwind willreturn memory(none) "approx-func-fp-math"="true" "frame-pointer"="all" "min-legal-vector-width"="0" "no-builtins" "no-infs-fp-math"="true" "no-nans-fp-math"="true" "no-signed-zeros-fp-math"="true" "no-trapping-math"="true" "stack-protector-buffer-size"="8" "unsafe-fp-math"="true" }
attributes #5 = { mustprogress nofree nounwind willreturn memory(argmem: read) }
attributes #6 = { nounwind willreturn memory(none) }
attributes #7 = { nounwind willreturn memory(argmem: read) }
attributes #8 = { convergent nobuiltin nounwind "no-builtins" }

!llvm.module.flags = !{!0, !1, !2, !3, !4, !5, !6, !7, !8}
!air.kernel = !{!9, !17}
!air.visible = !{!23, !28}
!air.vertex = !{!29}
!air.compile_options = !{!38, !39, !40}
!llvm.ident = !{!41}
!air.version = !{!42}
!air.language_version = !{!43}
!air.source_file_name = !{!44}

!0 = !{i32 2, !"SDK Version", [2 x i32] [i32 26, i32 2]}
!1 = !{i32 1, !"wchar_size", i32 4}
!2 = !{i32 7, !"frame-pointer", i32 2}
!3 = !{i32 7, !"air.max_device_buffers", i32 31}
!4 = !{i32 7, !"air.max_constant_buffers", i32 31}
!5 = !{i32 7, !"air.max_threadgroup_buffers", i32 31}
!6 = !{i32 7, !"air.max_textures", i32 128}
!7 = !{i32 7, !"air.max_read_write_textures", i32 8}
!8 = !{i32 7, !"air.max_samplers", i32 16}
!9 = !{ptr @m_stagein, !10, !11}
!10 = !{}
!11 = !{!12, !13, !14, !15, !16}
!12 = !{i32 0, !"air.stage_in", !"air.location_index", i32 0, i32 1, !"air.arg_type_name", !"float4", !"air.arg_name", !"a"}
!13 = !{i32 1, !"air.stage_in", !"air.location_index", i32 1, i32 1, !"air.arg_type_name", !"uint2", !"air.arg_name", !"b"}
!14 = !{i32 2, !"air.stage_in", !"air.location_index", i32 2, i32 1, !"air.arg_type_name", !"half2", !"air.arg_name", !"c"}
!15 = !{i32 3, !"air.buffer", !"air.location_index", i32 3, i32 1, !"air.read_write", !"air.address_space", i32 1, !"air.arg_type_size", i32 16, !"air.arg_type_align_size", i32 16, !"air.arg_type_name", !"float4", !"air.arg_name", !"o"}
!16 = !{i32 4, !"air.thread_position_in_grid", !"air.arg_type_name", !"uint", !"air.arg_name", !"i"}
!17 = !{ptr @m_vft, !10, !18}
!18 = !{!19, !20, !21, !22}
!19 = !{i32 0, !"air.visible_function_table", !"air.location_index", i32 0, i32 1, !"air.read", !"air.arg_type_name", !"visible_function_table", !"air.arg_name", !"t"}
!20 = !{i32 1, !"air.buffer", !"air.location_index", i32 1, i32 1, !"air.read_write", !"air.address_space", i32 1, !"air.arg_type_size", i32 4, !"air.arg_type_align_size", i32 4, !"air.arg_type_name", !"float", !"air.arg_name", !"o"}
!21 = !{i32 2, !"air.buffer", !"air.buffer_size", i32 4, !"air.location_index", i32 2, i32 1, !"air.read", !"air.address_space", i32 2, !"air.arg_type_size", i32 4, !"air.arg_type_align_size", i32 4, !"air.arg_type_name", !"uint", !"air.arg_name", !"which"}
!22 = !{i32 3, !"air.thread_position_in_grid", !"air.arg_type_name", !"uint", !"air.arg_name", !"i"}
!23 = !{ptr @m_twice, !24, !26}
!24 = !{!25}
!25 = !{!"air.visible_output", !"air.arg_type_name", !"float"}
!26 = !{!27}
!27 = !{i32 0, !"air.visible_input", !"air.arg_type_name", !"float", !"air.arg_name", !"x"}
!28 = !{ptr @m_plus1, !24, !26}
!29 = !{ptr @m_amp, !30, !34}
!30 = !{!31, !32, !33}
!31 = !{!"air.position", !"air.shared", !"air.arg_type_name", !"float4", !"air.arg_name", !"p"}
!32 = !{!"air.render_target_array_index", !"air.arg_type_name", !"uint", !"air.arg_name", !"layer"}
!33 = !{!"air.vertex_output", !"generated(1cDv4_f)", !"air.arg_type_name", !"float4", !"air.arg_name", !"c"}
!34 = !{!35, !36, !37}
!35 = !{i32 0, !"air.vertex_id", !"air.arg_type_name", !"uint", !"air.arg_name", !"vid"}
!36 = !{i32 1, !"air.amplification_id", !"air.arg_type_name", !"ushort", !"air.arg_name", !"aid"}
!37 = !{i32 2, !"air.amplification_count", !"air.arg_type_name", !"ushort", !"air.arg_name", !"an"}
!38 = !{!"air.compile.denorms_disable"}
!39 = !{!"air.compile.fast_math_enable"}
!40 = !{!"air.compile.framebuffer_fetch_enable"}
!41 = !{!"Apple metal version 32023.864 (metalfe-32023.864)"}
!42 = !{i32 2, i32 7, i32 0}
!43 = !{!"Metal", i32 3, i32 1, i32 0}
!44 = !{!"~/xnu-nvg-work/wt-audit/research/nvvm_graphics/air2nvvm/fixtures/audit-src/audit2.metal"}
!45 = !{!46, !46, i64 0}
!46 = !{!"omnipotent char", !47, i64 0}
!47 = !{!"Simple C++ TBAA"}
!48 = !{!49}
!49 = distinct !{!49, !50, !"air-alias-scope-arg(3)"}
!50 = distinct !{!50, !"air-alias-scopes(m_stagein)"}
!51 = !{!52, !52, i64 0}
!52 = !{!"int", !46, i64 0}
!53 = !{!54}
!54 = distinct !{!54, !55, !"air-alias-scope-arg(2)"}
!55 = distinct !{!55, !"air-alias-scopes(m_vft)"}
!56 = !{!57, !58}
!57 = distinct !{!57, !55, !"air-alias-scope-arg(0)"}
!58 = distinct !{!58, !55, !"air-alias-scope-arg(1)"}
!59 = !{!57}
!60 = !{!58, !54}
!61 = !{!62, !62, i64 0}
!62 = !{!"float", !46, i64 0}
!63 = !{!58}
!64 = !{!57, !54}
