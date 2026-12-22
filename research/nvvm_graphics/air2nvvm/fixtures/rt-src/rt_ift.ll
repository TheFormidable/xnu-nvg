; ModuleID = 'rt_ift.air'
source_filename = "rt_ift.metal"
target datalayout = "e-p:64:64:64-i1:8:8-i8:8:8-i16:16:16-i32:32:32-i64:64:64-f32:32:32-f64:64:64-v16:16:16-v24:32:32-v32:32:32-v48:64:64-v64:64:64-v96:128:128-v128:128:128-v192:256:256-v256:256:256-v512:512:512-v1024:1024:1024-n8:16:32"
target triple = "air64_v27-apple-macosx15.0.0"

%struct.Payload = type { i32, float }

; Function Attrs: mustprogress nofree norecurse nosync nounwind willreturn memory(argmem: readwrite)
define i1 @triReject(<2 x float> noundef %0, i32 noundef %1, ptr addrspace(5) nocapture noundef align 4 dereferenceable(8) %2) local_unnamed_addr #0 {
  %4 = getelementptr inbounds %struct.Payload, ptr addrspace(5) %2, i64 0, i32 0
  %5 = load i32, ptr addrspace(5) %4, align 4, !tbaa !43
  %6 = add i32 %5, 1
  store i32 %6, ptr addrspace(5) %4, align 4, !tbaa !43
  %7 = extractelement <2 x float> %0, i64 0
  %8 = fcmp fast olt float %7, 5.000000e-01
  ret i1 %8
}

; Function Attrs: mustprogress nofree nosync nounwind willreturn memory(argmem: read)
define <{ i1, float }> @sphereHit(<3 x float> noundef %0, <3 x float> noundef %1, float noundef %2, float noundef %3, i32 noundef %4, i32 noundef %5, ptr addrspace(1) nocapture noundef readonly "air-buffer-no-alias" %6) local_unnamed_addr #1 {
  %8 = zext i32 %4 to i64
  %9 = getelementptr inbounds float, ptr addrspace(1) %6, i64 %8
  %10 = load float, ptr addrspace(1) %9, align 4, !tbaa !49, !alias.scope !50
  %11 = tail call fast float @air.dot.v3f32(<3 x float> %0, <3 x float> %1) #6
  %12 = tail call fast float @air.dot.v3f32(<3 x float> %0, <3 x float> %0) #6
  %13 = fmul fast float %10, %10
  %14 = fmul fast float %11, %11
  %15 = fsub fast float %13, %12
  %16 = fadd fast float %15, %14
  %17 = fcmp fast olt float %16, 0.000000e+00
  br i1 %17, label %25, label %18

18:                                               ; preds = %7
  %19 = tail call fast float @air.fast_sqrt.f32(float %16) #6
  %20 = fadd fast float %19, %11
  %21 = fneg fast float %20
  %22 = fcmp fast oge float %21, %2
  %23 = fcmp fast ole float %21, %3
  %24 = select i1 %22, i1 %23, i1 false
  br label %25

25:                                               ; preds = %18, %7
  %26 = phi i1 [ %24, %18 ], [ false, %7 ]
  %27 = phi float [ %21, %18 ], [ 0.000000e+00, %7 ]
  %28 = insertvalue <{ i1, float }> undef, i1 %26, 0
  %29 = insertvalue <{ i1, float }> %28, float %27, 1
  ret <{ i1, float }> %29
}

; Function Attrs: mustprogress nounwind willreturn
define void @rayTable(ptr addrspace(1) %0, ptr addrspace(1) nocapture noundef writeonly "air-buffer-no-alias" %1, ptr addrspace(1) %2, i32 noundef %3) local_unnamed_addr #2 {
  %5 = alloca i64, align 8
  %6 = and i32 %3, 1
  %7 = icmp eq i32 %6, 0
  %8 = select fast i1 %7, float 0.000000e+00, float 3.000000e+00
  %9 = insertelement <3 x float> <float poison, float 0.000000e+00, float 1.000000e+00>, float %8, i64 0
  %10 = bitcast ptr %5 to ptr
  call void @llvm.lifetime.start.p0(i64 8, ptr nonnull %10) #7
  store i64 0, ptr %5, align 8
  %11 = call { i32, float, i32, i32, ptr addrspace(1), <2 x float>, i1 } @air.intersect.triangle_data(<3 x float> %9, <3 x float> <float 0.000000e+00, float 0.000000e+00, float -1.000000e+00>, float 0x3F50624DE0000000, float 1.000000e+01, ptr addrspace(1) readonly %0, ptr addrspace(1) readonly %2, ptr nonnull align 4 %10, i64 8, i32 0, i32 0, i32 0, i32 0, i32 0, i32 3, i32 -1, i32 -1, i32 0, i1 false) #8
  %12 = extractvalue { i32, float, i32, i32, ptr addrspace(1), <2 x float>, i1 } %11, 0
  %13 = icmp eq i32 %12, 1
  %14 = bitcast ptr %5 to ptr
  %15 = load i32, ptr %14, align 8
  %16 = select i1 %13, i32 %15, i32 0
  %17 = zext i32 %3 to i64
  %18 = getelementptr inbounds i32, ptr addrspace(1) %1, i64 %17
  store i32 %16, ptr addrspace(1) %18, align 4, !tbaa !53, !alias.scope !54, !noalias !57
  call void @llvm.lifetime.end.p0(i64 8, ptr nonnull %10) #7
  ret void
}

; Function Attrs: mustprogress nofree nosync nounwind willreturn memory(none)
declare float @air.dot.v3f32(<3 x float>, <3 x float>) local_unnamed_addr #3

; Function Attrs: mustprogress nofree nosync nounwind willreturn memory(none)
declare float @air.fast_sqrt.f32(float) local_unnamed_addr #3

; Function Attrs: mustprogress nounwind willreturn
declare { i32, float, i32, i32, ptr addrspace(1), <2 x float>, i1 } @air.intersect.triangle_data(<3 x float>, <3 x float>, float, float, ptr addrspace(1) readonly, ptr addrspace(1) readonly, ptr, i64, i32, i32, i32, i32, i32, i32, i32, i32, i32, i1) local_unnamed_addr #4

; Function Attrs: nocallback nofree nosync nounwind willreturn memory(argmem: readwrite)
declare void @llvm.lifetime.start.p0(i64 immarg, ptr nocapture) #5

; Function Attrs: nocallback nofree nosync nounwind willreturn memory(argmem: readwrite)
declare void @llvm.lifetime.end.p0(i64 immarg, ptr nocapture) #5

attributes #0 = { mustprogress nofree norecurse nosync nounwind willreturn memory(argmem: readwrite) "approx-func-fp-math"="true" "frame-pointer"="all" "min-legal-vector-width"="64" "no-builtins" "no-infs-fp-math"="true" "no-nans-fp-math"="true" "no-signed-zeros-fp-math"="true" "no-trapping-math"="true" "stack-protector-buffer-size"="8" "unsafe-fp-math"="true" }
attributes #1 = { mustprogress nofree nosync nounwind willreturn memory(argmem: read) "approx-func-fp-math"="true" "frame-pointer"="all" "min-legal-vector-width"="96" "no-builtins" "no-infs-fp-math"="true" "no-nans-fp-math"="true" "no-signed-zeros-fp-math"="true" "no-trapping-math"="true" "stack-protector-buffer-size"="8" "unsafe-fp-math"="true" }
attributes #2 = { mustprogress nounwind willreturn "approx-func-fp-math"="true" "frame-pointer"="all" "min-legal-vector-width"="96" "no-builtins" "no-infs-fp-math"="true" "no-nans-fp-math"="true" "no-signed-zeros-fp-math"="true" "no-trapping-math"="true" "stack-protector-buffer-size"="8" "unsafe-fp-math"="true" }
attributes #3 = { mustprogress nofree nosync nounwind willreturn memory(none) }
attributes #4 = { mustprogress nounwind willreturn }
attributes #5 = { nocallback nofree nosync nounwind willreturn memory(argmem: readwrite) }
attributes #6 = { nounwind willreturn memory(none) }
attributes #7 = { nounwind }
attributes #8 = { nounwind willreturn }

!llvm.module.flags = !{!0, !1, !2, !3, !4, !5, !6, !7, !8}
!air.intersection = !{!9, !17}
!air.kernel = !{!29}
!air.compile_options = !{!36, !37, !38}
!llvm.ident = !{!39}
!air.version = !{!40}
!air.language_version = !{!41}
!air.source_file_name = !{!42}

!0 = !{i32 2, !"SDK Version", [2 x i32] [i32 26, i32 2]}
!1 = !{i32 1, !"wchar_size", i32 4}
!2 = !{i32 7, !"frame-pointer", i32 2}
!3 = !{i32 7, !"air.max_device_buffers", i32 31}
!4 = !{i32 7, !"air.max_constant_buffers", i32 31}
!5 = !{i32 7, !"air.max_threadgroup_buffers", i32 31}
!6 = !{i32 7, !"air.max_textures", i32 128}
!7 = !{i32 7, !"air.max_read_write_textures", i32 8}
!8 = !{i32 7, !"air.max_samplers", i32 16}
!9 = !{ptr @triReject, !10, !12, !"air.triangle", !"air.triangle_data"}
!10 = !{!11}
!11 = !{!"air.accept_intersection", !"air.arg_type_name", !"bool"}
!12 = !{!13, !14, !15}
!13 = !{i32 0, !"air.barycentric_coord", !"air.arg_type_name", !"float2", !"air.arg_name", !"bary"}
!14 = !{i32 1, !"air.primitive_id", !"air.arg_type_name", !"uint", !"air.arg_name", !"prim", !"air.arg_unused"}
!15 = !{i32 2, !"air.payload", !"air.struct_type_info", !16, !"air.arg_type_size", i32 8, !"air.arg_type_align_size", i32 4, !"air.arg_type_name", !"Payload", !"air.arg_name", !"p"}
!16 = !{i32 0, i32 4, i32 0, !"uint", !"hits", i32 4, i32 4, i32 0, !"float", !"t"}
!17 = !{ptr @sphereHit, !18, !21, !"air.bounding_box"}
!18 = !{!19, !20}
!19 = !{!"air.accept_intersection", !"air.arg_type_name", !"bool", !"air.arg_name", !"accept"}
!20 = !{!"air.distance", !"air.arg_type_name", !"float", !"air.arg_name", !"distance"}
!21 = !{!22, !23, !24, !25, !26, !27, !28}
!22 = !{i32 0, !"air.origin", !"air.arg_type_name", !"float3", !"air.arg_name", !"o"}
!23 = !{i32 1, !"air.direction", !"air.arg_type_name", !"float3", !"air.arg_name", !"d"}
!24 = !{i32 2, !"air.min_distance", !"air.arg_type_name", !"float", !"air.arg_name", !"tmin"}
!25 = !{i32 3, !"air.max_distance", !"air.arg_type_name", !"float", !"air.arg_name", !"tmax"}
!26 = !{i32 4, !"air.primitive_id", !"air.arg_type_name", !"uint", !"air.arg_name", !"prim"}
!27 = !{i32 5, !"air.geometry_id", !"air.arg_type_name", !"uint", !"air.arg_name", !"geom", !"air.arg_unused"}
!28 = !{i32 6, !"air.buffer", !"air.location_index", i32 0, i32 1, !"air.read", !"air.address_space", i32 1, !"air.arg_type_size", i32 4, !"air.arg_type_align_size", i32 4, !"air.arg_type_name", !"float", !"air.arg_name", !"radius"}
!29 = !{ptr @rayTable, !30, !31}
!30 = !{}
!31 = !{!32, !33, !34, !35}
!32 = !{i32 0, !"air.primitive_acceleration_structure", !"air.location_index", i32 0, i32 1, !"air.read", !"air.arg_type_name", !"acceleration_structure<>", !"air.arg_name", !"accel"}
!33 = !{i32 1, !"air.buffer", !"air.location_index", i32 1, i32 1, !"air.read_write", !"air.address_space", i32 1, !"air.arg_type_size", i32 4, !"air.arg_type_align_size", i32 4, !"air.arg_type_name", !"uint", !"air.arg_name", !"out"}
!34 = !{i32 2, !"air.intersection_function_table", !"air.location_index", i32 2, i32 1, !"air.read_write", !"air.arg_type_name", !"intersection_function_table<triangle_data>", !"air.arg_name", !"table"}
!35 = !{i32 3, !"air.thread_position_in_grid", !"air.arg_type_name", !"uint", !"air.arg_name", !"i"}
!36 = !{!"air.compile.denorms_disable"}
!37 = !{!"air.compile.fast_math_enable"}
!38 = !{!"air.compile.framebuffer_fetch_enable"}
!39 = !{!"Apple metal version 32023.864 (metalfe-32023.864)"}
!40 = !{i32 2, i32 7, i32 0}
!41 = !{!"Metal", i32 3, i32 1, i32 0}
!42 = !{!"/Users/ike/xnu-nvg-work/wt-metal13/research/nvvm_graphics/air2nvvm/fixtures/rt-src/rt_ift.metal"}
!43 = !{!44, !45, i64 0}
!44 = !{!"_ZTS7Payload", !45, i64 0, !48, i64 4}
!45 = !{!"int", !46, i64 0}
!46 = !{!"omnipotent char", !47, i64 0}
!47 = !{!"Simple C++ TBAA"}
!48 = !{!"float", !46, i64 0}
!49 = !{!48, !48, i64 0}
!50 = !{!51}
!51 = distinct !{!51, !52, !"air-alias-scope-arg(6)"}
!52 = distinct !{!52, !"air-alias-scopes(sphereHit)"}
!53 = !{!45, !45, i64 0}
!54 = !{!55}
!55 = distinct !{!55, !56, !"air-alias-scope-arg(1)"}
!56 = distinct !{!56, !"air-alias-scopes(rayTable)"}
!57 = !{!58, !59}
!58 = distinct !{!58, !56, !"air-alias-scope-arg(0)"}
!59 = distinct !{!59, !56, !"air-alias-scope-arg(2)"}
