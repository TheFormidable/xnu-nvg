; air_rows_dbg: C-127, a function with the debug information of -gline-tables-only and of -g (DICompileUnit in
; llvm.dbg.cu, DISubprogram on the functions, !dbg locations, llvm.dbg.value / llvm.dbg.declare) [inferred: the LLVM
; debug-info forms Apple's compiler writes]. Own reproducer, apart from air_rows.ll so its llvm.dbg.cu only touches
; this entry; check with tools/check_air_rows.sh.
; air_rows: one entry per row of docs/COMPORTAMIENTOS-REFERENCIA.md (area AIR) that air2nvvm refused or got wrong,
; written by hand in the Metal toolchain's dialect (opaque pointers, as Apple's compiler 32023 writes them). Signatures
; seen in real AIR (system corpus 24H241: CoreImage's ci_stdlib / CIPortraitBlur) are marked [real]; the others follow
; the public MSL function and the AIR conventions of their family (sample_compare_depth_*, read_texture_*), marked
; [inferred]. Own reproducer; check with tools/check_air_rows.sh.
source_filename = "air_rows.metal"
target datalayout = "e-p:64:64:64-i1:8:8-i8:8:8-i16:16:16-i32:32:32-i64:64:64-f32:32:32-f64:64:64-v16:16:16-v24:32:32-v32:32:32-v48:64:64-v64:64:64-v96:128:128-v128:128:128-v192:256:256-v256:256:256-v512:512:512-v1024:1024:1024-n8:16:32"
target triple = "air64-apple-macosx15.8.0"

define void @rowDebug(ptr addrspace(1) noundef "air-buffer-no-alias" %0, i32 noundef %1) local_unnamed_addr #0 !dbg !100 {
  %i = zext i32 %1 to i64, !dbg !103
  call void @llvm.dbg.value(metadata i64 %i, metadata !104, metadata !DIExpression()), !dbg !103
  %p = getelementptr inbounds float, ptr addrspace(1) %0, i64 %i, !dbg !103
  %x = load float, ptr addrspace(1) %p, align 4, !dbg !105
  %y = tail call fastcc float @helperDbg(float %x), !dbg !105
  store float %y, ptr addrspace(1) %p, align 4, !dbg !106
  ret void, !dbg !106
}
define internal fastcc float @helperDbg(float %v) unnamed_addr #1 !dbg !107 {
  %a = alloca float, align 4
  call void @llvm.dbg.declare(metadata ptr %a, metadata !108, metadata !DIExpression()), !dbg !109
  store float %v, ptr %a, align 4, !dbg !109
  %r = load float, ptr %a, align 4, !dbg !109
  %m = fmul float %r, 2.0, !dbg !109
  ret float %m, !dbg !109
}
declare void @llvm.dbg.value(metadata, metadata, metadata)
declare void @llvm.dbg.declare(metadata, metadata, metadata)
attributes #0 = { convergent mustprogress nounwind }
attributes #1 = { noinline nounwind }
attributes #2 = { mustprogress nofree nounwind readnone willreturn }
attributes #3 = { argmemonly mustprogress nofree nounwind willreturn writeonly }
attributes #4 = { argmemonly convergent mustprogress nofree nounwind readonly willreturn }

!air.kernel = !{!1}
!llvm.dbg.cu = !{!110}
!llvm.module.flags = !{!111, !112}
!1 = !{ptr @rowDebug, !2, !3}
!2 = !{}
!3 = !{!4, !9}
!4 = !{i32 0, !"air.buffer", !"air.location_index", i32 0, i32 1, !"air.read_write", !"air.address_space", i32 1, !"air.arg_type_size", i32 4, !"air.arg_type_align_size", i32 4, !"air.arg_type_name", !"float", !"air.arg_name", !"d"}
!9 = !{i32 1, !"air.thread_position_in_grid", !"air.arg_type_name", !"uint", !"air.arg_name", !"gid"}
!110 = distinct !DICompileUnit(language: DW_LANG_C_plus_plus_14, file: !113, producer: "Apple metal", isOptimized: true, runtimeVersion: 0, emissionKind: LineTablesOnly)
!111 = !{i32 7, !"Dwarf Version", i32 4}
!112 = !{i32 2, !"Debug Info Version", i32 3}
!113 = !DIFile(filename: "k.metal", directory: "/tmp")
!114 = !DISubroutineType(types: !2)
!100 = distinct !DISubprogram(name: "rowDebug", scope: !113, file: !113, line: 3, type: !114, scopeLine: 3, flags: DIFlagPrototyped, spFlags: DISPFlagDefinition | DISPFlagOptimized, unit: !110)
!103 = !DILocation(line: 4, column: 3, scope: !100)
!104 = !DILocalVariable(name: "i", scope: !100, file: !113, line: 4, type: !115)
!115 = !DIBasicType(name: "unsigned long", size: 64, encoding: DW_ATE_unsigned)
!105 = !DILocation(line: 5, column: 3, scope: !100)
!106 = !DILocation(line: 6, column: 1, scope: !100)
!107 = distinct !DISubprogram(name: "helperDbg", scope: !113, file: !113, line: 1, type: !114, scopeLine: 1, spFlags: DISPFlagDefinition | DISPFlagOptimized | DISPFlagLocalToUnit, unit: !110)
!108 = !DILocalVariable(name: "a", scope: !107, file: !113, line: 1, type: !116)
!116 = !DIBasicType(name: "float", size: 32, encoding: DW_ATE_float)
!109 = !DILocation(line: 1, column: 40, scope: !107)
