; ModuleID = '/var/folders/ft/c0d6vz3j5r38j9ht3zzq7sjw0000gn/T/tmp.cLdI0abngF'
source_filename = "nvg_icb_gather.metal"
target datalayout = "e-p:64:64:64-i1:8:8-i8:8:8-i16:16:16-i32:32:32-i64:64:64-f32:32:32-f64:64:64-v16:16:16-v24:32:32-v32:32:32-v48:64:64-v64:64:64-v96:128:128-v128:128:128-v192:256:256-v256:256:256-v512:512:512-v1024:1024:1024-n8:16:32"
target triple = "air64_v27-apple-macosx15.0.0"

%struct.Desc = type { i32, i32, i32, i32, i32, i32, i32, i32, [32 x i64], [32 x i64], [1 x %struct.Combo] }
%struct.Combo = type { i64, i32, i32 }
%struct.CDesc = type { i32, i32, i32, i32, i32, i32, i64, [8 x i32], [32 x i64], [1 x %struct.CCombo] }
%struct.CCombo = type { i64, [3 x i32], [8 x i32], i32 }

; Function Attrs: mustprogress nofree norecurse nosync nounwind
define void @nvg_icb_gather(ptr addrspace(1) nocapture noundef readonly "air-buffer-no-alias" %0, ptr addrspace(1) nocapture noundef writeonly "air-buffer-no-alias" %1, ptr addrspace(1) nocapture noundef writeonly "air-buffer-no-alias" %2, ptr addrspace(1) nocapture noundef readonly align 8 dereferenceable(560) "air-buffer-no-alias" %3, ptr addrspace(1) nocapture noundef writeonly "air-buffer-no-alias" %4, i32 noundef %5) local_unnamed_addr #0 {
  %7 = getelementptr inbounds %struct.Desc, ptr addrspace(1) %3, i64 0, i32 1
  %8 = load i32, ptr addrspace(1) %7, align 4, !tbaa !34, !alias.scope !39, !noalias !42
  %9 = getelementptr inbounds %struct.Desc, ptr addrspace(1) %3, i64 0, i32 2
  %10 = load i32, ptr addrspace(1) %9, align 8, !tbaa !47, !alias.scope !39, !noalias !42
  %11 = mul i32 %10, %8
  %12 = icmp ugt i32 %11, %5
  br i1 %12, label %13, label %181

13:                                               ; preds = %6
  %14 = udiv i32 %5, %8
  %15 = urem i32 %5, %8
  %16 = getelementptr inbounds %struct.Desc, ptr addrspace(1) %3, i64 0, i32 0
  %17 = load i32, ptr addrspace(1) %16, align 8, !tbaa !48, !alias.scope !39, !noalias !42
  %18 = add i32 %17, %15
  %19 = mul i32 %5, 5
  %20 = zext i32 %19 to i64
  %21 = getelementptr inbounds i32, ptr addrspace(1) %1, i64 %20
  store i32 0, ptr addrspace(1) %21, align 4, !tbaa !49, !alias.scope !50, !noalias !51
  %22 = getelementptr inbounds i32, ptr addrspace(1) %21, i64 1
  store i32 0, ptr addrspace(1) %22, align 4, !tbaa !49, !alias.scope !50, !noalias !51
  %23 = getelementptr inbounds i32, ptr addrspace(1) %21, i64 2
  store i32 0, ptr addrspace(1) %23, align 4, !tbaa !49, !alias.scope !50, !noalias !51
  %24 = getelementptr inbounds i32, ptr addrspace(1) %21, i64 3
  store i32 0, ptr addrspace(1) %24, align 4, !tbaa !49, !alias.scope !50, !noalias !51
  %25 = getelementptr inbounds i32, ptr addrspace(1) %21, i64 4
  store i32 0, ptr addrspace(1) %25, align 4, !tbaa !49, !alias.scope !50, !noalias !51
  %26 = getelementptr inbounds i8, ptr addrspace(1) %0, i64 64
  %27 = zext i32 %18 to i64
  %28 = mul nuw nsw i64 %27, 640
  %29 = getelementptr inbounds i8, ptr addrspace(1) %26, i64 %28
  %30 = getelementptr inbounds %struct.Desc, ptr addrspace(1) %3, i64 0, i32 5
  %31 = load i32, ptr addrspace(1) %30, align 4, !tbaa !52, !alias.scope !39, !noalias !42
  %32 = icmp ne i32 %31, 0
  %33 = icmp ugt i32 %8, %5
  %34 = select i1 %32, i1 %33, i1 false
  br i1 %34, label %35, label %90

35:                                               ; preds = %13
  %36 = zext i32 %15 to i64
  %37 = getelementptr inbounds %struct.Desc, ptr addrspace(1) %3, i64 0, i32 4
  %38 = load i32, ptr addrspace(1) %37, align 8, !tbaa !53, !alias.scope !39, !noalias !42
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
  %50 = load i32, ptr addrspace(1) %49, align 4, !tbaa !49, !alias.scope !54, !noalias !55
  %51 = getelementptr inbounds i8, ptr addrspace(1) %29, i64 628
  %52 = bitcast ptr addrspace(1) %51 to ptr addrspace(1)
  %53 = load i32, ptr addrspace(1) %52, align 4, !tbaa !49, !alias.scope !54, !noalias !55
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
  %74 = load i64, ptr addrspace(1) %73, align 8, !tbaa !56, !alias.scope !58, !noalias !59
  %75 = getelementptr inbounds i64, ptr addrspace(1) %42, i64 %72
  store i64 %74, ptr addrspace(1) %75, align 8, !tbaa !56, !alias.scope !60, !noalias !61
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
  %86 = load i64, ptr addrspace(1) %85, align 8, !tbaa !56, !alias.scope !58, !noalias !59
  %87 = getelementptr inbounds i64, ptr addrspace(1) %47, i64 %72
  store i64 %86, ptr addrspace(1) %87, align 8, !tbaa !56, !alias.scope !60, !noalias !61
  %88 = add nuw nsw i32 %59, 1
  %89 = icmp eq i32 %88, 32
  br i1 %89, label %90, label %58, !llvm.loop !62

90:                                               ; preds = %84, %13
  %91 = bitcast ptr addrspace(1) %29 to ptr addrspace(1)
  %92 = load i32, ptr addrspace(1) %91, align 4, !tbaa !49, !alias.scope !54, !noalias !55
  %93 = and i32 %92, 1
  %94 = icmp eq i32 %93, 0
  br i1 %94, label %181, label %95

95:                                               ; preds = %90
  %96 = getelementptr inbounds i8, ptr addrspace(1) %29, i64 32
  %97 = bitcast ptr addrspace(1) %96 to ptr addrspace(1)
  %98 = load i64, ptr addrspace(1) %97, align 8, !tbaa !56, !alias.scope !54, !noalias !55
  %99 = zext i32 %14 to i64
  %100 = getelementptr inbounds %struct.Desc, ptr addrspace(1) %3, i64 0, i32 10, i64 %99, i32 0
  %101 = load i64, ptr addrspace(1) %100, align 8, !tbaa !64, !alias.scope !39, !noalias !42
  %102 = icmp eq i64 %98, %101
  br i1 %102, label %103, label %181

103:                                              ; preds = %95
  %104 = getelementptr inbounds i8, ptr addrspace(1) %29, i64 4
  %105 = bitcast ptr addrspace(1) %104 to ptr addrspace(1)
  %106 = load i32, ptr addrspace(1) %105, align 4, !tbaa !49, !alias.scope !54, !noalias !55
  %107 = getelementptr inbounds %struct.Desc, ptr addrspace(1) %3, i64 0, i32 10, i64 %99, i32 1
  %108 = load i32, ptr addrspace(1) %107, align 8, !tbaa !66, !alias.scope !39, !noalias !42
  %109 = icmp eq i32 %106, %108
  br i1 %109, label %110, label %181

110:                                              ; preds = %103
  %111 = and i32 %92, 2
  %112 = lshr exact i32 %111, 1
  %113 = getelementptr inbounds %struct.Desc, ptr addrspace(1) %3, i64 0, i32 10, i64 %99, i32 2
  %114 = load i32, ptr addrspace(1) %113, align 4, !tbaa !67, !alias.scope !39, !noalias !42
  %115 = icmp ne i32 %114, 0
  %116 = zext i1 %115 to i32
  %117 = icmp eq i32 %112, %116
  br i1 %117, label %118, label %181

118:                                              ; preds = %110
  %119 = icmp eq i32 %111, 0
  %120 = getelementptr inbounds i8, ptr addrspace(1) %29, i64 8
  %121 = bitcast ptr addrspace(1) %120 to ptr addrspace(1)
  %122 = load i32, ptr addrspace(1) %121, align 4, !tbaa !49
  br i1 %119, label %123, label %133

123:                                              ; preds = %118
  store i32 %122, ptr addrspace(1) %21, align 4, !tbaa !49, !alias.scope !50, !noalias !51
  %124 = getelementptr inbounds i8, ptr addrspace(1) %120, i64 4
  %125 = bitcast ptr addrspace(1) %124 to ptr addrspace(1)
  %126 = load i32, ptr addrspace(1) %125, align 4, !tbaa !49, !alias.scope !54, !noalias !55
  store i32 %126, ptr addrspace(1) %22, align 4, !tbaa !49, !alias.scope !50, !noalias !51
  %127 = getelementptr inbounds i8, ptr addrspace(1) %120, i64 8
  %128 = bitcast ptr addrspace(1) %127 to ptr addrspace(1)
  %129 = load i32, ptr addrspace(1) %128, align 4, !tbaa !49, !alias.scope !54, !noalias !55
  store i32 %129, ptr addrspace(1) %23, align 4, !tbaa !49, !alias.scope !50, !noalias !51
  %130 = getelementptr inbounds i8, ptr addrspace(1) %120, i64 12
  %131 = bitcast ptr addrspace(1) %130 to ptr addrspace(1)
  %132 = load i32, ptr addrspace(1) %131, align 4, !tbaa !49, !alias.scope !54, !noalias !55
  store i32 %132, ptr addrspace(1) %24, align 4, !tbaa !49, !alias.scope !50, !noalias !51
  br label %181

133:                                              ; preds = %118
  %134 = getelementptr inbounds %struct.Desc, ptr addrspace(1) %3, i64 0, i32 3
  %135 = load i32, ptr addrspace(1) %134, align 4, !tbaa !68, !alias.scope !39, !noalias !42
  %136 = icmp ugt i32 %122, %135
  br i1 %136, label %181, label %137

137:                                              ; preds = %133
  %138 = getelementptr inbounds i8, ptr addrspace(1) %29, i64 40
  %139 = bitcast ptr addrspace(1) %138 to ptr addrspace(1)
  %140 = load i64, ptr addrspace(1) %139, align 8, !tbaa !56, !alias.scope !54, !noalias !55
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
  %154 = load i32, ptr addrspace(1) %153, align 4, !tbaa !49
  %155 = getelementptr inbounds i32, ptr addrspace(1) %144, i64 %152
  store i32 %154, ptr addrspace(1) %155, align 4, !tbaa !49, !alias.scope !69, !noalias !70
  %156 = add nuw i32 %151, 1
  %157 = icmp eq i32 %156, %122
  br i1 %157, label %170, label %150, !llvm.loop !71

158:                                              ; preds = %137
  %159 = inttoptr i64 %140 to ptr addrspace(1)
  %160 = icmp eq i32 %122, 0
  br i1 %160, label %170, label %161

161:                                              ; preds = %161, %158
  %162 = phi i32 [ %168, %161 ], [ 0, %158 ]
  %163 = zext i32 %162 to i64
  %164 = getelementptr inbounds i16, ptr addrspace(1) %159, i64 %163
  %165 = load i16, ptr addrspace(1) %164, align 2, !tbaa !72
  %166 = zext i16 %165 to i32
  %167 = getelementptr inbounds i32, ptr addrspace(1) %144, i64 %163
  store i32 %166, ptr addrspace(1) %167, align 4, !tbaa !49, !alias.scope !69, !noalias !70
  %168 = add nuw i32 %162, 1
  %169 = icmp eq i32 %168, %122
  br i1 %169, label %170, label %161, !llvm.loop !74

170:                                              ; preds = %161, %158, %150, %147
  store i32 %122, ptr addrspace(1) %21, align 4, !tbaa !49, !alias.scope !50, !noalias !51
  %171 = getelementptr inbounds i8, ptr addrspace(1) %120, i64 4
  %172 = bitcast ptr addrspace(1) %171 to ptr addrspace(1)
  %173 = load i32, ptr addrspace(1) %172, align 4, !tbaa !49, !alias.scope !54, !noalias !55
  store i32 %173, ptr addrspace(1) %22, align 4, !tbaa !49, !alias.scope !50, !noalias !51
  %174 = mul i32 %135, %15
  store i32 %174, ptr addrspace(1) %23, align 4, !tbaa !49, !alias.scope !50, !noalias !51
  %175 = getelementptr inbounds i8, ptr addrspace(1) %120, i64 12
  %176 = bitcast ptr addrspace(1) %175 to ptr addrspace(1)
  %177 = load i32, ptr addrspace(1) %176, align 4, !tbaa !49, !alias.scope !54, !noalias !55
  store i32 %177, ptr addrspace(1) %24, align 4, !tbaa !49, !alias.scope !50, !noalias !51
  %178 = getelementptr inbounds i8, ptr addrspace(1) %120, i64 16
  %179 = bitcast ptr addrspace(1) %178 to ptr addrspace(1)
  %180 = load i32, ptr addrspace(1) %179, align 4, !tbaa !49, !alias.scope !54, !noalias !55
  store i32 %180, ptr addrspace(1) %25, align 4, !tbaa !49, !alias.scope !50, !noalias !51
  br label %181

181:                                              ; preds = %170, %133, %123, %110, %103, %95, %90, %6
  ret void
}

; Function Attrs: mustprogress nofree norecurse nosync nounwind
define void @nvg_icb_gather_compute(ptr addrspace(1) nocapture noundef readonly "air-buffer-no-alias" %0, ptr addrspace(1) nocapture noundef writeonly "air-buffer-no-alias" %1, ptr addrspace(1) nocapture noundef readonly align 8 dereferenceable(376) "air-buffer-no-alias" %2, ptr addrspace(1) nocapture noundef writeonly "air-buffer-no-alias" %3, i32 noundef %4) local_unnamed_addr #0 {
  %6 = getelementptr inbounds %struct.CDesc, ptr addrspace(1) %2, i64 0, i32 1
  %7 = load i32, ptr addrspace(1) %6, align 4, !tbaa !75, !alias.scope !77, !noalias !80
  %8 = getelementptr inbounds %struct.CDesc, ptr addrspace(1) %2, i64 0, i32 2
  %9 = load i32, ptr addrspace(1) %8, align 8, !tbaa !84, !alias.scope !77, !noalias !80
  %10 = mul i32 %9, %7
  %11 = icmp ugt i32 %10, %4
  br i1 %11, label %12, label %152

12:                                               ; preds = %5
  %13 = udiv i32 %4, %7
  %14 = urem i32 %4, %7
  %15 = getelementptr inbounds %struct.CDesc, ptr addrspace(1) %2, i64 0, i32 0
  %16 = load i32, ptr addrspace(1) %15, align 8, !tbaa !85, !alias.scope !77, !noalias !80
  %17 = add i32 %16, %14
  %18 = mul i32 %4, 3
  %19 = zext i32 %18 to i64
  %20 = getelementptr inbounds i32, ptr addrspace(1) %1, i64 %19
  store i32 0, ptr addrspace(1) %20, align 4, !tbaa !49, !alias.scope !86, !noalias !87
  %21 = getelementptr inbounds i32, ptr addrspace(1) %20, i64 1
  store i32 0, ptr addrspace(1) %21, align 4, !tbaa !49, !alias.scope !86, !noalias !87
  %22 = getelementptr inbounds i32, ptr addrspace(1) %20, i64 2
  store i32 0, ptr addrspace(1) %22, align 4, !tbaa !49, !alias.scope !86, !noalias !87
  %23 = getelementptr inbounds i8, ptr addrspace(1) %0, i64 64
  %24 = zext i32 %17 to i64
  %25 = mul nuw nsw i64 %24, 640
  %26 = getelementptr inbounds i8, ptr addrspace(1) %23, i64 %25
  %27 = getelementptr inbounds %struct.CDesc, ptr addrspace(1) %2, i64 0, i32 4
  %28 = load i32, ptr addrspace(1) %27, align 8, !tbaa !88, !alias.scope !77, !noalias !80
  %29 = icmp ne i32 %28, 0
  %30 = icmp ugt i32 %7, %4
  %31 = select i1 %29, i1 %30, i1 false
  br i1 %31, label %32, label %65

32:                                               ; preds = %12
  %33 = zext i32 %14 to i64
  %34 = getelementptr inbounds %struct.CDesc, ptr addrspace(1) %2, i64 0, i32 3
  %35 = load i32, ptr addrspace(1) %34, align 4, !tbaa !89, !alias.scope !77, !noalias !80
  %36 = zext i32 %35 to i64
  %37 = mul nuw i64 %36, %33
  %38 = getelementptr inbounds i8, ptr addrspace(1) %3, i64 %37
  %39 = bitcast ptr addrspace(1) %38 to ptr addrspace(1)
  %40 = getelementptr inbounds i8, ptr addrspace(1) %26, i64 624
  %41 = bitcast ptr addrspace(1) %40 to ptr addrspace(1)
  %42 = load i32, ptr addrspace(1) %41, align 4, !tbaa !49, !alias.scope !90, !noalias !91
  %43 = getelementptr inbounds i8, ptr addrspace(1) %26, i64 128
  %44 = bitcast ptr addrspace(1) %43 to ptr addrspace(1)
  br label %45

45:                                               ; preds = %58, %32
  %46 = phi i32 [ 0, %32 ], [ %63, %58 ]
  %47 = icmp eq i32 %46, 31
  br i1 %47, label %55, label %48

48:                                               ; preds = %45
  %49 = shl nuw nsw i32 1, %46
  %50 = and i32 %49, %42
  %51 = icmp eq i32 %50, 0
  br i1 %51, label %55, label %52

52:                                               ; preds = %48
  %53 = zext i32 %46 to i64
  %54 = getelementptr inbounds i64, ptr addrspace(1) %44, i64 %53
  br label %58

55:                                               ; preds = %48, %45
  %56 = zext i32 %46 to i64
  %57 = getelementptr inbounds %struct.CDesc, ptr addrspace(1) %2, i64 0, i32 8, i64 %56
  br label %58

58:                                               ; preds = %55, %52
  %59 = phi i64 [ %56, %55 ], [ %53, %52 ]
  %60 = phi ptr addrspace(1) [ %57, %55 ], [ %54, %52 ]
  %61 = load i64, ptr addrspace(1) %60, align 8, !tbaa !56, !alias.scope !92, !noalias !93
  %62 = getelementptr inbounds i64, ptr addrspace(1) %39, i64 %59
  store i64 %61, ptr addrspace(1) %62, align 8, !tbaa !56, !alias.scope !94, !noalias !95
  %63 = add nuw nsw i32 %46, 1
  %64 = icmp eq i32 %63, 32
  br i1 %64, label %65, label %45, !llvm.loop !96

65:                                               ; preds = %58, %12
  %66 = getelementptr inbounds %struct.CDesc, ptr addrspace(1) %2, i64 0, i32 6
  %67 = load i64, ptr addrspace(1) %66, align 8, !tbaa !97, !alias.scope !77, !noalias !80
  %68 = icmp eq i64 %67, 0
  br i1 %68, label %78, label %69

69:                                               ; preds = %65
  %70 = inttoptr i64 %67 to ptr addrspace(1)
  %71 = load i32, ptr addrspace(1) %70, align 4, !tbaa !49
  %72 = icmp ult i32 %17, %71
  br i1 %72, label %152, label %73

73:                                               ; preds = %69
  %74 = sub i32 %17, %71
  %75 = getelementptr inbounds i32, ptr addrspace(1) %70, i64 1
  %76 = load i32, ptr addrspace(1) %75, align 4, !tbaa !49
  %77 = icmp ult i32 %74, %76
  br i1 %77, label %78, label %152

78:                                               ; preds = %73, %65
  %79 = bitcast ptr addrspace(1) %26 to ptr addrspace(1)
  %80 = load i32, ptr addrspace(1) %79, align 4, !tbaa !49, !alias.scope !90, !noalias !91
  %81 = and i32 %80, 1
  %82 = icmp eq i32 %81, 0
  br i1 %82, label %152, label %83

83:                                               ; preds = %78
  %84 = zext i32 %13 to i64
  %85 = getelementptr inbounds %struct.CDesc, ptr addrspace(1) %2, i64 0, i32 9, i64 %84, i32 0
  %86 = load i64, ptr addrspace(1) %85, align 8, !tbaa !98, !alias.scope !77, !noalias !80
  %87 = icmp eq i64 %86, 0
  br i1 %87, label %93, label %88

88:                                               ; preds = %83
  %89 = getelementptr inbounds i8, ptr addrspace(1) %26, i64 32
  %90 = bitcast ptr addrspace(1) %89 to ptr addrspace(1)
  %91 = load i64, ptr addrspace(1) %90, align 8, !tbaa !56, !alias.scope !90, !noalias !91
  %92 = icmp eq i64 %91, %86
  br i1 %92, label %93, label %152

93:                                               ; preds = %88, %83
  %94 = getelementptr inbounds i8, ptr addrspace(1) %26, i64 64
  %95 = bitcast ptr addrspace(1) %94 to ptr addrspace(1)
  %96 = getelementptr inbounds i8, ptr addrspace(1) %26, i64 80
  %97 = bitcast ptr addrspace(1) %96 to ptr addrspace(1)
  br label %101

98:                                               ; preds = %101
  %99 = add nuw nsw i32 %102, 1
  %100 = icmp eq i32 %99, 3
  br i1 %100, label %112, label %101, !llvm.loop !100

101:                                              ; preds = %98, %93
  %102 = phi i32 [ 0, %93 ], [ %99, %98 ]
  %103 = zext i32 %102 to i64
  %104 = getelementptr inbounds i32, ptr addrspace(1) %95, i64 %103
  %105 = load i32, ptr addrspace(1) %104, align 4, !tbaa !49, !alias.scope !90, !noalias !91
  %106 = getelementptr inbounds %struct.CDesc, ptr addrspace(1) %2, i64 0, i32 9, i64 %84, i32 1, i64 %103
  %107 = load i32, ptr addrspace(1) %106, align 4, !tbaa !49, !alias.scope !77, !noalias !80
  %108 = icmp eq i32 %105, %107
  br i1 %108, label %98, label %152

109:                                              ; preds = %121
  %110 = add nuw nsw i32 %113, 1
  %111 = icmp eq i32 %110, 8
  br i1 %111, label %126, label %112, !llvm.loop !101

112:                                              ; preds = %109, %98
  %113 = phi i32 [ %110, %109 ], [ 0, %98 ]
  %114 = zext i32 %113 to i64
  %115 = getelementptr inbounds i32, ptr addrspace(1) %97, i64 %114
  %116 = load i32, ptr addrspace(1) %115, align 4, !tbaa !49, !alias.scope !90, !noalias !91
  %117 = icmp eq i32 %116, 0
  br i1 %117, label %118, label %121

118:                                              ; preds = %112
  %119 = getelementptr inbounds %struct.CDesc, ptr addrspace(1) %2, i64 0, i32 7, i64 %114
  %120 = load i32, ptr addrspace(1) %119, align 4, !tbaa !49, !alias.scope !77, !noalias !80
  br label %121

121:                                              ; preds = %118, %112
  %122 = phi i32 [ %120, %118 ], [ %116, %112 ]
  %123 = getelementptr inbounds %struct.CDesc, ptr addrspace(1) %2, i64 0, i32 9, i64 %84, i32 2, i64 %114
  %124 = load i32, ptr addrspace(1) %123, align 4, !tbaa !49, !alias.scope !77, !noalias !80
  %125 = icmp eq i32 %122, %124
  br i1 %125, label %109, label %152

126:                                              ; preds = %109
  %127 = getelementptr inbounds i8, ptr addrspace(1) %26, i64 48
  %128 = bitcast ptr addrspace(1) %127 to ptr addrspace(1)
  %129 = and i32 %80, 16
  %130 = icmp eq i32 %129, 0
  br i1 %130, label %144, label %131

131:                                              ; preds = %131, %126
  %132 = phi i32 [ %142, %131 ], [ 0, %126 ]
  %133 = zext i32 %132 to i64
  %134 = getelementptr inbounds i32, ptr addrspace(1) %128, i64 %133
  %135 = load i32, ptr addrspace(1) %134, align 4, !tbaa !49, !alias.scope !90, !noalias !91
  %136 = getelementptr inbounds i32, ptr addrspace(1) %95, i64 %133
  %137 = load i32, ptr addrspace(1) %136, align 4, !tbaa !49, !alias.scope !90, !noalias !91
  %138 = add i32 %135, -1
  %139 = add i32 %138, %137
  %140 = udiv i32 %139, %137
  %141 = getelementptr inbounds i32, ptr addrspace(1) %20, i64 %133
  store i32 %140, ptr addrspace(1) %141, align 4, !tbaa !49, !alias.scope !86, !noalias !87
  %142 = add nuw nsw i32 %132, 1
  %143 = icmp eq i32 %142, 3
  br i1 %143, label %152, label %131, !llvm.loop !102

144:                                              ; preds = %126
  %145 = load i32, ptr addrspace(1) %128, align 4, !tbaa !49, !alias.scope !90, !noalias !91
  store i32 %145, ptr addrspace(1) %20, align 4, !tbaa !49, !alias.scope !86, !noalias !87
  %146 = getelementptr inbounds i8, ptr addrspace(1) %127, i64 4
  %147 = bitcast ptr addrspace(1) %146 to ptr addrspace(1)
  %148 = load i32, ptr addrspace(1) %147, align 4, !tbaa !49, !alias.scope !90, !noalias !91
  store i32 %148, ptr addrspace(1) %21, align 4, !tbaa !49, !alias.scope !86, !noalias !87
  %149 = getelementptr inbounds i8, ptr addrspace(1) %127, i64 8
  %150 = bitcast ptr addrspace(1) %149 to ptr addrspace(1)
  %151 = load i32, ptr addrspace(1) %150, align 4, !tbaa !49, !alias.scope !90, !noalias !91
  store i32 %151, ptr addrspace(1) %22, align 4, !tbaa !49, !alias.scope !86, !noalias !87
  br label %152

152:                                              ; preds = %144, %131, %121, %101, %88, %78, %73, %69, %5
  ret void
}

attributes #0 = { mustprogress nofree norecurse nosync nounwind "approx-func-fp-math"="true" "frame-pointer"="all" "min-legal-vector-width"="0" "no-builtins" "no-infs-fp-math"="true" "no-nans-fp-math"="true" "no-signed-zeros-fp-math"="true" "no-trapping-math"="true" "stack-protector-buffer-size"="8" "unsafe-fp-math"="true" }

!llvm.module.flags = !{!0, !1, !2, !3, !4, !5, !6, !7, !8}
!air.kernel = !{!9, !20}
!air.compile_options = !{!27, !28, !29}
!llvm.ident = !{!30}
!air.version = !{!31}
!air.language_version = !{!32}
!air.source_file_name = !{!33}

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
!20 = !{ptr @nvg_icb_gather_compute, !10, !21}
!21 = !{!12, !13, !22, !25, !26}
!22 = !{i32 2, !"air.buffer", !"air.buffer_size", i32 376, !"air.location_index", i32 2, i32 1, !"air.read", !"air.address_space", i32 1, !"air.struct_type_info", !23, !"air.arg_type_size", i32 376, !"air.arg_type_align_size", i32 8, !"air.arg_type_name", !"CDesc", !"air.arg_name", !"d"}
!23 = !{i32 0, i32 4, i32 0, !"uint", !"first", i32 4, i32 4, i32 0, !"uint", !"n", i32 8, i32 4, i32 0, !"uint", !"ncomb", i32 12, i32 4, i32 0, !"uint", !"tstride", i32 16, i32 4, i32 0, !"uint", !"pertables", i32 20, i32 4, i32 0, !"uint", !"pad", i32 24, i32 8, i32 0, !"ulong", !"range", i32 32, i32 4, i32 8, !"uint", !"etglen", i32 64, i32 8, i32 32, !"ulong", !"ktab", !"air.struct_type_info", !24, i32 320, i32 56, i32 1, !"CCombo", !"c"}
!24 = !{i32 0, i32 8, i32 0, !"ulong", !"pso", i32 8, i32 4, i32 3, !"uint", !"tg", i32 20, i32 4, i32 8, !"uint", !"tglen", i32 52, i32 4, i32 0, !"uint", !"pad"}
!25 = !{i32 3, !"air.buffer", !"air.location_index", i32 3, i32 1, !"air.read_write", !"air.address_space", i32 1, !"air.arg_type_size", i32 1, !"air.arg_type_align_size", i32 1, !"air.arg_type_name", !"uchar", !"air.arg_name", !"tables"}
!26 = !{i32 4, !"air.thread_position_in_grid", !"air.arg_type_name", !"uint", !"air.arg_name", !"t"}
!27 = !{!"air.compile.denorms_disable"}
!28 = !{!"air.compile.fast_math_enable"}
!29 = !{!"air.compile.framebuffer_fetch_enable"}
!30 = !{!"Apple metal version 32023.864 (metalfe-32023.864)"}
!31 = !{i32 2, i32 7, i32 0}
!32 = !{!"Metal", i32 3, i32 1, i32 0}
!33 = !{!"/Users/ike/xnu-nvg-work/wt-metal13/metal/shader/builtin/nvg_icb_gather.metal"}
!34 = !{!35, !36, i64 4}
!35 = !{!"_ZTS4Desc", !36, i64 0, !36, i64 4, !36, i64 8, !36, i64 12, !36, i64 16, !36, i64 20, !36, i64 24, !36, i64 28, !37, i64 32, !37, i64 288, !37, i64 544}
!36 = !{!"int", !37, i64 0}
!37 = !{!"omnipotent char", !38, i64 0}
!38 = !{!"Simple C++ TBAA"}
!39 = !{!40}
!40 = distinct !{!40, !41, !"air-alias-scope-arg(3)"}
!41 = distinct !{!41, !"air-alias-scopes(nvg_icb_gather)"}
!42 = !{!43, !44, !45, !46}
!43 = distinct !{!43, !41, !"air-alias-scope-arg(0)"}
!44 = distinct !{!44, !41, !"air-alias-scope-arg(1)"}
!45 = distinct !{!45, !41, !"air-alias-scope-arg(2)"}
!46 = distinct !{!46, !41, !"air-alias-scope-arg(4)"}
!47 = !{!35, !36, i64 8}
!48 = !{!35, !36, i64 0}
!49 = !{!36, !36, i64 0}
!50 = !{!44}
!51 = !{!43, !45, !40, !46}
!52 = !{!35, !36, i64 20}
!53 = !{!35, !36, i64 16}
!54 = !{!43}
!55 = !{!44, !45, !40, !46}
!56 = !{!57, !57, i64 0}
!57 = !{!"long", !37, i64 0}
!58 = !{!43, !40}
!59 = !{!44, !45, !46}
!60 = !{!46}
!61 = !{!43, !44, !45, !40}
!62 = distinct !{!62, !63}
!63 = !{!"llvm.loop.mustprogress"}
!64 = !{!65, !57, i64 0}
!65 = !{!"_ZTS5Combo", !57, i64 0, !36, i64 8, !36, i64 12}
!66 = !{!65, !36, i64 8}
!67 = !{!65, !36, i64 12}
!68 = !{!35, !36, i64 12}
!69 = !{!45}
!70 = !{!43, !44, !40, !46}
!71 = distinct !{!71, !63}
!72 = !{!73, !73, i64 0}
!73 = !{!"short", !37, i64 0}
!74 = distinct !{!74, !63}
!75 = !{!76, !36, i64 4}
!76 = !{!"_ZTS5CDesc", !36, i64 0, !36, i64 4, !36, i64 8, !36, i64 12, !36, i64 16, !36, i64 20, !57, i64 24, !37, i64 32, !37, i64 64, !37, i64 320}
!77 = !{!78}
!78 = distinct !{!78, !79, !"air-alias-scope-arg(2)"}
!79 = distinct !{!79, !"air-alias-scopes(nvg_icb_gather_compute)"}
!80 = !{!81, !82, !83}
!81 = distinct !{!81, !79, !"air-alias-scope-arg(0)"}
!82 = distinct !{!82, !79, !"air-alias-scope-arg(1)"}
!83 = distinct !{!83, !79, !"air-alias-scope-arg(3)"}
!84 = !{!76, !36, i64 8}
!85 = !{!76, !36, i64 0}
!86 = !{!82}
!87 = !{!81, !78, !83}
!88 = !{!76, !36, i64 16}
!89 = !{!76, !36, i64 12}
!90 = !{!81}
!91 = !{!82, !78, !83}
!92 = !{!81, !78}
!93 = !{!82, !83}
!94 = !{!83}
!95 = !{!81, !82, !78}
!96 = distinct !{!96, !63}
!97 = !{!76, !57, i64 24}
!98 = !{!99, !57, i64 0}
!99 = !{!"_ZTS6CCombo", !57, i64 0, !37, i64 8, !37, i64 20, !36, i64 52}
!100 = distinct !{!100, !63}
!101 = distinct !{!101, !63}
!102 = distinct !{!102, !63}
