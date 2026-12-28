source_filename = "audit3.metal"
target datalayout = "e-p:64:64:64-i1:8:8-i8:8:8-i16:16:16-i32:32:32-i64:64:64-f32:32:32-f64:64:64-v16:16:16-v24:32:32-v32:32:32-v48:64:64-v64:64:64-v96:128:128-v128:128:128-v192:256:256-v256:256:256-v512:512:512-v1024:1024:1024-n8:16:32"
target triple = "air64_v28-apple-macosx26.0.0"

%"struct.metal::sampler" = type { ptr addrspace(2) }
%struct.S10Local = type { float, i32, <4 x float> }
%"struct.metal::_atomic" = type { i32 }
%"struct.metal::_atomic.0" = type { i32 }
%struct.S10Tex = type <{ %"struct.metal::texture2d", float, [4 x i8] }>
%"struct.metal::texture2d" = type { ptr addrspace(1) }
%struct.S10Arg = type { %"struct.metal::texture2d" }

@_ZL9s10_table = internal unnamed_addr addrspace(2) constant [2 x %"struct.metal::sampler"] [%"struct.metal::sampler" { ptr addrspace(2) @__air_sampler_state }, %"struct.metal::sampler" { ptr addrspace(2) @__air_sampler_state.1 }], align 8
@__air_sampler_state = internal addrspace(2) constant [2 x i64] [i64 34901797601017929, i64 0], align 8
@__air_sampler_state.1 = internal addrspace(2) constant [2 x i64] [i64 34901797601020562, i64 0], align 8

; Function Attrs: mustprogress nofree noinline nosync nounwind willreturn memory(argmem: read)
define float @_Z8s10_readRK8S10Localj(ptr nocapture noundef nonnull readonly align 16 dereferenceable(32) %0, i32 noundef %1) local_unnamed_addr #0 {
  %3 = getelementptr inbounds %struct.S10Local, ptr %0, i64 0, i32 0
  %4 = load float, ptr %3, align 16, !tbaa !51
  %5 = getelementptr inbounds %struct.S10Local, ptr %0, i64 0, i32 1
  %6 = load i32, ptr %5, align 4, !tbaa !57
  %7 = tail call fast float @air.convert.f.f32.u.i32(i32 %6) #13
  %8 = fadd fast float %7, %4
  %9 = getelementptr inbounds %struct.S10Local, ptr %0, i64 0, i32 2
  %10 = load <4 x float>, ptr %9, align 16, !tbaa !58
  %11 = and i32 %1, 3
  %12 = extractelement <4 x float> %10, i32 %11
  %13 = fadd fast float %8, %12
  ret float %13
}

; Function Attrs: mustprogress nofree nosync nounwind willreturn memory(none)
declare float @air.convert.f.f32.u.i32(i32) local_unnamed_addr #1

; Function Attrs: convergent mustprogress nofree nosync nounwind willreturn memory(argmem: write)
define void @s10_struct(ptr addrspace(1) nocapture noundef writeonly "air-buffer-no-alias" %0, i32 noundef %1) local_unnamed_addr #2 {
  %3 = alloca %struct.S10Local, align 16
  %4 = bitcast ptr %3 to ptr
  call void @llvm.lifetime.start.p0(i64 32, ptr nonnull %4) #14
  %5 = tail call fast float @air.convert.f.f32.u.i32(i32 %1) #13
  %6 = getelementptr inbounds %struct.S10Local, ptr %3, i64 0, i32 0
  store float %5, ptr %6, align 16, !tbaa !51
  %7 = mul i32 %1, 3
  %8 = getelementptr inbounds %struct.S10Local, ptr %3, i64 0, i32 1
  store i32 %7, ptr %8, align 4, !tbaa !57
  %9 = insertelement <4 x float> poison, float %5, i64 0
  %10 = shufflevector <4 x float> %9, <4 x float> poison, <4 x i32> zeroinitializer
  %11 = fmul fast <4 x float> %10, <float 1.000000e+00, float 2.000000e+00, float 3.000000e+00, float 4.000000e+00>
  %12 = getelementptr inbounds %struct.S10Local, ptr %3, i64 0, i32 2
  store <4 x float> %11, ptr %12, align 16, !tbaa !58
  %13 = call fast float @_Z8s10_readRK8S10Localj(ptr noundef nonnull align 16 dereferenceable(32) %3, i32 noundef %1) #15
  %14 = zext i32 %1 to i64
  %15 = getelementptr inbounds float, ptr addrspace(1) %0, i64 %14
  store float %13, ptr addrspace(1) %15, align 4, !tbaa !59, !alias.scope !60
  call void @llvm.lifetime.end.p0(i64 32, ptr nonnull %4) #14
  ret void
}

; Function Attrs: mustprogress nofree norecurse nosync nounwind willreturn memory(argmem: readwrite)
define void @s10_unaligned(ptr addrspace(1) nocapture noundef readonly "air-buffer-no-alias" %0, ptr addrspace(1) nocapture noundef readonly "air-buffer-no-alias" %1, ptr addrspace(1) nocapture noundef writeonly "air-buffer-no-alias" %2, i32 noundef %3) local_unnamed_addr #3 {
  %5 = shl i32 %3, 2
  %6 = zext i32 %5 to i64
  %7 = getelementptr inbounds i8, ptr addrspace(1) %0, i64 %6
  %8 = getelementptr inbounds i8, ptr addrspace(1) %7, i64 4
  %9 = bitcast ptr addrspace(1) %8 to ptr addrspace(1)
  %10 = load float, ptr addrspace(1) %9, align 4, !alias.scope !63, !noalias !66
  %11 = getelementptr inbounds i8, ptr addrspace(1) %8, i64 4
  %12 = bitcast ptr addrspace(1) %11 to ptr addrspace(1)
  %13 = load float, ptr addrspace(1) %12, align 4, !alias.scope !63, !noalias !66
  %14 = getelementptr inbounds i8, ptr addrspace(1) %8, i64 8
  %15 = bitcast ptr addrspace(1) %14 to ptr addrspace(1)
  %16 = load float, ptr addrspace(1) %15, align 4, !alias.scope !63, !noalias !66
  %17 = getelementptr inbounds i8, ptr addrspace(1) %8, i64 12
  %18 = bitcast ptr addrspace(1) %17 to ptr addrspace(1)
  %19 = load float, ptr addrspace(1) %18, align 4, !alias.scope !63, !noalias !66
  %20 = zext i32 %3 to i64
  %21 = getelementptr inbounds [3 x float], ptr addrspace(1) %1, i64 %20, i64 0
  %22 = load float, ptr addrspace(1) %21, align 4, !alias.scope !69, !noalias !70
  %23 = getelementptr inbounds [3 x float], ptr addrspace(1) %1, i64 %20, i64 1
  %24 = load float, ptr addrspace(1) %23, align 4, !alias.scope !69, !noalias !70
  %25 = getelementptr inbounds [3 x float], ptr addrspace(1) %1, i64 %20, i64 2
  %26 = load float, ptr addrspace(1) %25, align 4, !alias.scope !69, !noalias !70
  %27 = fadd fast float %13, %10
  %28 = fadd fast float %27, %16
  %29 = fadd fast float %28, %19
  %30 = fadd fast float %29, %22
  %31 = fadd fast float %30, %24
  %32 = fadd fast float %31, %26
  %33 = getelementptr inbounds float, ptr addrspace(1) %2, i64 %20
  store float %32, ptr addrspace(1) %33, align 4, !tbaa !59, !alias.scope !71, !noalias !72
  ret void
}

; Function Attrs: mustprogress nounwind willreturn
define void @s10_atomics(ptr addrspace(1) nocapture noundef "air-buffer-no-alias" %0, ptr addrspace(1) nocapture noundef "air-buffer-no-alias" %1, i32 noundef %2) local_unnamed_addr #4 {
  %4 = alloca i32, align 4
  %5 = getelementptr inbounds %"struct.metal::_atomic", ptr addrspace(1) %0, i64 0, i32 0
  %6 = tail call i32 @air.atomic.global.max.u.i32(ptr addrspace(1) nocapture %5, i32 %2, i32 0, i32 2, i1 true) #16
  %7 = sub nsw i32 0, %2
  %8 = getelementptr inbounds %"struct.metal::_atomic.0", ptr addrspace(1) %1, i64 0, i32 0
  %9 = tail call i32 @air.atomic.global.min.s.i32(ptr addrspace(1) nocapture %8, i32 %7, i32 0, i32 2, i1 true) #16
  %10 = bitcast ptr %4 to ptr
  call void @llvm.lifetime.start.p0(i64 4, ptr nonnull %10) #14
  store i32 0, ptr %4, align 4, !tbaa !73
  %11 = getelementptr inbounds %"struct.metal::_atomic", ptr addrspace(1) %0, i64 1, i32 0
  %12 = call i32 @air.atomic.global.cmpxchg.weak.i32(ptr addrspace(1) nocapture %11, ptr nocapture nonnull %4, i32 %2, i32 0, i32 0, i32 2, i1 true) #16
  call void @llvm.lifetime.end.p0(i64 4, ptr nonnull %10) #14
  ret void
}

; Function Attrs: convergent mustprogress nofree nounwind willreturn
define void @s10_samplers(ptr addrspace(1) %0, ptr nocapture readonly byval([2 x ptr addrspace(2)]) %1, ptr addrspace(1) nocapture noundef writeonly "air-buffer-no-alias" %2, ptr addrspace(2) nocapture noundef readonly align 4 dereferenceable(4) "air-buffer-no-alias" %3, i32 noundef %4) local_unnamed_addr #5 {
  %6 = tail call fast float @air.convert.f.f32.u.i32(i32 %4) #13
  %7 = fmul fast float %6, 1.562500e-02
  %8 = insertelement <2 x float> <float poison, float 5.000000e-01>, float %7, i64 0
  %9 = load i32, ptr addrspace(2) %3, align 4, !tbaa !73, !alias.scope !74, !noalias !77
  %10 = and i32 %9, 1
  %11 = icmp eq i32 %10, 0
  %12 = select i1 %11, ptr addrspace(2) @__air_sampler_state, ptr addrspace(2) @__air_sampler_state.1
  %13 = tail call { <4 x float>, i8 } @air.sample_texture_2d.v4f32(ptr addrspace(1) nocapture readonly %0, ptr addrspace(2) nocapture readonly %12, <2 x float> %8, i1 true, <2 x i32> zeroinitializer, i1 true, float 0.000000e+00, float 0.000000e+00, i32 0) #17
  %14 = extractvalue { <4 x float>, i8 } %13, 0
  %15 = zext i32 %10 to i64
  %16 = getelementptr inbounds [2 x %"struct.metal::sampler"], ptr addrspace(2) @_ZL9s10_table, i64 0, i64 %15, i32 0
  %17 = load ptr addrspace(2), ptr addrspace(2) %16, align 8, !tbaa.struct !81
  %18 = tail call { <4 x float>, i8 } @air.sample_texture_2d.v4f32(ptr addrspace(1) nocapture readonly %0, ptr addrspace(2) nocapture readonly %17, <2 x float> %8, i1 true, <2 x i32> zeroinitializer, i1 true, float 0.000000e+00, float 0.000000e+00, i32 0) #17
  %19 = extractvalue { <4 x float>, i8 } %18, 0
  %20 = fadd fast <4 x float> %19, %14
  %21 = bitcast ptr %1 to ptr
  %22 = getelementptr inbounds [2 x %"struct.metal::sampler"], ptr %21, i64 0, i64 %15, i32 0
  %23 = load ptr addrspace(2), ptr %22, align 8, !tbaa.struct !81, !alias.scope !84, !noalias !85
  %24 = tail call { <4 x float>, i8 } @air.sample_texture_2d.v4f32(ptr addrspace(1) nocapture readonly %0, ptr addrspace(2) nocapture readonly %23, <2 x float> %8, i1 true, <2 x i32> zeroinitializer, i1 true, float 0.000000e+00, float 0.000000e+00, i32 0) #17
  %25 = extractvalue { <4 x float>, i8 } %24, 0
  %26 = fadd fast <4 x float> %20, %25
  %27 = zext i32 %4 to i64
  %28 = getelementptr inbounds <4 x float>, ptr addrspace(1) %2, i64 %27
  store <4 x float> %26, ptr addrspace(1) %28, align 16, !tbaa !58, !alias.scope !86, !noalias !87
  ret void
}

; Function Attrs: mustprogress nofree nounwind willreturn memory(read)
define <4 x float> @_Z9s10_fetchRK6S10TexDv2_j(ptr nocapture noundef nonnull readonly align 8 dereferenceable(12) %0, <2 x i32> noundef %1) local_unnamed_addr #6 {
  %3 = getelementptr inbounds %struct.S10Tex, ptr %0, i64 0, i32 0, i32 0
  %4 = load ptr addrspace(1), ptr %3, align 8, !tbaa !88
  %5 = tail call ptr addrspace(2) @air.get_read_sampler() #18
  %6 = tail call { <4 x float>, i8 } @air.read_texture_2d.v4f32(ptr addrspace(1) nocapture readonly %4, ptr addrspace(2) %5, <2 x i32> %1, <2 x i32> zeroinitializer, i32 0, i32 0) #19
  %7 = extractvalue { <4 x float>, i8 } %6, 0
  %8 = getelementptr inbounds %struct.S10Tex, ptr %0, i64 0, i32 1
  %9 = load float, ptr %8, align 8, !tbaa !91
  %10 = insertelement <4 x float> poison, float %9, i64 0
  %11 = shufflevector <4 x float> %10, <4 x float> poison, <4 x i32> zeroinitializer
  %12 = fmul fast <4 x float> %11, %7
  ret <4 x float> %12
}

; Function Attrs: mustprogress nofree nounwind willreturn
define void @s10_texfield(ptr addrspace(1) %0, ptr addrspace(1) nocapture noundef writeonly "air-buffer-no-alias" %1, i32 noundef %2) local_unnamed_addr #7 {
  %4 = insertelement <2 x i32> <i32 poison, i32 0>, i32 %2, i64 0
  %5 = tail call ptr addrspace(2) @air.get_read_sampler() #18
  %6 = tail call { <4 x float>, i8 } @air.read_texture_2d.v4f32(ptr addrspace(1) nocapture readonly %0, ptr addrspace(2) %5, <2 x i32> %4, <2 x i32> zeroinitializer, i32 0, i32 0) #19
  %7 = extractvalue { <4 x float>, i8 } %6, 0
  %8 = fmul fast <4 x float> %7, splat (float 2.000000e+00)
  %9 = zext i32 %2 to i64
  %10 = getelementptr inbounds <4 x float>, ptr addrspace(1) %1, i64 %9
  store <4 x float> %8, ptr addrspace(1) %10, align 16, !tbaa !58, !alias.scope !93, !noalias !96
  ret void
}

; Function Attrs: mustprogress nofree nounwind willreturn
define void @s10_texid(ptr addrspace(2) nocapture noundef readonly align 8 dereferenceable(8) "air-buffer-no-alias" %0, ptr addrspace(1) nocapture noundef writeonly "air-buffer-no-alias" %1, i32 noundef %2) local_unnamed_addr #7 {
  %4 = insertelement <2 x i32> <i32 poison, i32 0>, i32 %2, i64 0
  %5 = getelementptr inbounds %struct.S10Arg, ptr addrspace(2) %0, i64 0, i32 0, i32 0
  %6 = load ptr addrspace(1), ptr addrspace(2) %5, align 8, !tbaa !88, !alias.scope !98, !noalias !101
  %7 = tail call ptr addrspace(2) @air.get_read_sampler() #18
  %8 = tail call { <4 x float>, i8 } @air.read_texture_2d.v4f32(ptr addrspace(1) nocapture readonly %6, ptr addrspace(2) %7, <2 x i32> %4, <2 x i32> zeroinitializer, i32 0, i32 0) #19
  %9 = extractvalue { <4 x float>, i8 } %8, 0
  %10 = zext i32 %2 to i64
  %11 = getelementptr inbounds <4 x float>, ptr addrspace(1) %1, i64 %10
  store <4 x float> %9, ptr addrspace(1) %11, align 16, !tbaa !58, !alias.scope !101, !noalias !98
  ret void
}

; Function Attrs: mustprogress nounwind willreturn
declare i32 @air.atomic.global.max.u.i32(ptr addrspace(1) nocapture, i32, i32, i32, i1) local_unnamed_addr #8

; Function Attrs: mustprogress nounwind willreturn
declare i32 @air.atomic.global.min.s.i32(ptr addrspace(1) nocapture, i32, i32, i32, i1) local_unnamed_addr #8

; Function Attrs: mustprogress nounwind willreturn
declare i32 @air.atomic.global.cmpxchg.weak.i32(ptr addrspace(1) nocapture, ptr nocapture, i32, i32, i32, i32, i1) local_unnamed_addr #8

; Function Attrs: convergent mustprogress nofree nounwind willreturn memory(argmem: read)
declare { <4 x float>, i8 } @air.sample_texture_2d.v4f32(ptr addrspace(1) nocapture readonly, ptr addrspace(2) nocapture readonly, <2 x float>, i1, <2 x i32>, i1, float, float, i32) local_unnamed_addr #9

; Function Attrs: mustprogress nofree nounwind willreturn memory(inaccessiblemem: read)
declare ptr addrspace(2) @air.get_read_sampler() local_unnamed_addr #10

; Function Attrs: mustprogress nofree nounwind willreturn memory(argmem: read)
declare { <4 x float>, i8 } @air.read_texture_2d.v4f32(ptr addrspace(1) nocapture readonly, ptr addrspace(2), <2 x i32>, <2 x i32>, i32, i32) local_unnamed_addr #11

; Function Attrs: nocallback nofree nosync nounwind willreturn memory(argmem: readwrite)
declare void @llvm.lifetime.start.p0(i64 immarg, ptr nocapture) #12

; Function Attrs: nocallback nofree nosync nounwind willreturn memory(argmem: readwrite)
declare void @llvm.lifetime.end.p0(i64 immarg, ptr nocapture) #12

attributes #0 = { mustprogress nofree noinline nosync nounwind willreturn memory(argmem: read) "approx-func-fp-math"="true" "frame-pointer"="all" "min-legal-vector-width"="0" "no-builtins" "no-infs-fp-math"="true" "no-nans-fp-math"="true" "no-signed-zeros-fp-math"="true" "no-trapping-math"="true" "stack-protector-buffer-size"="8" "unsafe-fp-math"="true" }
attributes #1 = { mustprogress nofree nosync nounwind willreturn memory(none) }
attributes #2 = { convergent mustprogress nofree nosync nounwind willreturn memory(argmem: write) "approx-func-fp-math"="true" "frame-pointer"="all" "min-legal-vector-width"="0" "no-builtins" "no-infs-fp-math"="true" "no-nans-fp-math"="true" "no-signed-zeros-fp-math"="true" "no-trapping-math"="true" "stack-protector-buffer-size"="8" "unsafe-fp-math"="true" }
attributes #3 = { mustprogress nofree norecurse nosync nounwind willreturn memory(argmem: readwrite) "approx-func-fp-math"="true" "frame-pointer"="all" "min-legal-vector-width"="0" "no-builtins" "no-infs-fp-math"="true" "no-nans-fp-math"="true" "no-signed-zeros-fp-math"="true" "no-trapping-math"="true" "stack-protector-buffer-size"="8" "unsafe-fp-math"="true" }
attributes #4 = { mustprogress nounwind willreturn "approx-func-fp-math"="true" "frame-pointer"="all" "min-legal-vector-width"="0" "no-builtins" "no-infs-fp-math"="true" "no-nans-fp-math"="true" "no-signed-zeros-fp-math"="true" "no-trapping-math"="true" "stack-protector-buffer-size"="8" "unsafe-fp-math"="true" }
attributes #5 = { convergent mustprogress nofree nounwind willreturn "approx-func-fp-math"="true" "frame-pointer"="all" "min-legal-vector-width"="128" "no-builtins" "no-infs-fp-math"="true" "no-nans-fp-math"="true" "no-signed-zeros-fp-math"="true" "no-trapping-math"="true" "stack-protector-buffer-size"="8" "unsafe-fp-math"="true" }
attributes #6 = { mustprogress nofree nounwind willreturn memory(read) "approx-func-fp-math"="true" "frame-pointer"="all" "min-legal-vector-width"="128" "no-builtins" "no-infs-fp-math"="true" "no-nans-fp-math"="true" "no-signed-zeros-fp-math"="true" "no-trapping-math"="true" "stack-protector-buffer-size"="8" "unsafe-fp-math"="true" }
attributes #7 = { mustprogress nofree nounwind willreturn "approx-func-fp-math"="true" "frame-pointer"="all" "min-legal-vector-width"="128" "no-builtins" "no-infs-fp-math"="true" "no-nans-fp-math"="true" "no-signed-zeros-fp-math"="true" "no-trapping-math"="true" "stack-protector-buffer-size"="8" "unsafe-fp-math"="true" }
attributes #8 = { mustprogress nounwind willreturn }
attributes #9 = { convergent mustprogress nofree nounwind willreturn memory(argmem: read) }
attributes #10 = { mustprogress nofree nounwind willreturn memory(inaccessiblemem: read) }
attributes #11 = { mustprogress nofree nounwind willreturn memory(argmem: read) }
attributes #12 = { nocallback nofree nosync nounwind willreturn memory(argmem: readwrite) }
attributes #13 = { nounwind willreturn memory(none) }
attributes #14 = { nounwind }
attributes #15 = { nobuiltin "no-builtins" }
attributes #16 = { nounwind willreturn }
attributes #17 = { convergent nounwind willreturn memory(argmem: read) }
attributes #18 = { nounwind willreturn memory(inaccessiblemem: read) }
attributes #19 = { nounwind willreturn memory(argmem: read) }

!llvm.module.flags = !{!0, !1, !2, !3, !4, !5, !6, !7, !8}
!air.kernel = !{!9, !14, !20, !27, !34, !37}
!air.compile_options = !{!42, !43, !44}
!air.sampler_states = !{!45, !46}
!llvm.ident = !{!47}
!air.version = !{!48}
!air.language_version = !{!49}
!air.source_file_name = !{!50}

!0 = !{i32 2, !"SDK Version", [2 x i32] [i32 26, i32 2]}
!1 = !{i32 1, !"wchar_size", i32 4}
!2 = !{i32 7, !"frame-pointer", i32 2}
!3 = !{i32 7, !"air.max_device_buffers", i32 31}
!4 = !{i32 7, !"air.max_constant_buffers", i32 31}
!5 = !{i32 7, !"air.max_threadgroup_buffers", i32 31}
!6 = !{i32 7, !"air.max_textures", i32 128}
!7 = !{i32 7, !"air.max_read_write_textures", i32 8}
!8 = !{i32 7, !"air.max_samplers", i32 16}
!9 = !{ptr @s10_struct, !10, !11}
!10 = !{}
!11 = !{!12, !13}
!12 = !{i32 0, !"air.buffer", !"air.location_index", i32 0, i32 1, !"air.read_write", !"air.address_space", i32 1, !"air.arg_type_size", i32 4, !"air.arg_type_align_size", i32 4, !"air.arg_type_name", !"float", !"air.arg_name", !"o"}
!13 = !{i32 1, !"air.thread_position_in_grid", !"air.arg_type_name", !"uint", !"air.arg_name", !"i"}
!14 = !{ptr @s10_unaligned, !10, !15}
!15 = !{!16, !17, !18, !19}
!16 = !{i32 0, !"air.buffer", !"air.location_index", i32 0, i32 1, !"air.read", !"air.address_space", i32 1, !"air.arg_type_size", i32 1, !"air.arg_type_align_size", i32 1, !"air.arg_type_name", !"uchar", !"air.arg_name", !"b"}
!17 = !{i32 1, !"air.buffer", !"air.location_index", i32 1, i32 1, !"air.read", !"air.address_space", i32 1, !"air.arg_type_size", i32 12, !"air.arg_type_align_size", i32 4, !"air.arg_type_name", !"packed_float3", !"air.arg_name", !"p"}
!18 = !{i32 2, !"air.buffer", !"air.location_index", i32 2, i32 1, !"air.read_write", !"air.address_space", i32 1, !"air.arg_type_size", i32 4, !"air.arg_type_align_size", i32 4, !"air.arg_type_name", !"float", !"air.arg_name", !"o"}
!19 = !{i32 3, !"air.thread_position_in_grid", !"air.arg_type_name", !"uint", !"air.arg_name", !"i"}
!20 = !{ptr @s10_atomics, !10, !21}
!21 = !{!22, !24, !26}
!22 = !{i32 0, !"air.buffer", !"air.location_index", i32 0, i32 1, !"air.read_write", !"air.address_space", i32 1, !"air.struct_type_info", !23, !"air.arg_type_size", i32 4, !"air.arg_type_align_size", i32 4, !"air.arg_type_name", !"metal::_atomic", !"air.arg_name", !"a"}
!23 = !{i32 0, i32 4, i32 0, !"uint", !"__s"}
!24 = !{i32 1, !"air.buffer", !"air.location_index", i32 1, i32 1, !"air.read_write", !"air.address_space", i32 1, !"air.struct_type_info", !25, !"air.arg_type_size", i32 4, !"air.arg_type_align_size", i32 4, !"air.arg_type_name", !"metal::_atomic", !"air.arg_name", !"s"}
!25 = !{i32 0, i32 4, i32 0, !"int", !"__s"}
!26 = !{i32 2, !"air.thread_position_in_grid", !"air.arg_type_name", !"uint", !"air.arg_name", !"i"}
!27 = !{ptr @s10_samplers, !10, !28}
!28 = !{!29, !30, !31, !32, !33}
!29 = !{i32 0, !"air.texture", !"air.location_index", i32 0, i32 1, !"air.sample", !"air.arg_type_name", !"texture2d<float, sample>", !"air.arg_name", !"t"}
!30 = !{i32 1, !"air.sampler", !"air.location_index", i32 0, i32 2, !"air.arg_type_name", !"array<sampler, 2>", !"air.arg_name", !"sa"}
!31 = !{i32 2, !"air.buffer", !"air.location_index", i32 0, i32 1, !"air.read_write", !"air.address_space", i32 1, !"air.arg_type_size", i32 16, !"air.arg_type_align_size", i32 16, !"air.arg_type_name", !"float4", !"air.arg_name", !"o"}
!32 = !{i32 3, !"air.buffer", !"air.buffer_size", i32 4, !"air.location_index", i32 1, i32 1, !"air.read", !"air.address_space", i32 2, !"air.arg_type_size", i32 4, !"air.arg_type_align_size", i32 4, !"air.arg_type_name", !"uint", !"air.arg_name", !"k"}
!33 = !{i32 4, !"air.thread_position_in_grid", !"air.arg_type_name", !"uint", !"air.arg_name", !"i"}
!34 = !{ptr @s10_texfield, !10, !35}
!35 = !{!29, !36, !26}
!36 = !{i32 1, !"air.buffer", !"air.location_index", i32 0, i32 1, !"air.read_write", !"air.address_space", i32 1, !"air.arg_type_size", i32 16, !"air.arg_type_align_size", i32 16, !"air.arg_type_name", !"float4", !"air.arg_name", !"o"}
!37 = !{ptr @s10_texid, !10, !38}
!38 = !{!39, !41, !26}
!39 = !{i32 0, !"air.indirect_buffer", !"air.buffer_size", i32 8, !"air.location_index", i32 0, i32 1, !"air.read", !"air.address_space", i32 2, !"air.struct_type_info", !40, !"air.arg_type_size", i32 8, !"air.arg_type_align_size", i32 8, !"air.arg_type_name", !"S10Arg", !"air.arg_name", !"a"}
!40 = !{i32 0, i32 8, i32 0, !"texture2d<float, sample>", !"t", !"air.indirect_argument", !29}
!41 = !{i32 1, !"air.buffer", !"air.location_index", i32 1, i32 1, !"air.read_write", !"air.address_space", i32 1, !"air.arg_type_size", i32 16, !"air.arg_type_align_size", i32 16, !"air.arg_type_name", !"float4", !"air.arg_name", !"o"}
!42 = !{!"air.compile.denorms_disable"}
!43 = !{!"air.compile.fast_math_enable"}
!44 = !{!"air.compile.framebuffer_fetch_enable"}
!45 = !{!"air.sampler_state", ptr addrspace(2) @__air_sampler_state}
!46 = !{!"air.sampler_state", ptr addrspace(2) @__air_sampler_state.1}
!47 = !{!"Apple metal version 32023.864 (metalfe-32023.864)"}
!48 = !{i32 2, i32 8, i32 0}
!49 = !{!"Metal", i32 3, i32 2, i32 0}
!50 = !{!"audit3.metal"}
!51 = !{!52, !53, i64 0}
!52 = !{!"_ZTS8S10Local", !53, i64 0, !56, i64 4, !54, i64 16}
!53 = !{!"float", !54, i64 0}
!54 = !{!"omnipotent char", !55, i64 0}
!55 = !{!"Simple C++ TBAA"}
!56 = !{!"int", !54, i64 0}
!57 = !{!52, !56, i64 4}
!58 = !{!54, !54, i64 0}
!59 = !{!53, !53, i64 0}
!60 = !{!61}
!61 = distinct !{!61, !62, !"air-alias-scope-arg(0)"}
!62 = distinct !{!62, !"air-alias-scopes(s10_struct)"}
!63 = !{!64}
!64 = distinct !{!64, !65, !"air-alias-scope-arg(0)"}
!65 = distinct !{!65, !"air-alias-scopes(s10_unaligned)"}
!66 = !{!67, !68}
!67 = distinct !{!67, !65, !"air-alias-scope-arg(1)"}
!68 = distinct !{!68, !65, !"air-alias-scope-arg(2)"}
!69 = !{!67}
!70 = !{!64, !68}
!71 = !{!68}
!72 = !{!64, !67}
!73 = !{!56, !56, i64 0}
!74 = !{!75}
!75 = distinct !{!75, !76, !"air-alias-scope-arg(3)"}
!76 = distinct !{!76, !"air-alias-scopes(s10_samplers)"}
!77 = !{!78, !79, !80}
!78 = distinct !{!78, !76, !"air-alias-scope-textures"}
!79 = distinct !{!79, !76, !"air-alias-scope-samplers"}
!80 = distinct !{!80, !76, !"air-alias-scope-arg(2)"}
!81 = !{i64 0, i64 8, !82}
!82 = !{!83, !83, i64 0}
!83 = !{!"__metal_sampler_t", !54, i64 0}
!84 = !{!79}
!85 = !{!78, !80, !75}
!86 = !{!80}
!87 = !{!78, !79, !75}
!88 = !{!89, !90, i64 0}
!89 = !{!"_ZTSN5metal9texture2dIfLNS_6accessE0ELNS_16memory_coherenceE0EvEE", !90, i64 0}
!90 = !{!"__metal_texture_2d_t", !54, i64 0}
!91 = !{!92, !53, i64 8}
!92 = !{!"_ZTS6S10Tex", !89, i64 0, !53, i64 8}
!93 = !{!94}
!94 = distinct !{!94, !95, !"air-alias-scope-arg(1)"}
!95 = distinct !{!95, !"air-alias-scopes(s10_texfield)"}
!96 = !{!97}
!97 = distinct !{!97, !95, !"air-alias-scope-textures"}
!98 = !{!99}
!99 = distinct !{!99, !100, !"air-alias-scope-arg(0)"}
!100 = distinct !{!100, !"air-alias-scopes(s10_texid)"}
!101 = !{!102}
!102 = distinct !{!102, !100, !"air-alias-scope-arg(1)"}
