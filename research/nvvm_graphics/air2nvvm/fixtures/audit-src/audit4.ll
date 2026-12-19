; ModuleID = '/private/tmp/claude-501/s/156397552268/scratchpad/audit/audit4.air'
source_filename = "audit-src/audit4.metal"
target datalayout = "e-p:64:64:64-i1:8:8-i8:8:8-i16:16:16-i32:32:32-i64:64:64-f32:32:32-f64:64:64-v16:16:16-v24:32:32-v32:32:32-v48:64:64-v64:64:64-v96:128:128-v128:128:128-v192:256:256-v256:256:256-v512:512:512-v1024:1024:1024-n8:16:32"
target triple = "air64_v27-apple-macosx15.0.0"

%struct.IcbArgs = type { %"struct.metal::command_buffer", %"struct.metal::render_pipeline_state", ptr addrspace(1), ptr addrspace(2), ptr addrspace(1) }
%"struct.metal::command_buffer" = type { ptr addrspace(1) }
%"struct.metal::render_pipeline_state" = type { ptr addrspace(1) }
%struct.IcbComputeArgs = type { %"struct.metal::command_buffer", %"struct.metal::compute_pipeline_state", ptr addrspace(1) }
%"struct.metal::compute_pipeline_state" = type { ptr addrspace(1) }

; Function Attrs: mustprogress nounwind willreturn
define void @m12_encode_draw(ptr addrspace(1) nocapture noundef readonly align 8 dereferenceable(40) "air-buffer-no-alias" %0, ptr addrspace(2) nocapture noundef readonly align 4 dereferenceable(4) "air-buffer-no-alias" %1, i32 noundef %2) local_unnamed_addr #0 {
  %4 = getelementptr inbounds %struct.IcbArgs, ptr addrspace(1) %0, i64 0, i32 0, i32 0
  %5 = load ptr addrspace(1), ptr addrspace(1) %4, align 8, !tbaa.struct !38, !alias.scope !43, !noalias !46
  %6 = load i32, ptr addrspace(2) %1, align 4, !tbaa !48, !alias.scope !46, !noalias !43
  %7 = icmp ugt i32 %6, %2
  br i1 %7, label %9, label %8

8:                                                ; preds = %3
  tail call void @air.reset_render_command(ptr addrspace(1) nocapture %5, i32 %2) #4
  br label %27

9:                                                ; preds = %3
  %10 = getelementptr inbounds %struct.IcbArgs, ptr addrspace(1) %0, i64 0, i32 1, i32 0
  %11 = load ptr addrspace(1), ptr addrspace(1) %10, align 8, !tbaa.struct !50, !alias.scope !43, !noalias !46
  tail call void @air.set_pipeline_state_render_command(ptr addrspace(1) nocapture %5, i32 %2, ptr addrspace(1) readonly %11) #4
  %12 = getelementptr inbounds %struct.IcbArgs, ptr addrspace(1) %0, i64 0, i32 2
  %13 = load ptr addrspace(1), ptr addrspace(1) %12, align 8, !tbaa !53, !alias.scope !43, !noalias !46
  %14 = mul i32 %2, 3
  %15 = zext i32 %14 to i64
  %16 = getelementptr inbounds <4 x float>, ptr addrspace(1) %13, i64 %15
  %17 = bitcast ptr addrspace(1) %16 to ptr addrspace(1)
  tail call void @air.set_vertex_buffer_render_command.p1i8(ptr addrspace(1) nocapture %5, i32 %2, ptr addrspace(1) %17, i64 -1, i32 0) #4
  %18 = getelementptr inbounds %struct.IcbArgs, ptr addrspace(1) %0, i64 0, i32 3
  %19 = bitcast ptr addrspace(1) %18 to ptr addrspace(1)
  %20 = load ptr addrspace(2), ptr addrspace(1) %19, align 8, !tbaa !58, !alias.scope !43, !noalias !46
  tail call void @air.set_fragment_buffer_render_command.p2i8(ptr addrspace(1) nocapture %5, i32 %2, ptr addrspace(2) %20, i32 1) #4
  %21 = and i32 %2, 1
  %22 = icmp eq i32 %21, 0
  br i1 %22, label %26, label %23

23:                                               ; preds = %9
  %24 = getelementptr inbounds %struct.IcbArgs, ptr addrspace(1) %0, i64 0, i32 4
  %25 = load ptr addrspace(1), ptr addrspace(1) %24, align 8, !tbaa !59, !alias.scope !43, !noalias !46
  tail call void @air.draw_indexed_primitives_render_command.p1i16(ptr addrspace(1) nocapture %5, i32 %2, i32 3, i32 3, ptr addrspace(1) %25, i32 2, i32 0, i32 0) #4
  br label %27

26:                                               ; preds = %9
  tail call void @air.draw_primitives_render_command(ptr addrspace(1) nocapture %5, i32 %2, i32 3, i32 %14, i32 3, i32 1, i32 %2) #4
  br label %27

27:                                               ; preds = %26, %23, %8
  ret void
}

; Function Attrs: mustprogress nounwind willreturn
define void @m12_encode_dispatch(ptr addrspace(1) nocapture noundef readonly align 8 dereferenceable(24) "air-buffer-no-alias" %0, i32 noundef %1) local_unnamed_addr #1 {
  %3 = getelementptr inbounds %struct.IcbComputeArgs, ptr addrspace(1) %0, i64 0, i32 0, i32 0
  %4 = load ptr addrspace(1), ptr addrspace(1) %3, align 8, !tbaa.struct !38, !alias.scope !60
  %5 = getelementptr inbounds %struct.IcbComputeArgs, ptr addrspace(1) %0, i64 0, i32 1, i32 0
  %6 = load ptr addrspace(1), ptr addrspace(1) %5, align 8, !tbaa.struct !63, !alias.scope !60
  tail call void @air.set_pipeline_state_compute_command(ptr addrspace(1) nocapture %4, i32 %1, ptr addrspace(1) readonly %6) #4
  %7 = getelementptr inbounds %struct.IcbComputeArgs, ptr addrspace(1) %0, i64 0, i32 2
  %8 = load ptr addrspace(1), ptr addrspace(1) %7, align 8, !tbaa !66, !alias.scope !60
  %9 = shl i32 %1, 6
  %10 = zext i32 %9 to i64
  %11 = getelementptr inbounds i32, ptr addrspace(1) %8, i64 %10
  %12 = bitcast ptr addrspace(1) %11 to ptr addrspace(1)
  tail call void @air.set_kernel_buffer_compute_command.p1i8(ptr addrspace(1) nocapture %4, i32 %1, ptr addrspace(1) %12, i64 -1, i32 0) #4
  tail call void @air.set_threadgroup_memory_length_compute_command(ptr addrspace(1) nocapture %4, i32 %1, i32 256, i32 0) #4
  %13 = and i32 %1, 1
  %14 = icmp eq i32 %13, 0
  br i1 %14, label %16, label %15

15:                                               ; preds = %2
  tail call void @air.concurrent_dispatch_threads_compute_command(ptr addrspace(1) nocapture %4, i32 %1, <3 x i32> <i32 64, i32 1, i32 1>, <3 x i32> <i32 32, i32 1, i32 1>) #4
  br label %17

16:                                               ; preds = %2
  tail call void @air.concurrent_dispatch_threadgroups_compute_command(ptr addrspace(1) nocapture %4, i32 %1, <3 x i32> <i32 2, i32 1, i32 1>, <3 x i32> <i32 32, i32 1, i32 1>) #4
  br label %17

17:                                               ; preds = %16, %15
  tail call void @air.set_barrier_compute_command(ptr addrspace(1) nocapture %4, i32 %1) #4
  ret void
}

; Function Attrs: mustprogress nounwind willreturn
define void @m12_copy(ptr addrspace(1) nocapture noundef readonly align 8 dereferenceable(40) "air-buffer-no-alias" %0, ptr addrspace(1) nocapture noundef writeonly "air-buffer-no-alias" %1, i32 noundef %2) local_unnamed_addr #0 {
  %4 = icmp eq i32 %2, 0
  %5 = getelementptr inbounds %struct.IcbArgs, ptr addrspace(1) %0, i64 0, i32 0, i32 0
  %6 = load ptr addrspace(1), ptr addrspace(1) %5, align 8
  br i1 %4, label %7, label %9

7:                                                ; preds = %3
  %8 = tail call i32 @air.get_size_command_buffer(ptr addrspace(1) nocapture readonly %6) #5
  store i32 %8, ptr addrspace(1) %1, align 4, !tbaa !48, !alias.scope !69, !noalias !72
  br label %9

9:                                                ; preds = %7, %3
  %10 = add i32 %2, 1
  tail call void @air.copy_render_command(ptr addrspace(1) nocapture %6, i32 %10, ptr addrspace(1) nocapture readonly %6, i32 0) #4
  ret void
}

; Function Attrs: mustprogress nounwind willreturn
declare void @air.reset_render_command(ptr addrspace(1) nocapture, i32) local_unnamed_addr #2

; Function Attrs: mustprogress nounwind willreturn
declare void @air.set_pipeline_state_render_command(ptr addrspace(1) nocapture, i32, ptr addrspace(1) readonly) local_unnamed_addr #2

; Function Attrs: mustprogress nounwind willreturn
declare void @air.draw_primitives_render_command(ptr addrspace(1) nocapture, i32, i32, i32, i32, i32, i32) local_unnamed_addr #2

; Function Attrs: mustprogress nounwind willreturn
declare void @air.set_pipeline_state_compute_command(ptr addrspace(1) nocapture, i32, ptr addrspace(1) readonly) local_unnamed_addr #2

; Function Attrs: mustprogress nounwind willreturn
declare void @air.set_threadgroup_memory_length_compute_command(ptr addrspace(1) nocapture, i32, i32, i32) local_unnamed_addr #2

; Function Attrs: mustprogress nounwind willreturn
declare void @air.concurrent_dispatch_threads_compute_command(ptr addrspace(1) nocapture, i32, <3 x i32>, <3 x i32>) local_unnamed_addr #2

; Function Attrs: mustprogress nounwind willreturn
declare void @air.concurrent_dispatch_threadgroups_compute_command(ptr addrspace(1) nocapture, i32, <3 x i32>, <3 x i32>) local_unnamed_addr #2

; Function Attrs: mustprogress nounwind willreturn
declare void @air.set_barrier_compute_command(ptr addrspace(1) nocapture, i32) local_unnamed_addr #2

; Function Attrs: mustprogress nofree nounwind willreturn memory(read)
declare i32 @air.get_size_command_buffer(ptr addrspace(1) nocapture readonly) local_unnamed_addr #3

; Function Attrs: mustprogress nounwind willreturn
declare void @air.copy_render_command(ptr addrspace(1) nocapture, i32, ptr addrspace(1) nocapture readonly, i32) local_unnamed_addr #2

; Function Attrs: mustprogress nounwind willreturn
declare void @air.set_vertex_buffer_render_command.p1i8(ptr addrspace(1) nocapture, i32, ptr addrspace(1), i64, i32) local_unnamed_addr #2

; Function Attrs: mustprogress nounwind willreturn
declare void @air.set_fragment_buffer_render_command.p2i8(ptr addrspace(1) nocapture, i32, ptr addrspace(2), i32) local_unnamed_addr #2

; Function Attrs: mustprogress nounwind willreturn
declare void @air.draw_indexed_primitives_render_command.p1i16(ptr addrspace(1) nocapture, i32, i32, i32, ptr addrspace(1), i32, i32, i32) local_unnamed_addr #2

; Function Attrs: mustprogress nounwind willreturn
declare void @air.set_kernel_buffer_compute_command.p1i8(ptr addrspace(1) nocapture, i32, ptr addrspace(1), i64, i32) local_unnamed_addr #2

attributes #0 = { mustprogress nounwind willreturn "approx-func-fp-math"="true" "frame-pointer"="all" "min-legal-vector-width"="0" "no-builtins" "no-infs-fp-math"="true" "no-nans-fp-math"="true" "no-signed-zeros-fp-math"="true" "no-trapping-math"="true" "stack-protector-buffer-size"="8" "unsafe-fp-math"="true" }
attributes #1 = { mustprogress nounwind willreturn "approx-func-fp-math"="true" "frame-pointer"="all" "min-legal-vector-width"="96" "no-builtins" "no-infs-fp-math"="true" "no-nans-fp-math"="true" "no-signed-zeros-fp-math"="true" "no-trapping-math"="true" "stack-protector-buffer-size"="8" "unsafe-fp-math"="true" }
attributes #2 = { mustprogress nounwind willreturn }
attributes #3 = { mustprogress nofree nounwind willreturn memory(read) }
attributes #4 = { nounwind willreturn }
attributes #5 = { nounwind willreturn memory(read) }

!llvm.module.flags = !{!0, !1, !2, !3, !4, !5, !6, !7, !8}
!air.kernel = !{!9, !21, !28}
!air.compile_options = !{!31, !32, !33}
!llvm.ident = !{!34}
!air.version = !{!35}
!air.language_version = !{!36}
!air.source_file_name = !{!37}

!0 = !{i32 2, !"SDK Version", [2 x i32] [i32 26, i32 2]}
!1 = !{i32 1, !"wchar_size", i32 4}
!2 = !{i32 7, !"frame-pointer", i32 2}
!3 = !{i32 7, !"air.max_device_buffers", i32 31}
!4 = !{i32 7, !"air.max_constant_buffers", i32 31}
!5 = !{i32 7, !"air.max_threadgroup_buffers", i32 31}
!6 = !{i32 7, !"air.max_textures", i32 128}
!7 = !{i32 7, !"air.max_read_write_textures", i32 8}
!8 = !{i32 7, !"air.max_samplers", i32 16}
!9 = !{ptr @m12_encode_draw, !10, !11}
!10 = !{}
!11 = !{!12, !19, !20}
!12 = !{i32 0, !"air.indirect_buffer", !"air.buffer_size", i32 40, !"air.location_index", i32 0, i32 1, !"air.read_write", !"air.address_space", i32 1, !"air.struct_type_info", !13, !"air.arg_type_size", i32 40, !"air.arg_type_align_size", i32 8, !"air.arg_type_name", !"IcbArgs", !"air.arg_name", !"a"}
!13 = !{i32 0, i32 8, i32 0, !"command_buffer", !"cmd", !"air.indirect_argument", !14, i32 8, i32 8, i32 0, !"render_pipeline_state", !"pso", !"air.indirect_argument", !15, i32 16, i32 8, i32 0, !"float4", !"verts", !"air.indirect_argument", !16, i32 24, i32 8, i32 0, !"float4", !"frag", !"air.indirect_argument", !17, i32 32, i32 8, i32 0, !"ushort", !"idx", !"air.indirect_argument", !18}
!14 = !{i32 0, !"air.command_buffer", !"air.location_index", i32 0, i32 1, !"air.arg_type_name", !"command_buffer", !"air.arg_name", !"cmd"}
!15 = !{i32 1, !"air.render_pipeline_state", !"air.location_index", i32 1, i32 1, !"air.arg_type_name", !"render_pipeline_state", !"air.arg_name", !"pso"}
!16 = !{i32 2, !"air.buffer", !"air.location_index", i32 2, i32 1, !"air.read_write", !"air.address_space", i32 1, !"air.arg_type_size", i32 16, !"air.arg_type_align_size", i32 16, !"air.arg_type_name", !"float4", !"air.arg_name", !"verts"}
!17 = !{i32 3, !"air.buffer", !"air.location_index", i32 3, i32 1, !"air.read", !"air.address_space", i32 2, !"air.arg_type_size", i32 16, !"air.arg_type_align_size", i32 16, !"air.arg_type_name", !"float4", !"air.arg_name", !"frag"}
!18 = !{i32 4, !"air.buffer", !"air.location_index", i32 4, i32 1, !"air.read", !"air.address_space", i32 1, !"air.arg_type_size", i32 2, !"air.arg_type_align_size", i32 2, !"air.arg_type_name", !"ushort", !"air.arg_name", !"idx"}
!19 = !{i32 1, !"air.buffer", !"air.buffer_size", i32 4, !"air.location_index", i32 1, i32 1, !"air.read", !"air.address_space", i32 2, !"air.arg_type_size", i32 4, !"air.arg_type_align_size", i32 4, !"air.arg_type_name", !"uint", !"air.arg_name", !"n"}
!20 = !{i32 2, !"air.thread_position_in_grid", !"air.arg_type_name", !"uint", !"air.arg_name", !"i"}
!21 = !{ptr @m12_encode_dispatch, !10, !22}
!22 = !{!23, !27}
!23 = !{i32 0, !"air.indirect_buffer", !"air.buffer_size", i32 24, !"air.location_index", i32 0, i32 1, !"air.read_write", !"air.address_space", i32 1, !"air.struct_type_info", !24, !"air.arg_type_size", i32 24, !"air.arg_type_align_size", i32 8, !"air.arg_type_name", !"IcbComputeArgs", !"air.arg_name", !"a"}
!24 = !{i32 0, i32 8, i32 0, !"command_buffer", !"cmd", !"air.indirect_argument", !14, i32 8, i32 8, i32 0, !"compute_pipeline_state", !"pso", !"air.indirect_argument", !25, i32 16, i32 8, i32 0, !"uint", !"out", !"air.indirect_argument", !26}
!25 = !{i32 1, !"air.compute_pipeline_state", !"air.location_index", i32 1, i32 1, !"air.arg_type_name", !"compute_pipeline_state", !"air.arg_name", !"pso"}
!26 = !{i32 2, !"air.buffer", !"air.location_index", i32 2, i32 1, !"air.read_write", !"air.address_space", i32 1, !"air.arg_type_size", i32 4, !"air.arg_type_align_size", i32 4, !"air.arg_type_name", !"uint", !"air.arg_name", !"out"}
!27 = !{i32 1, !"air.thread_position_in_grid", !"air.arg_type_name", !"uint", !"air.arg_name", !"i"}
!28 = !{ptr @m12_copy, !10, !29}
!29 = !{!12, !30, !20}
!30 = !{i32 1, !"air.buffer", !"air.location_index", i32 1, i32 1, !"air.read_write", !"air.address_space", i32 1, !"air.arg_type_size", i32 4, !"air.arg_type_align_size", i32 4, !"air.arg_type_name", !"uint", !"air.arg_name", !"sz"}
!31 = !{!"air.compile.denorms_disable"}
!32 = !{!"air.compile.fast_math_enable"}
!33 = !{!"air.compile.framebuffer_fetch_enable"}
!34 = !{!"Apple metal version 32023.864 (metalfe-32023.864)"}
!35 = !{i32 2, i32 7, i32 0}
!36 = !{!"Metal", i32 3, i32 1, i32 0}
!37 = !{!"/Users/ike/xnu-nvg-work/wt-metal13/research/nvvm_graphics/air2nvvm/fixtures/audit-src/audit4.metal"}
!38 = !{i64 0, i64 8, !39}
!39 = !{!40, !40, i64 0}
!40 = !{!"__metal_command_buffer_t", !41, i64 0}
!41 = !{!"omnipotent char", !42, i64 0}
!42 = !{!"Simple C++ TBAA"}
!43 = !{!44}
!44 = distinct !{!44, !45, !"air-alias-scope-arg(0)"}
!45 = distinct !{!45, !"air-alias-scopes(m12_encode_draw)"}
!46 = !{!47}
!47 = distinct !{!47, !45, !"air-alias-scope-arg(1)"}
!48 = !{!49, !49, i64 0}
!49 = !{!"int", !41, i64 0}
!50 = !{i64 0, i64 8, !51}
!51 = !{!52, !52, i64 0}
!52 = !{!"__metal_render_pipeline_state_t", !41, i64 0}
!53 = !{!54, !57, i64 16}
!54 = !{!"_ZTS7IcbArgs", !55, i64 0, !56, i64 8, !57, i64 16, !57, i64 24, !57, i64 32}
!55 = !{!"_ZTSN5metal14command_bufferE", !40, i64 0}
!56 = !{!"_ZTSN5metal21render_pipeline_stateE", !52, i64 0}
!57 = !{!"any pointer", !41, i64 0}
!58 = !{!54, !57, i64 24}
!59 = !{!54, !57, i64 32}
!60 = !{!61}
!61 = distinct !{!61, !62, !"air-alias-scope-arg(0)"}
!62 = distinct !{!62, !"air-alias-scopes(m12_encode_dispatch)"}
!63 = !{i64 0, i64 8, !64}
!64 = !{!65, !65, i64 0}
!65 = !{!"__metal_compute_pipeline_state_t", !41, i64 0}
!66 = !{!67, !57, i64 16}
!67 = !{!"_ZTS14IcbComputeArgs", !55, i64 0, !68, i64 8, !57, i64 16}
!68 = !{!"_ZTSN5metal22compute_pipeline_stateE", !65, i64 0}
!69 = !{!70}
!70 = distinct !{!70, !71, !"air-alias-scope-arg(1)"}
!71 = distinct !{!71, !"air-alias-scopes(m12_copy)"}
!72 = !{!73}
!73 = distinct !{!73, !71, !"air-alias-scope-arg(0)"}
