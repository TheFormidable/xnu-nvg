; ModuleID = '/var/folders/ft/c0d6vz3j5r38j9ht3zzq7sjw0000gn/T/tmp.JAIxTabAfu'
source_filename = "nvg_icb_gather.metal"
target datalayout = "e-p:64:64:64-i1:8:8-i8:8:8-i16:16:16-i32:32:32-i64:64:64-f32:32:32-f64:64:64-v16:16:16-v24:32:32-v32:32:32-v48:64:64-v64:64:64-v96:128:128-v128:128:128-v192:256:256-v256:256:256-v512:512:512-v1024:1024:1024-n8:16:32"
target triple = "air64_v27-apple-macosx15.0.0"

%struct.Desc = type { i32, i32, i32, i32, [1 x %struct.Combo] }
%struct.Combo = type { i64, i32, i32 }

; Function Attrs: mustprogress nofree norecurse nosync nounwind
define void @nvg_icb_gather(ptr addrspace(1) nocapture noundef readonly "air-buffer-no-alias" %0, ptr addrspace(1) nocapture noundef writeonly "air-buffer-no-alias" %1, ptr addrspace(1) nocapture noundef writeonly "air-buffer-no-alias" %2, ptr addrspace(1) nocapture noundef readonly align 8 dereferenceable(32) "air-buffer-no-alias" %3, i32 noundef %4) local_unnamed_addr #0 {
  %6 = getelementptr inbounds %struct.Desc, ptr addrspace(1) %3, i64 0, i32 1
  %7 = load i32, ptr addrspace(1) %6, align 4, !tbaa !26, !alias.scope !31, !noalias !34
  %8 = getelementptr inbounds %struct.Desc, ptr addrspace(1) %3, i64 0, i32 2
  %9 = load i32, ptr addrspace(1) %8, align 8, !tbaa !38, !alias.scope !31, !noalias !34
  %10 = mul i32 %9, %7
  %11 = icmp ugt i32 %10, %4
  br i1 %11, label %12, label %119

12:                                               ; preds = %5
  %13 = urem i32 %4, %7
  %14 = getelementptr inbounds %struct.Desc, ptr addrspace(1) %3, i64 0, i32 0
  %15 = load i32, ptr addrspace(1) %14, align 8, !tbaa !39, !alias.scope !31, !noalias !34
  %16 = add i32 %15, %13
  %17 = mul i32 %4, 5
  %18 = zext i32 %17 to i64
  %19 = getelementptr inbounds i32, ptr addrspace(1) %1, i64 %18
  store i32 0, ptr addrspace(1) %19, align 4, !tbaa !40, !alias.scope !41, !noalias !42
  %20 = getelementptr inbounds i32, ptr addrspace(1) %19, i64 1
  store i32 0, ptr addrspace(1) %20, align 4, !tbaa !40, !alias.scope !41, !noalias !42
  %21 = getelementptr inbounds i32, ptr addrspace(1) %19, i64 2
  store i32 0, ptr addrspace(1) %21, align 4, !tbaa !40, !alias.scope !41, !noalias !42
  %22 = getelementptr inbounds i32, ptr addrspace(1) %19, i64 3
  store i32 0, ptr addrspace(1) %22, align 4, !tbaa !40, !alias.scope !41, !noalias !42
  %23 = getelementptr inbounds i32, ptr addrspace(1) %19, i64 4
  store i32 0, ptr addrspace(1) %23, align 4, !tbaa !40, !alias.scope !41, !noalias !42
  %24 = getelementptr inbounds i8, ptr addrspace(1) %0, i64 64
  %25 = zext i32 %16 to i64
  %26 = mul nuw nsw i64 %25, 640
  %27 = getelementptr inbounds i8, ptr addrspace(1) %24, i64 %26
  %28 = bitcast ptr addrspace(1) %27 to ptr addrspace(1)
  %29 = load i32, ptr addrspace(1) %28, align 4, !tbaa !40, !alias.scope !43, !noalias !44
  %30 = and i32 %29, 1
  %31 = icmp eq i32 %30, 0
  br i1 %31, label %119, label %32

32:                                               ; preds = %12
  %33 = udiv i32 %4, %7
  %34 = getelementptr inbounds i8, ptr addrspace(1) %27, i64 32
  %35 = bitcast ptr addrspace(1) %34 to ptr addrspace(1)
  %36 = load i64, ptr addrspace(1) %35, align 8, !tbaa !45, !alias.scope !43, !noalias !44
  %37 = zext i32 %33 to i64
  %38 = getelementptr inbounds %struct.Desc, ptr addrspace(1) %3, i64 0, i32 4, i64 %37, i32 0
  %39 = load i64, ptr addrspace(1) %38, align 8, !tbaa !47, !alias.scope !31, !noalias !34
  %40 = icmp eq i64 %36, %39
  br i1 %40, label %41, label %119

41:                                               ; preds = %32
  %42 = getelementptr inbounds i8, ptr addrspace(1) %27, i64 4
  %43 = bitcast ptr addrspace(1) %42 to ptr addrspace(1)
  %44 = load i32, ptr addrspace(1) %43, align 4, !tbaa !40, !alias.scope !43, !noalias !44
  %45 = getelementptr inbounds %struct.Desc, ptr addrspace(1) %3, i64 0, i32 4, i64 %37, i32 1
  %46 = load i32, ptr addrspace(1) %45, align 8, !tbaa !49, !alias.scope !31, !noalias !34
  %47 = icmp eq i32 %44, %46
  br i1 %47, label %48, label %119

48:                                               ; preds = %41
  %49 = and i32 %29, 2
  %50 = lshr exact i32 %49, 1
  %51 = getelementptr inbounds %struct.Desc, ptr addrspace(1) %3, i64 0, i32 4, i64 %37, i32 2
  %52 = load i32, ptr addrspace(1) %51, align 4, !tbaa !50, !alias.scope !31, !noalias !34
  %53 = icmp ne i32 %52, 0
  %54 = zext i1 %53 to i32
  %55 = icmp eq i32 %50, %54
  br i1 %55, label %56, label %119

56:                                               ; preds = %48
  %57 = icmp eq i32 %49, 0
  %58 = getelementptr inbounds i8, ptr addrspace(1) %27, i64 8
  %59 = bitcast ptr addrspace(1) %58 to ptr addrspace(1)
  %60 = load i32, ptr addrspace(1) %59, align 4, !tbaa !40
  br i1 %57, label %61, label %71

61:                                               ; preds = %56
  store i32 %60, ptr addrspace(1) %19, align 4, !tbaa !40, !alias.scope !41, !noalias !42
  %62 = getelementptr inbounds i8, ptr addrspace(1) %58, i64 4
  %63 = bitcast ptr addrspace(1) %62 to ptr addrspace(1)
  %64 = load i32, ptr addrspace(1) %63, align 4, !tbaa !40, !alias.scope !43, !noalias !44
  store i32 %64, ptr addrspace(1) %20, align 4, !tbaa !40, !alias.scope !41, !noalias !42
  %65 = getelementptr inbounds i8, ptr addrspace(1) %58, i64 8
  %66 = bitcast ptr addrspace(1) %65 to ptr addrspace(1)
  %67 = load i32, ptr addrspace(1) %66, align 4, !tbaa !40, !alias.scope !43, !noalias !44
  store i32 %67, ptr addrspace(1) %21, align 4, !tbaa !40, !alias.scope !41, !noalias !42
  %68 = getelementptr inbounds i8, ptr addrspace(1) %58, i64 12
  %69 = bitcast ptr addrspace(1) %68 to ptr addrspace(1)
  %70 = load i32, ptr addrspace(1) %69, align 4, !tbaa !40, !alias.scope !43, !noalias !44
  store i32 %70, ptr addrspace(1) %22, align 4, !tbaa !40, !alias.scope !41, !noalias !42
  br label %119

71:                                               ; preds = %56
  %72 = getelementptr inbounds %struct.Desc, ptr addrspace(1) %3, i64 0, i32 3
  %73 = load i32, ptr addrspace(1) %72, align 4, !tbaa !51, !alias.scope !31, !noalias !34
  %74 = icmp ugt i32 %60, %73
  br i1 %74, label %119, label %75

75:                                               ; preds = %71
  %76 = getelementptr inbounds i8, ptr addrspace(1) %27, i64 40
  %77 = bitcast ptr addrspace(1) %76 to ptr addrspace(1)
  %78 = load i64, ptr addrspace(1) %77, align 8, !tbaa !45, !alias.scope !43, !noalias !44
  %79 = zext i32 %13 to i64
  %80 = zext i32 %73 to i64
  %81 = mul nuw i64 %80, %79
  %82 = getelementptr inbounds i32, ptr addrspace(1) %2, i64 %81
  %83 = and i32 %29, 4
  %84 = icmp eq i32 %83, 0
  br i1 %84, label %96, label %85

85:                                               ; preds = %75
  %86 = inttoptr i64 %78 to ptr addrspace(1)
  %87 = icmp eq i32 %60, 0
  br i1 %87, label %108, label %88

88:                                               ; preds = %88, %85
  %89 = phi i32 [ %94, %88 ], [ 0, %85 ]
  %90 = zext i32 %89 to i64
  %91 = getelementptr inbounds i32, ptr addrspace(1) %86, i64 %90
  %92 = load i32, ptr addrspace(1) %91, align 4, !tbaa !40
  %93 = getelementptr inbounds i32, ptr addrspace(1) %82, i64 %90
  store i32 %92, ptr addrspace(1) %93, align 4, !tbaa !40, !alias.scope !52, !noalias !53
  %94 = add nuw i32 %89, 1
  %95 = icmp eq i32 %94, %60
  br i1 %95, label %108, label %88, !llvm.loop !54

96:                                               ; preds = %75
  %97 = inttoptr i64 %78 to ptr addrspace(1)
  %98 = icmp eq i32 %60, 0
  br i1 %98, label %108, label %99

99:                                               ; preds = %99, %96
  %100 = phi i32 [ %106, %99 ], [ 0, %96 ]
  %101 = zext i32 %100 to i64
  %102 = getelementptr inbounds i16, ptr addrspace(1) %97, i64 %101
  %103 = load i16, ptr addrspace(1) %102, align 2, !tbaa !56
  %104 = zext i16 %103 to i32
  %105 = getelementptr inbounds i32, ptr addrspace(1) %82, i64 %101
  store i32 %104, ptr addrspace(1) %105, align 4, !tbaa !40, !alias.scope !52, !noalias !53
  %106 = add nuw i32 %100, 1
  %107 = icmp eq i32 %106, %60
  br i1 %107, label %108, label %99, !llvm.loop !58

108:                                              ; preds = %99, %96, %88, %85
  store i32 %60, ptr addrspace(1) %19, align 4, !tbaa !40, !alias.scope !41, !noalias !42
  %109 = getelementptr inbounds i8, ptr addrspace(1) %58, i64 4
  %110 = bitcast ptr addrspace(1) %109 to ptr addrspace(1)
  %111 = load i32, ptr addrspace(1) %110, align 4, !tbaa !40, !alias.scope !43, !noalias !44
  store i32 %111, ptr addrspace(1) %20, align 4, !tbaa !40, !alias.scope !41, !noalias !42
  %112 = mul i32 %73, %13
  store i32 %112, ptr addrspace(1) %21, align 4, !tbaa !40, !alias.scope !41, !noalias !42
  %113 = getelementptr inbounds i8, ptr addrspace(1) %58, i64 12
  %114 = bitcast ptr addrspace(1) %113 to ptr addrspace(1)
  %115 = load i32, ptr addrspace(1) %114, align 4, !tbaa !40, !alias.scope !43, !noalias !44
  store i32 %115, ptr addrspace(1) %22, align 4, !tbaa !40, !alias.scope !41, !noalias !42
  %116 = getelementptr inbounds i8, ptr addrspace(1) %58, i64 16
  %117 = bitcast ptr addrspace(1) %116 to ptr addrspace(1)
  %118 = load i32, ptr addrspace(1) %117, align 4, !tbaa !40, !alias.scope !43, !noalias !44
  store i32 %118, ptr addrspace(1) %23, align 4, !tbaa !40, !alias.scope !41, !noalias !42
  br label %119

119:                                              ; preds = %108, %71, %61, %48, %41, %32, %12, %5
  ret void
}

attributes #0 = { mustprogress nofree norecurse nosync nounwind "approx-func-fp-math"="true" "frame-pointer"="all" "min-legal-vector-width"="0" "no-builtins" "no-infs-fp-math"="true" "no-nans-fp-math"="true" "no-signed-zeros-fp-math"="true" "no-trapping-math"="true" "stack-protector-buffer-size"="8" "unsafe-fp-math"="true" }

!llvm.module.flags = !{!0, !1, !2, !3, !4, !5, !6, !7, !8}
!air.kernel = !{!9}
!air.compile_options = !{!19, !20, !21}
!llvm.ident = !{!22}
!air.version = !{!23}
!air.language_version = !{!24}
!air.source_file_name = !{!25}

!0 = !{i32 2, !"SDK Version", [2 x i32] [i32 26, i32 2]}
!1 = !{i32 1, !"wchar_size", i32 4}
!2 = !{i32 7, !"frame-pointer", i32 2}
!3 = !{i32 7, !"air.max_device_buffers", i32 31}
!4 = !{i32 7, !"air.max_constant_buffers", i32 31}
!5 = !{i32 7, !"air.max_threadgroup_buffers", i32 31}
!6 = !{i32 7, !"air.max_textures", i32 128}
!7 = !{i32 7, !"air.max_read_write_textures", i32 8}
!8 = !{i32 7, !"air.max_samplers", i32 16}
!9 = !{ptr @nvg_icb_gather, !10, !11}
!10 = !{}
!11 = !{!12, !13, !14, !15, !18}
!12 = !{i32 0, !"air.buffer", !"air.location_index", i32 0, i32 1, !"air.read", !"air.address_space", i32 1, !"air.arg_type_size", i32 1, !"air.arg_type_align_size", i32 1, !"air.arg_type_name", !"uchar", !"air.arg_name", !"icb"}
!13 = !{i32 1, !"air.buffer", !"air.location_index", i32 1, i32 1, !"air.read_write", !"air.address_space", i32 1, !"air.arg_type_size", i32 4, !"air.arg_type_align_size", i32 4, !"air.arg_type_name", !"uint", !"air.arg_name", !"out"}
!14 = !{i32 2, !"air.buffer", !"air.location_index", i32 2, i32 1, !"air.read_write", !"air.address_space", i32 1, !"air.arg_type_size", i32 4, !"air.arg_type_align_size", i32 4, !"air.arg_type_name", !"uint", !"air.arg_name", !"idx"}
!15 = !{i32 3, !"air.buffer", !"air.buffer_size", i32 32, !"air.location_index", i32 3, i32 1, !"air.read", !"air.address_space", i32 1, !"air.struct_type_info", !16, !"air.arg_type_size", i32 32, !"air.arg_type_align_size", i32 8, !"air.arg_type_name", !"Desc", !"air.arg_name", !"d"}
!16 = !{i32 0, i32 4, i32 0, !"uint", !"first", i32 4, i32 4, i32 0, !"uint", !"n", i32 8, i32 4, i32 0, !"uint", !"ncomb", i32 12, i32 4, i32 0, !"uint", !"cap", !"air.struct_type_info", !17, i32 16, i32 16, i32 1, !"Combo", !"c"}
!17 = !{i32 0, i32 8, i32 0, !"ulong", !"pso", i32 8, i32 4, i32 0, !"uint", !"prim", i32 12, i32 4, i32 0, !"uint", !"indexed"}
!18 = !{i32 4, !"air.thread_position_in_grid", !"air.arg_type_name", !"uint", !"air.arg_name", !"t"}
!19 = !{!"air.compile.denorms_disable"}
!20 = !{!"air.compile.fast_math_enable"}
!21 = !{!"air.compile.framebuffer_fetch_enable"}
!22 = !{!"Apple metal version 32023.864 (metalfe-32023.864)"}
!23 = !{i32 2, i32 7, i32 0}
!24 = !{!"Metal", i32 3, i32 1, i32 0}
!25 = !{!"/Users/ike/xnu-nvg-work/wt-metal13/metal/shader/builtin/nvg_icb_gather.metal"}
!26 = !{!27, !28, i64 4}
!27 = !{!"_ZTS4Desc", !28, i64 0, !28, i64 4, !28, i64 8, !28, i64 12, !29, i64 16}
!28 = !{!"int", !29, i64 0}
!29 = !{!"omnipotent char", !30, i64 0}
!30 = !{!"Simple C++ TBAA"}
!31 = !{!32}
!32 = distinct !{!32, !33, !"air-alias-scope-arg(3)"}
!33 = distinct !{!33, !"air-alias-scopes(nvg_icb_gather)"}
!34 = !{!35, !36, !37}
!35 = distinct !{!35, !33, !"air-alias-scope-arg(0)"}
!36 = distinct !{!36, !33, !"air-alias-scope-arg(1)"}
!37 = distinct !{!37, !33, !"air-alias-scope-arg(2)"}
!38 = !{!27, !28, i64 8}
!39 = !{!27, !28, i64 0}
!40 = !{!28, !28, i64 0}
!41 = !{!36}
!42 = !{!35, !37, !32}
!43 = !{!35}
!44 = !{!36, !37, !32}
!45 = !{!46, !46, i64 0}
!46 = !{!"long", !29, i64 0}
!47 = !{!48, !46, i64 0}
!48 = !{!"_ZTS5Combo", !46, i64 0, !28, i64 8, !28, i64 12}
!49 = !{!48, !28, i64 8}
!50 = !{!48, !28, i64 12}
!51 = !{!27, !28, i64 12}
!52 = !{!37}
!53 = !{!35, !36, !32}
!54 = distinct !{!54, !55}
!55 = !{!"llvm.loop.mustprogress"}
!56 = !{!57, !57, i64 0}
!57 = !{!"short", !29, i64 0}
!58 = distinct !{!58, !55}
