; ModuleID = '/var/folders/ft/c0d6vz3j5r38j9ht3zzq7sjw0000gn/T/tmp.YVqIFHh6fT'
source_filename = "nvg_icb_gather.metal"
target datalayout = "e-p:64:64:64-i1:8:8-i8:8:8-i16:16:16-i32:32:32-i64:64:64-f32:32:32-f64:64:64-v16:16:16-v24:32:32-v32:32:32-v48:64:64-v64:64:64-v96:128:128-v128:128:128-v192:256:256-v256:256:256-v512:512:512-v1024:1024:1024-n8:16:32"
target triple = "air64_v27-apple-macosx15.0.0"

%struct.Desc = type { i32, i32, i32, i32, i32, i32, i32, i32, [32 x i64], [32 x i64], [1 x %struct.Combo] }
%struct.Combo = type { i64, i32, i32 }

; Function Attrs: mustprogress nofree norecurse nosync nounwind
define void @nvg_icb_gather(ptr addrspace(1) nocapture noundef readonly "air-buffer-no-alias" %0, ptr addrspace(1) nocapture noundef writeonly "air-buffer-no-alias" %1, ptr addrspace(1) nocapture noundef writeonly "air-buffer-no-alias" %2, ptr addrspace(1) nocapture noundef readonly align 8 dereferenceable(560) "air-buffer-no-alias" %3, ptr addrspace(1) nocapture noundef writeonly "air-buffer-no-alias" %4, i32 noundef %5) local_unnamed_addr #0 {
  %7 = getelementptr inbounds %struct.Desc, ptr addrspace(1) %3, i64 0, i32 1
  %8 = load i32, ptr addrspace(1) %7, align 4, !tbaa !27, !alias.scope !32, !noalias !35
  %9 = getelementptr inbounds %struct.Desc, ptr addrspace(1) %3, i64 0, i32 2
  %10 = load i32, ptr addrspace(1) %9, align 8, !tbaa !40, !alias.scope !32, !noalias !35
  %11 = mul i32 %10, %8
  %12 = icmp ugt i32 %11, %5
  br i1 %12, label %13, label %181

13:                                               ; preds = %6
  %14 = udiv i32 %5, %8
  %15 = urem i32 %5, %8
  %16 = getelementptr inbounds %struct.Desc, ptr addrspace(1) %3, i64 0, i32 0
  %17 = load i32, ptr addrspace(1) %16, align 8, !tbaa !41, !alias.scope !32, !noalias !35
  %18 = add i32 %17, %15
  %19 = mul i32 %5, 5
  %20 = zext i32 %19 to i64
  %21 = getelementptr inbounds i32, ptr addrspace(1) %1, i64 %20
  store i32 0, ptr addrspace(1) %21, align 4, !tbaa !42, !alias.scope !43, !noalias !44
  %22 = getelementptr inbounds i32, ptr addrspace(1) %21, i64 1
  store i32 0, ptr addrspace(1) %22, align 4, !tbaa !42, !alias.scope !43, !noalias !44
  %23 = getelementptr inbounds i32, ptr addrspace(1) %21, i64 2
  store i32 0, ptr addrspace(1) %23, align 4, !tbaa !42, !alias.scope !43, !noalias !44
  %24 = getelementptr inbounds i32, ptr addrspace(1) %21, i64 3
  store i32 0, ptr addrspace(1) %24, align 4, !tbaa !42, !alias.scope !43, !noalias !44
  %25 = getelementptr inbounds i32, ptr addrspace(1) %21, i64 4
  store i32 0, ptr addrspace(1) %25, align 4, !tbaa !42, !alias.scope !43, !noalias !44
  %26 = getelementptr inbounds i8, ptr addrspace(1) %0, i64 64
  %27 = zext i32 %18 to i64
  %28 = mul nuw nsw i64 %27, 640
  %29 = getelementptr inbounds i8, ptr addrspace(1) %26, i64 %28
  %30 = getelementptr inbounds %struct.Desc, ptr addrspace(1) %3, i64 0, i32 5
  %31 = load i32, ptr addrspace(1) %30, align 4, !tbaa !45, !alias.scope !32, !noalias !35
  %32 = icmp ne i32 %31, 0
  %33 = icmp ugt i32 %8, %5
  %34 = select i1 %32, i1 %33, i1 false
  br i1 %34, label %35, label %90

35:                                               ; preds = %13
  %36 = zext i32 %15 to i64
  %37 = getelementptr inbounds %struct.Desc, ptr addrspace(1) %3, i64 0, i32 4
  %38 = load i32, ptr addrspace(1) %37, align 8, !tbaa !46, !alias.scope !32, !noalias !35
  %39 = zext i32 %38 to i64
  %40 = mul nuw i64 %39, %36
  %41 = getelementptr inbounds i8, ptr addrspace(1) %4, i64 %40
  %42 = bitcast ptr addrspace(1) %41 to ptr addrspace(1)
  %43 = add i32 %8, %15
  %44 = zext i32 %43 to i64
  %45 = mul nuw i64 %44, %39
  %46 = getelementptr inbounds i8, ptr addrspace(1) %4, i64 %45
  %47 = bitcast ptr addrspace(1) %46 to ptr addrspace(1)
  %48 = getelementptr inbounds i8, ptr addrspace(1) %29, i64 624
  %49 = bitcast ptr addrspace(1) %48 to ptr addrspace(1)
  %50 = load i32, ptr addrspace(1) %49, align 4, !tbaa !42, !alias.scope !47, !noalias !48
  %51 = getelementptr inbounds i8, ptr addrspace(1) %29, i64 628
  %52 = bitcast ptr addrspace(1) %51 to ptr addrspace(1)
  %53 = load i32, ptr addrspace(1) %52, align 4, !tbaa !42, !alias.scope !47, !noalias !48
  %54 = getelementptr inbounds i8, ptr addrspace(1) %29, i64 128
  %55 = bitcast ptr addrspace(1) %54 to ptr addrspace(1)
  %56 = getelementptr inbounds i8, ptr addrspace(1) %29, i64 376
  %57 = bitcast ptr addrspace(1) %56 to ptr addrspace(1)
  br label %58

58:                                               ; preds = %84, %35
  %59 = phi i32 [ 0, %35 ], [ %88, %84 ]
  %60 = icmp ne i32 %59, 31
  br i1 %60, label %61, label %68

61:                                               ; preds = %58
  %62 = shl nuw nsw i32 1, %59
  %63 = and i32 %62, %50
  %64 = icmp eq i32 %63, 0
  br i1 %64, label %68, label %65

65:                                               ; preds = %61
  %66 = zext i32 %59 to i64
  %67 = getelementptr inbounds i64, ptr addrspace(1) %55, i64 %66
  br label %71

68:                                               ; preds = %61, %58
  %69 = zext i32 %59 to i64
  %70 = getelementptr inbounds %struct.Desc, ptr addrspace(1) %3, i64 0, i32 8, i64 %69
  br label %71

71:                                               ; preds = %68, %65
  %72 = phi i64 [ %69, %68 ], [ %66, %65 ]
  %73 = phi ptr addrspace(1) [ %70, %68 ], [ %67, %65 ]
  %74 = load i64, ptr addrspace(1) %73, align 8, !tbaa !49, !alias.scope !51, !noalias !52
  %75 = getelementptr inbounds i64, ptr addrspace(1) %42, i64 %72
  store i64 %74, ptr addrspace(1) %75, align 8, !tbaa !49, !alias.scope !53, !noalias !54
  br i1 %60, label %76, label %82

76:                                               ; preds = %71
  %77 = shl nuw nsw i32 1, %59
  %78 = and i32 %77, %53
  %79 = icmp eq i32 %78, 0
  br i1 %79, label %82, label %80

80:                                               ; preds = %76
  %81 = getelementptr inbounds i64, ptr addrspace(1) %57, i64 %72
  br label %84

82:                                               ; preds = %76, %71
  %83 = getelementptr inbounds %struct.Desc, ptr addrspace(1) %3, i64 0, i32 9, i64 %72
  br label %84

84:                                               ; preds = %82, %80
  %85 = phi ptr addrspace(1) [ %81, %80 ], [ %83, %82 ]
  %86 = load i64, ptr addrspace(1) %85, align 8, !tbaa !49, !alias.scope !51, !noalias !52
  %87 = getelementptr inbounds i64, ptr addrspace(1) %47, i64 %72
  store i64 %86, ptr addrspace(1) %87, align 8, !tbaa !49, !alias.scope !53, !noalias !54
  %88 = add nuw nsw i32 %59, 1
  %89 = icmp eq i32 %88, 32
  br i1 %89, label %90, label %58, !llvm.loop !55

90:                                               ; preds = %84, %13
  %91 = bitcast ptr addrspace(1) %29 to ptr addrspace(1)
  %92 = load i32, ptr addrspace(1) %91, align 4, !tbaa !42, !alias.scope !47, !noalias !48
  %93 = and i32 %92, 1
  %94 = icmp eq i32 %93, 0
  br i1 %94, label %181, label %95

95:                                               ; preds = %90
  %96 = getelementptr inbounds i8, ptr addrspace(1) %29, i64 32
  %97 = bitcast ptr addrspace(1) %96 to ptr addrspace(1)
  %98 = load i64, ptr addrspace(1) %97, align 8, !tbaa !49, !alias.scope !47, !noalias !48
  %99 = zext i32 %14 to i64
  %100 = getelementptr inbounds %struct.Desc, ptr addrspace(1) %3, i64 0, i32 10, i64 %99, i32 0
  %101 = load i64, ptr addrspace(1) %100, align 8, !tbaa !57, !alias.scope !32, !noalias !35
  %102 = icmp eq i64 %98, %101
  br i1 %102, label %103, label %181

103:                                              ; preds = %95
  %104 = getelementptr inbounds i8, ptr addrspace(1) %29, i64 4
  %105 = bitcast ptr addrspace(1) %104 to ptr addrspace(1)
  %106 = load i32, ptr addrspace(1) %105, align 4, !tbaa !42, !alias.scope !47, !noalias !48
  %107 = getelementptr inbounds %struct.Desc, ptr addrspace(1) %3, i64 0, i32 10, i64 %99, i32 1
  %108 = load i32, ptr addrspace(1) %107, align 8, !tbaa !59, !alias.scope !32, !noalias !35
  %109 = icmp eq i32 %106, %108
  br i1 %109, label %110, label %181

110:                                              ; preds = %103
  %111 = and i32 %92, 2
  %112 = lshr exact i32 %111, 1
  %113 = getelementptr inbounds %struct.Desc, ptr addrspace(1) %3, i64 0, i32 10, i64 %99, i32 2
  %114 = load i32, ptr addrspace(1) %113, align 4, !tbaa !60, !alias.scope !32, !noalias !35
  %115 = icmp ne i32 %114, 0
  %116 = zext i1 %115 to i32
  %117 = icmp eq i32 %112, %116
  br i1 %117, label %118, label %181

118:                                              ; preds = %110
  %119 = icmp eq i32 %111, 0
  %120 = getelementptr inbounds i8, ptr addrspace(1) %29, i64 8
  %121 = bitcast ptr addrspace(1) %120 to ptr addrspace(1)
  %122 = load i32, ptr addrspace(1) %121, align 4, !tbaa !42
  br i1 %119, label %123, label %133

123:                                              ; preds = %118
  store i32 %122, ptr addrspace(1) %21, align 4, !tbaa !42, !alias.scope !43, !noalias !44
  %124 = getelementptr inbounds i8, ptr addrspace(1) %120, i64 4
  %125 = bitcast ptr addrspace(1) %124 to ptr addrspace(1)
  %126 = load i32, ptr addrspace(1) %125, align 4, !tbaa !42, !alias.scope !47, !noalias !48
  store i32 %126, ptr addrspace(1) %22, align 4, !tbaa !42, !alias.scope !43, !noalias !44
  %127 = getelementptr inbounds i8, ptr addrspace(1) %120, i64 8
  %128 = bitcast ptr addrspace(1) %127 to ptr addrspace(1)
  %129 = load i32, ptr addrspace(1) %128, align 4, !tbaa !42, !alias.scope !47, !noalias !48
  store i32 %129, ptr addrspace(1) %23, align 4, !tbaa !42, !alias.scope !43, !noalias !44
  %130 = getelementptr inbounds i8, ptr addrspace(1) %120, i64 12
  %131 = bitcast ptr addrspace(1) %130 to ptr addrspace(1)
  %132 = load i32, ptr addrspace(1) %131, align 4, !tbaa !42, !alias.scope !47, !noalias !48
  store i32 %132, ptr addrspace(1) %24, align 4, !tbaa !42, !alias.scope !43, !noalias !44
  br label %181

133:                                              ; preds = %118
  %134 = getelementptr inbounds %struct.Desc, ptr addrspace(1) %3, i64 0, i32 3
  %135 = load i32, ptr addrspace(1) %134, align 4, !tbaa !61, !alias.scope !32, !noalias !35
  %136 = icmp ugt i32 %122, %135
  br i1 %136, label %181, label %137

137:                                              ; preds = %133
  %138 = getelementptr inbounds i8, ptr addrspace(1) %29, i64 40
  %139 = bitcast ptr addrspace(1) %138 to ptr addrspace(1)
  %140 = load i64, ptr addrspace(1) %139, align 8, !tbaa !49, !alias.scope !47, !noalias !48
  %141 = zext i32 %15 to i64
  %142 = zext i32 %135 to i64
  %143 = mul nuw i64 %142, %141
  %144 = getelementptr inbounds i32, ptr addrspace(1) %2, i64 %143
  %145 = and i32 %92, 4
  %146 = icmp eq i32 %145, 0
  br i1 %146, label %158, label %147

147:                                              ; preds = %137
  %148 = inttoptr i64 %140 to ptr addrspace(1)
  %149 = icmp eq i32 %122, 0
  br i1 %149, label %170, label %150

150:                                              ; preds = %150, %147
  %151 = phi i32 [ %156, %150 ], [ 0, %147 ]
  %152 = zext i32 %151 to i64
  %153 = getelementptr inbounds i32, ptr addrspace(1) %148, i64 %152
  %154 = load i32, ptr addrspace(1) %153, align 4, !tbaa !42
  %155 = getelementptr inbounds i32, ptr addrspace(1) %144, i64 %152
  store i32 %154, ptr addrspace(1) %155, align 4, !tbaa !42, !alias.scope !62, !noalias !63
  %156 = add nuw i32 %151, 1
  %157 = icmp eq i32 %156, %122
  br i1 %157, label %170, label %150, !llvm.loop !64

158:                                              ; preds = %137
  %159 = inttoptr i64 %140 to ptr addrspace(1)
  %160 = icmp eq i32 %122, 0
  br i1 %160, label %170, label %161

161:                                              ; preds = %161, %158
  %162 = phi i32 [ %168, %161 ], [ 0, %158 ]
  %163 = zext i32 %162 to i64
  %164 = getelementptr inbounds i16, ptr addrspace(1) %159, i64 %163
  %165 = load i16, ptr addrspace(1) %164, align 2, !tbaa !65
  %166 = zext i16 %165 to i32
  %167 = getelementptr inbounds i32, ptr addrspace(1) %144, i64 %163
  store i32 %166, ptr addrspace(1) %167, align 4, !tbaa !42, !alias.scope !62, !noalias !63
  %168 = add nuw i32 %162, 1
  %169 = icmp eq i32 %168, %122
  br i1 %169, label %170, label %161, !llvm.loop !67

170:                                              ; preds = %161, %158, %150, %147
  store i32 %122, ptr addrspace(1) %21, align 4, !tbaa !42, !alias.scope !43, !noalias !44
  %171 = getelementptr inbounds i8, ptr addrspace(1) %120, i64 4
  %172 = bitcast ptr addrspace(1) %171 to ptr addrspace(1)
  %173 = load i32, ptr addrspace(1) %172, align 4, !tbaa !42, !alias.scope !47, !noalias !48
  store i32 %173, ptr addrspace(1) %22, align 4, !tbaa !42, !alias.scope !43, !noalias !44
  %174 = mul i32 %135, %15
  store i32 %174, ptr addrspace(1) %23, align 4, !tbaa !42, !alias.scope !43, !noalias !44
  %175 = getelementptr inbounds i8, ptr addrspace(1) %120, i64 12
  %176 = bitcast ptr addrspace(1) %175 to ptr addrspace(1)
  %177 = load i32, ptr addrspace(1) %176, align 4, !tbaa !42, !alias.scope !47, !noalias !48
  store i32 %177, ptr addrspace(1) %24, align 4, !tbaa !42, !alias.scope !43, !noalias !44
  %178 = getelementptr inbounds i8, ptr addrspace(1) %120, i64 16
  %179 = bitcast ptr addrspace(1) %178 to ptr addrspace(1)
  %180 = load i32, ptr addrspace(1) %179, align 4, !tbaa !42, !alias.scope !47, !noalias !48
  store i32 %180, ptr addrspace(1) %25, align 4, !tbaa !42, !alias.scope !43, !noalias !44
  br label %181

181:                                              ; preds = %170, %133, %123, %110, %103, %95, %90, %6
  ret void
}

attributes #0 = { mustprogress nofree norecurse nosync nounwind "approx-func-fp-math"="true" "frame-pointer"="all" "min-legal-vector-width"="0" "no-builtins" "no-infs-fp-math"="true" "no-nans-fp-math"="true" "no-signed-zeros-fp-math"="true" "no-trapping-math"="true" "stack-protector-buffer-size"="8" "unsafe-fp-math"="true" }

!llvm.module.flags = !{!0, !1, !2, !3, !4, !5, !6, !7, !8}
!air.kernel = !{!9}
!air.compile_options = !{!20, !21, !22}
!llvm.ident = !{!23}
!air.version = !{!24}
!air.language_version = !{!25}
!air.source_file_name = !{!26}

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
!11 = !{!12, !13, !14, !15, !18, !19}
!12 = !{i32 0, !"air.buffer", !"air.location_index", i32 0, i32 1, !"air.read", !"air.address_space", i32 1, !"air.arg_type_size", i32 1, !"air.arg_type_align_size", i32 1, !"air.arg_type_name", !"uchar", !"air.arg_name", !"icb"}
!13 = !{i32 1, !"air.buffer", !"air.location_index", i32 1, i32 1, !"air.read_write", !"air.address_space", i32 1, !"air.arg_type_size", i32 4, !"air.arg_type_align_size", i32 4, !"air.arg_type_name", !"uint", !"air.arg_name", !"out"}
!14 = !{i32 2, !"air.buffer", !"air.location_index", i32 2, i32 1, !"air.read_write", !"air.address_space", i32 1, !"air.arg_type_size", i32 4, !"air.arg_type_align_size", i32 4, !"air.arg_type_name", !"uint", !"air.arg_name", !"idx"}
!15 = !{i32 3, !"air.buffer", !"air.buffer_size", i32 560, !"air.location_index", i32 3, i32 1, !"air.read", !"air.address_space", i32 1, !"air.struct_type_info", !16, !"air.arg_type_size", i32 560, !"air.arg_type_align_size", i32 8, !"air.arg_type_name", !"Desc", !"air.arg_name", !"d"}
!16 = !{i32 0, i32 4, i32 0, !"uint", !"first", i32 4, i32 4, i32 0, !"uint", !"n", i32 8, i32 4, i32 0, !"uint", !"ncomb", i32 12, i32 4, i32 0, !"uint", !"cap", i32 16, i32 4, i32 0, !"uint", !"tstride", i32 20, i32 4, i32 0, !"uint", !"pertables", i32 24, i32 4, i32 0, !"uint", !"pad0", i32 28, i32 4, i32 0, !"uint", !"pad1", i32 32, i32 8, i32 32, !"ulong", !"vtab", i32 288, i32 8, i32 32, !"ulong", !"ftab", !"air.struct_type_info", !17, i32 544, i32 16, i32 1, !"Combo", !"c"}
!17 = !{i32 0, i32 8, i32 0, !"ulong", !"pso", i32 8, i32 4, i32 0, !"uint", !"prim", i32 12, i32 4, i32 0, !"uint", !"indexed"}
!18 = !{i32 4, !"air.buffer", !"air.location_index", i32 4, i32 1, !"air.read_write", !"air.address_space", i32 1, !"air.arg_type_size", i32 1, !"air.arg_type_align_size", i32 1, !"air.arg_type_name", !"uchar", !"air.arg_name", !"tables"}
!19 = !{i32 5, !"air.thread_position_in_grid", !"air.arg_type_name", !"uint", !"air.arg_name", !"t"}
!20 = !{!"air.compile.denorms_disable"}
!21 = !{!"air.compile.fast_math_enable"}
!22 = !{!"air.compile.framebuffer_fetch_enable"}
!23 = !{!"Apple metal version 32023.864 (metalfe-32023.864)"}
!24 = !{i32 2, i32 7, i32 0}
!25 = !{!"Metal", i32 3, i32 1, i32 0}
!26 = !{!"/Users/ike/xnu-nvg-work/wt-metal13/metal/shader/builtin/nvg_icb_gather.metal"}
!27 = !{!28, !29, i64 4}
!28 = !{!"_ZTS4Desc", !29, i64 0, !29, i64 4, !29, i64 8, !29, i64 12, !29, i64 16, !29, i64 20, !29, i64 24, !29, i64 28, !30, i64 32, !30, i64 288, !30, i64 544}
!29 = !{!"int", !30, i64 0}
!30 = !{!"omnipotent char", !31, i64 0}
!31 = !{!"Simple C++ TBAA"}
!32 = !{!33}
!33 = distinct !{!33, !34, !"air-alias-scope-arg(3)"}
!34 = distinct !{!34, !"air-alias-scopes(nvg_icb_gather)"}
!35 = !{!36, !37, !38, !39}
!36 = distinct !{!36, !34, !"air-alias-scope-arg(0)"}
!37 = distinct !{!37, !34, !"air-alias-scope-arg(1)"}
!38 = distinct !{!38, !34, !"air-alias-scope-arg(2)"}
!39 = distinct !{!39, !34, !"air-alias-scope-arg(4)"}
!40 = !{!28, !29, i64 8}
!41 = !{!28, !29, i64 0}
!42 = !{!29, !29, i64 0}
!43 = !{!37}
!44 = !{!36, !38, !33, !39}
!45 = !{!28, !29, i64 20}
!46 = !{!28, !29, i64 16}
!47 = !{!36}
!48 = !{!37, !38, !33, !39}
!49 = !{!50, !50, i64 0}
!50 = !{!"long", !30, i64 0}
!51 = !{!36, !33}
!52 = !{!37, !38, !39}
!53 = !{!39}
!54 = !{!36, !37, !38, !33}
!55 = distinct !{!55, !56}
!56 = !{!"llvm.loop.mustprogress"}
!57 = !{!58, !50, i64 0}
!58 = !{!"_ZTS5Combo", !50, i64 0, !29, i64 8, !29, i64 12}
!59 = !{!58, !29, i64 8}
!60 = !{!58, !29, i64 12}
!61 = !{!28, !29, i64 12}
!62 = !{!38}
!63 = !{!36, !37, !33, !39}
!64 = distinct !{!64, !56}
!65 = !{!66, !66, i64 0}
!66 = !{!"short", !30, i64 0}
!67 = distinct !{!67, !56}
