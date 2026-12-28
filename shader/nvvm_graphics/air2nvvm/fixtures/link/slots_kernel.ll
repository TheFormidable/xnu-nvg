; test_link.sh: a null texture beside a buffer in a struct whose address a linked function keeps in a local of its own
; (from our own two .metal sources; the texture store written as Apple's kernels do it)
; ModuleID = 'k.air'
source_filename = "slots.metal"
target datalayout = "e-p:64:64:64-i1:8:8-i8:8:8-i16:16:16-i32:32:32-i64:64:64-f32:32:32-f64:64:64-v16:16:16-v24:32:32-v32:32:32-v48:64:64-v64:64:64-v96:128:128-v128:128:128-v192:256:256-v256:256:256-v512:512:512-v1024:1024:1024-n8:16:32"
target triple = "air64_v25-apple-macosx13.0.0"

%struct.Slots = type { ptr addrspace(1), %"struct.metal::texture2d" }
%"struct.metal::texture2d" = type { ptr addrspace(1) }

; Function Attrs: convergent nounwind
define void @null_texture_beside(ptr addrspace(1) "air-buffer-no-alias" %0, ptr addrspace(1) nocapture writeonly "air-buffer-no-alias" %1) local_unnamed_addr #0 {
  %v3 = alloca %struct.Slots, align 8
  %v4 = bitcast ptr %v3 to ptr
  call void @llvm.lifetime.start.p0(i64 16, ptr nonnull %v4) #4
  %v5 = tail call ptr addrspace(1) @air.get_null_texture_2d() #5
  %v6 = getelementptr inbounds %struct.Slots, ptr %v3, i64 0, i32 0
  store ptr addrspace(1) %0, ptr %v6, align 8, !tbaa !21
  %v7 = getelementptr inbounds %struct.Slots, ptr %v3, i64 0, i32 1
  store ptr addrspace(1) %v5, ptr %v7, align 8
  %v10 = call fast float @first_value(ptr nonnull align 8 dereferenceable(16) %v3) #6
  store float %v10, ptr addrspace(1) %1, align 4, !tbaa !28, !alias.scope !30, !noalias !33
  call void @llvm.lifetime.end.p0(i64 16, ptr nonnull %v4) #4
  ret void
}

; Function Attrs: convergent
declare float @first_value(ptr nonnull align 8 dereferenceable(16)) local_unnamed_addr #1

; Function Attrs: mustprogress nofree nounwind willreturn memory(inaccessiblemem: read)
declare ptr addrspace(1) @air.get_null_texture_2d() local_unnamed_addr #2

; Function Attrs: nocallback nofree nosync nounwind willreturn memory(argmem: readwrite)
declare void @llvm.lifetime.start.p0(i64 immarg, ptr nocapture) #3

; Function Attrs: nocallback nofree nosync nounwind willreturn memory(argmem: readwrite)
declare void @llvm.lifetime.end.p0(i64 immarg, ptr nocapture) #3

attributes #0 = { convergent nounwind "approx-func-fp-math"="true" "frame-pointer"="all" "min-legal-vector-width"="0" "no-builtins" "no-infs-fp-math"="true" "no-nans-fp-math"="true" "no-signed-zeros-fp-math"="true" "no-trapping-math"="true" "stack-protector-buffer-size"="8" "unsafe-fp-math"="true" }
attributes #1 = { convergent "approx-func-fp-math"="true" "frame-pointer"="all" "no-builtins" "no-infs-fp-math"="true" "no-nans-fp-math"="true" "no-signed-zeros-fp-math"="true" "no-trapping-math"="true" "stack-protector-buffer-size"="8" "unsafe-fp-math"="true" }
attributes #2 = { mustprogress nofree nounwind willreturn memory(inaccessiblemem: read) }
attributes #3 = { nocallback nofree nosync nounwind willreturn memory(argmem: readwrite) }
attributes #4 = { nounwind }
attributes #5 = { nounwind willreturn memory(inaccessiblemem: read) }
attributes #6 = { convergent nobuiltin nounwind "no-builtins" }

!llvm.module.flags = !{!0, !1, !2, !3, !4, !5, !6, !7, !8}
!air.kernel = !{!9}
!air.compile_options = !{!14, !15, !16}
!llvm.ident = !{!17}
!air.version = !{!18}
!air.language_version = !{!19}
!air.source_file_name = !{!20}

!0 = !{i32 2, !"SDK Version", [2 x i32] [i32 26, i32 2]}
!1 = !{i32 1, !"wchar_size", i32 4}
!2 = !{i32 7, !"frame-pointer", i32 2}
!3 = !{i32 7, !"air.max_device_buffers", i32 31}
!4 = !{i32 7, !"air.max_constant_buffers", i32 31}
!5 = !{i32 7, !"air.max_threadgroup_buffers", i32 31}
!6 = !{i32 7, !"air.max_textures", i32 128}
!7 = !{i32 7, !"air.max_read_write_textures", i32 8}
!8 = !{i32 7, !"air.max_samplers", i32 16}
!9 = !{ptr @null_texture_beside, !10, !11}
!10 = !{}
!11 = !{!12, !13}
!12 = !{i32 0, !"air.buffer", !"air.location_index", i32 0, i32 1, !"air.read_write", !"air.address_space", i32 1, !"air.arg_type_size", i32 4, !"air.arg_type_align_size", i32 4, !"air.arg_type_name", !"float", !"air.arg_name", !"in"}
!13 = !{i32 1, !"air.buffer", !"air.location_index", i32 1, i32 1, !"air.read_write", !"air.address_space", i32 1, !"air.arg_type_size", i32 4, !"air.arg_type_align_size", i32 4, !"air.arg_type_name", !"float", !"air.arg_name", !"out"}
!14 = !{!"air.compile.denorms_disable"}
!15 = !{!"air.compile.fast_math_enable"}
!16 = !{!"air.compile.framebuffer_fetch_enable"}
!17 = !{!"Apple metal version 32023.864 (metalfe-32023.864)"}
!18 = !{i32 2, i32 5, i32 0}
!19 = !{!"Metal", i32 3, i32 0, i32 0}
!20 = !{!"slots.metal"}
!21 = !{!22, !23, i64 0}
!22 = !{!"_ZTS5Slots", !23, i64 0, !26, i64 8}
!23 = !{!"any pointer", !24, i64 0}
!24 = !{!"omnipotent char", !25, i64 0}
!25 = !{!"Simple C++ TBAA"}
!26 = !{!"_ZTSN5metal9texture2dIfLNS_6accessE0EvEE", !27, i64 0}
!27 = !{!"__metal_texture_2d_t", !24, i64 0}
!28 = !{!29, !29, i64 0}
!29 = !{!"float", !24, i64 0}
!30 = !{!31}
!31 = distinct !{!31, !32, !"air-alias-scope-arg(1)"}
!32 = distinct !{!32, !"air-alias-scopes(null_texture_beside)"}
!33 = !{!34}
!34 = distinct !{!34, !32, !"air-alias-scope-arg(0)"}
