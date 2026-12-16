; ModuleID = 'k1-results/vissum-20261215/ronda57/cubemip/generateCubeMipmaps.air'
source_filename = "generateCubeMipmaps"
target datalayout = "e-p:64:64:64-i1:8:8-i8:8:8-i16:16:16-i32:32:32-i64:64:64-f32:32:32-f64:64:64-v16:16:16-v24:32:32-v32:32:32-v48:64:64-v64:64:64-v96:128:128-v128:128:128-v192:256:256-v256:256:256-v512:512:512-v1024:1024:1024-n8:16:32"
target triple = "air64-apple-macosx10.14.0"

%struct.IndexConversionParams = type { i32, i32, i8 }

@llvm.global_ctors = appending global [0 x { i32, ptr, ptr }] zeroinitializer
@_ZZ19generateCubeMipmapsjDv3_tN5metal11texturecubeIfLNS0_6accessE0EvEENS1_IfLS2_2EvEES4_S4_S4_RU11MTLconstantK12GenMipParamsE2sA = internal unnamed_addr addrspace(3) global [64 x float] undef, align 4
@_ZZ19generateCubeMipmapsjDv3_tN5metal11texturecubeIfLNS0_6accessE0EvEENS1_IfLS2_2EvEES4_S4_S4_RU11MTLconstantK12GenMipParamsE2sB = internal unnamed_addr addrspace(3) global [64 x float] undef, align 4
@_ZZ19generateCubeMipmapsjDv3_tN5metal11texturecubeIfLNS0_6accessE0EvEENS1_IfLS2_2EvEES4_S4_S4_RU11MTLconstantK12GenMipParamsE2sG = internal unnamed_addr addrspace(3) global [64 x float] undef, align 4
@_ZZ19generateCubeMipmapsjDv3_tN5metal11texturecubeIfLNS0_6accessE0EvEENS1_IfLS2_2EvEES4_S4_S4_RU11MTLconstantK12GenMipParamsE2sR = internal unnamed_addr addrspace(3) global [64 x float] undef, align 4
@__air_sampler_state = internal addrspace(2) constant i64 -9188470239253738935, align 8

; Function Attrs: convergent nounwind
define void @generateCubeMipmaps(i32 %0, <3 x i16> %1, ptr addrspace(1) %2, ptr addrspace(1) %3, ptr addrspace(1) %4, ptr addrspace(1) %5, ptr addrspace(1) %6, ptr addrspace(2) nocapture readonly dereferenceable(12) "air-buffer-no-alias" %7) local_unnamed_addr #0 {
  %9 = getelementptr inbounds %struct.IndexConversionParams, ptr addrspace(2) %7, i64 0, i32 0
  %10 = load i32, ptr addrspace(2) %9, align 4, !tbaa !20, !alias.scope !26, !noalias !29
  %11 = add i32 %10, 1
  %12 = tail call i32 @air.get_width_texture_cube(ptr addrspace(1) nocapture readonly %2, i32 %11) #5, !alias.scope !29, !noalias !26
  %13 = trunc i32 %12 to i16
  %14 = insertelement <2 x i16> undef, i16 %13, i64 0
  %15 = tail call i32 @air.get_height_texture_cube(ptr addrspace(1) nocapture readonly %2, i32 %11) #5, !alias.scope !29, !noalias !26
  %16 = trunc i32 %15 to i16
  %17 = insertelement <2 x i16> %14, i16 %16, i64 1
  %18 = extractelement <3 x i16> %1, i64 0
  %19 = zext i16 %18 to i32
  %20 = and i32 %12, 65535
  %21 = icmp ugt i32 %20, %19
  %22 = extractelement <3 x i16> %1, i64 1
  %23 = zext i16 %22 to i32
  %24 = and i32 %15, 65535
  %25 = icmp ugt i32 %24, %23
  %26 = select i1 %21, i1 %25, i1 false
  br i1 %26, label %27, label %100

27:                                               ; preds = %8
  %28 = shufflevector <3 x i16> %1, <3 x i16> undef, <2 x i32> <i32 0, i32 1>
  %29 = tail call fast <2 x float> @air.convert.f.v2f32.u.v2i16(<2 x i16> %28) #2
  %30 = fadd fast <2 x float> %29, splat (float 5.000000e-01)
  %31 = tail call fast <2 x float> @air.convert.f.v2f32.u.v2i16(<2 x i16> %17) #2
  %32 = extractelement <3 x i16> %1, i64 2
  %33 = zext i16 %32 to i32
  %34 = fmul fast <2 x float> %30, splat (float 2.000000e+00)
  %35 = fdiv fast <2 x float> %34, %31
  %36 = fadd fast <2 x float> %35, splat (float -1.000000e+00)
  switch i16 %32, label %74 [
    i16 0, label %37
    i16 1, label %44
    i16 2, label %50
    i16 3, label %55
    i16 4, label %61
    i16 5, label %67
  ]

37:                                               ; preds = %27
  %38 = extractelement <2 x float> %36, i64 1
  %39 = fsub fast float -0.000000e+00, %38
  %40 = insertelement <3 x float> <float 1.000000e+00, float undef, float undef>, float %39, i64 1
  %41 = extractelement <2 x float> %36, i64 0
  %42 = fsub fast float -0.000000e+00, %41
  %43 = insertelement <3 x float> %40, float %42, i64 2
  br label %77

44:                                               ; preds = %27
  %45 = extractelement <2 x float> %36, i64 1
  %46 = fsub fast float -0.000000e+00, %45
  %47 = insertelement <3 x float> <float -1.000000e+00, float undef, float undef>, float %46, i64 1
  %48 = extractelement <2 x float> %36, i64 0
  %49 = insertelement <3 x float> %47, float %48, i64 2
  br label %77

50:                                               ; preds = %27
  %51 = extractelement <2 x float> %36, i64 0
  %52 = insertelement <3 x float> <float undef, float 1.000000e+00, float undef>, float %51, i64 0
  %53 = extractelement <2 x float> %36, i64 1
  %54 = insertelement <3 x float> %52, float %53, i64 2
  br label %77

55:                                               ; preds = %27
  %56 = extractelement <2 x float> %36, i64 0
  %57 = insertelement <3 x float> <float undef, float -1.000000e+00, float undef>, float %56, i64 0
  %58 = extractelement <2 x float> %36, i64 1
  %59 = fsub fast float -0.000000e+00, %58
  %60 = insertelement <3 x float> %57, float %59, i64 2
  br label %77

61:                                               ; preds = %27
  %62 = extractelement <2 x float> %36, i64 0
  %63 = extractelement <2 x float> %36, i64 1
  %64 = fsub fast float -0.000000e+00, %63
  %65 = insertelement <3 x float> <float undef, float undef, float 1.000000e+00>, float %62, i64 0
  %66 = insertelement <3 x float> %65, float %64, i64 1
  br label %77

67:                                               ; preds = %27
  %68 = extractelement <2 x float> %36, i64 0
  %69 = fsub fast float -0.000000e+00, %68
  %70 = extractelement <2 x float> %36, i64 1
  %71 = fsub fast float -0.000000e+00, %70
  %72 = insertelement <3 x float> <float undef, float undef, float -1.000000e+00>, float %69, i64 0
  %73 = insertelement <3 x float> %72, float %71, i64 1
  br label %77

74:                                               ; preds = %27
  %75 = shufflevector <2 x float> %36, <2 x float> undef, <3 x i32> <i32 0, i32 1, i32 poison>
  %76 = insertelement <3 x float> %75, float 0.000000e+00, i64 2
  br label %77

77:                                               ; preds = %74, %67, %61, %55, %50, %44, %37
  %78 = phi <3 x float> [ %76, %74 ], [ %73, %67 ], [ %66, %61 ], [ %60, %55 ], [ %54, %50 ], [ %49, %44 ], [ %43, %37 ]
  %79 = tail call fast float @air.convert.f.f32.u.i32(i32 %10) #2
  %80 = tail call fast <4 x float> @air.sample_texture_cube.v4f32(ptr addrspace(1) nocapture readonly %2, ptr addrspace(2) nocapture readonly @__air_sampler_state, <3 x float> %78, i1 true, float %79, i32 0) #4
  %81 = getelementptr inbounds %struct.IndexConversionParams, ptr addrspace(2) %7, i64 0, i32 2
  %82 = load i8, ptr addrspace(2) %81, align 4, !tbaa !31, !range !32, !alias.scope !26, !noalias !29
  %83 = icmp eq i8 %82, 0
  br i1 %83, label %97, label %84

84:                                               ; preds = %77
  %85 = shufflevector <4 x float> %80, <4 x float> undef, <3 x i32> <i32 0, i32 1, i32 2>
  %86 = fmul fast <3 x float> %85, splat (float 0x3FB3D07220000000)
  %87 = fadd fast <3 x float> %85, splat (float 0x3FAC28F5C0000000)
  %88 = fmul fast <3 x float> %87, splat (float 0x3FEE54EDE0000000)
  %89 = tail call fast <3 x float> @air.fast_powr.v3f32(<3 x float> %88, <3 x float> splat (float 0x4003333340000000)) #2
  %90 = fcmp fast ole <3 x float> %85, splat (float 0x3FA4B5DCC0000000)
  %91 = tail call fast <3 x float> @air.convert.f.v3f32.u.v3i1(<3 x i1> %90) #2
  %92 = fsub fast <3 x float> %86, %89
  %93 = fmul fast <3 x float> %91, %92
  %94 = fadd fast <3 x float> %93, %89
  %95 = shufflevector <3 x float> %94, <3 x float> undef, <4 x i32> <i32 0, i32 1, i32 2, i32 poison>
  %96 = shufflevector <4 x float> %95, <4 x float> %80, <4 x i32> <i32 0, i32 1, i32 2, i32 7>
  br label %97

97:                                               ; preds = %84, %77
  %98 = phi <4 x float> [ %96, %84 ], [ %80, %77 ]
  %99 = tail call <2 x i32> @air.convert.u.v2i32.u.v2i16(<2 x i16> %28) #2
  tail call void @air.write_texture_cube.v4f32(ptr addrspace(1) nocapture %3, <2 x i32> %99, i32 %33, <4 x float> %98, i32 0, i32 2) #1, !alias.scope !29, !noalias !26
  br label %100

100:                                              ; preds = %97, %8
  %101 = phi <4 x float> [ %80, %97 ], [ undef, %8 ]
  %102 = phi i32 [ %0, %97 ], [ -1, %8 ]
  %103 = getelementptr inbounds %struct.IndexConversionParams, ptr addrspace(2) %7, i64 0, i32 1
  %104 = load i32, ptr addrspace(2) %103, align 4, !tbaa !33, !alias.scope !26, !noalias !29
  %105 = icmp eq i32 %104, 1
  br i1 %105, label %399, label %106

106:                                              ; preds = %100
  %107 = extractelement <4 x float> %101, i64 0
  %108 = zext i32 %102 to i64
  %109 = getelementptr inbounds [64 x float], ptr addrspace(3) @_ZZ19generateCubeMipmapsjDv3_tN5metal11texturecubeIfLNS0_6accessE0EvEENS1_IfLS2_2EvEES4_S4_S4_RU11MTLconstantK12GenMipParamsE2sR, i64 0, i64 %108
  store float %107, ptr addrspace(3) %109, align 4, !tbaa !34
  %110 = extractelement <4 x float> %101, i64 1
  %111 = getelementptr inbounds [64 x float], ptr addrspace(3) @_ZZ19generateCubeMipmapsjDv3_tN5metal11texturecubeIfLNS0_6accessE0EvEENS1_IfLS2_2EvEES4_S4_S4_RU11MTLconstantK12GenMipParamsE2sG, i64 0, i64 %108
  store float %110, ptr addrspace(3) %111, align 4, !tbaa !34
  %112 = extractelement <4 x float> %101, i64 2
  %113 = getelementptr inbounds [64 x float], ptr addrspace(3) @_ZZ19generateCubeMipmapsjDv3_tN5metal11texturecubeIfLNS0_6accessE0EvEENS1_IfLS2_2EvEES4_S4_S4_RU11MTLconstantK12GenMipParamsE2sB, i64 0, i64 %108
  store float %112, ptr addrspace(3) %113, align 4, !tbaa !34
  %114 = extractelement <4 x float> %101, i64 3
  %115 = getelementptr inbounds [64 x float], ptr addrspace(3) @_ZZ19generateCubeMipmapsjDv3_tN5metal11texturecubeIfLNS0_6accessE0EvEENS1_IfLS2_2EvEES4_S4_S4_RU11MTLconstantK12GenMipParamsE2sA, i64 0, i64 %108
  store float %114, ptr addrspace(3) %115, align 4, !tbaa !34
  tail call void @air.wg.barrier(i32 2, i32 1) #3
  %116 = and i32 %102, 9
  %117 = icmp eq i32 %116, 0
  br i1 %117, label %118, label %206

118:                                              ; preds = %106
  %119 = shufflevector <3 x i16> %1, <3 x i16> undef, <2 x i32> <i32 0, i32 1>
  %120 = add <2 x i16> %17, splat (i16 -1)
  %121 = icmp eq <2 x i16> %119, %120
  %122 = extractelement <2 x i1> %121, i64 0
  br i1 %122, label %138, label %123

123:                                              ; preds = %118
  %124 = add nuw i32 %102, 1
  %125 = zext i32 %124 to i64
  %126 = getelementptr inbounds [64 x float], ptr addrspace(3) @_ZZ19generateCubeMipmapsjDv3_tN5metal11texturecubeIfLNS0_6accessE0EvEENS1_IfLS2_2EvEES4_S4_S4_RU11MTLconstantK12GenMipParamsE2sR, i64 0, i64 %125
  %127 = load float, ptr addrspace(3) %126, align 4, !tbaa !34
  %128 = insertelement <4 x float> undef, float %127, i64 0
  %129 = getelementptr inbounds [64 x float], ptr addrspace(3) @_ZZ19generateCubeMipmapsjDv3_tN5metal11texturecubeIfLNS0_6accessE0EvEENS1_IfLS2_2EvEES4_S4_S4_RU11MTLconstantK12GenMipParamsE2sG, i64 0, i64 %125
  %130 = load float, ptr addrspace(3) %129, align 4, !tbaa !34
  %131 = insertelement <4 x float> %128, float %130, i64 1
  %132 = getelementptr inbounds [64 x float], ptr addrspace(3) @_ZZ19generateCubeMipmapsjDv3_tN5metal11texturecubeIfLNS0_6accessE0EvEENS1_IfLS2_2EvEES4_S4_S4_RU11MTLconstantK12GenMipParamsE2sB, i64 0, i64 %125
  %133 = load float, ptr addrspace(3) %132, align 4, !tbaa !34
  %134 = insertelement <4 x float> %131, float %133, i64 2
  %135 = getelementptr inbounds [64 x float], ptr addrspace(3) @_ZZ19generateCubeMipmapsjDv3_tN5metal11texturecubeIfLNS0_6accessE0EvEENS1_IfLS2_2EvEES4_S4_S4_RU11MTLconstantK12GenMipParamsE2sA, i64 0, i64 %125
  %136 = load float, ptr addrspace(3) %135, align 4, !tbaa !34
  %137 = insertelement <4 x float> %134, float %136, i64 3
  br label %138

138:                                              ; preds = %123, %118
  %139 = phi <4 x float> [ %137, %123 ], [ %101, %118 ]
  %140 = extractelement <2 x i1> %121, i64 1
  br i1 %140, label %156, label %141

141:                                              ; preds = %138
  %142 = add nuw i32 %102, 8
  %143 = zext i32 %142 to i64
  %144 = getelementptr inbounds [64 x float], ptr addrspace(3) @_ZZ19generateCubeMipmapsjDv3_tN5metal11texturecubeIfLNS0_6accessE0EvEENS1_IfLS2_2EvEES4_S4_S4_RU11MTLconstantK12GenMipParamsE2sR, i64 0, i64 %143
  %145 = load float, ptr addrspace(3) %144, align 4, !tbaa !34
  %146 = insertelement <4 x float> undef, float %145, i64 0
  %147 = getelementptr inbounds [64 x float], ptr addrspace(3) @_ZZ19generateCubeMipmapsjDv3_tN5metal11texturecubeIfLNS0_6accessE0EvEENS1_IfLS2_2EvEES4_S4_S4_RU11MTLconstantK12GenMipParamsE2sG, i64 0, i64 %143
  %148 = load float, ptr addrspace(3) %147, align 4, !tbaa !34
  %149 = insertelement <4 x float> %146, float %148, i64 1
  %150 = getelementptr inbounds [64 x float], ptr addrspace(3) @_ZZ19generateCubeMipmapsjDv3_tN5metal11texturecubeIfLNS0_6accessE0EvEENS1_IfLS2_2EvEES4_S4_S4_RU11MTLconstantK12GenMipParamsE2sB, i64 0, i64 %143
  %151 = load float, ptr addrspace(3) %150, align 4, !tbaa !34
  %152 = insertelement <4 x float> %149, float %151, i64 2
  %153 = getelementptr inbounds [64 x float], ptr addrspace(3) @_ZZ19generateCubeMipmapsjDv3_tN5metal11texturecubeIfLNS0_6accessE0EvEENS1_IfLS2_2EvEES4_S4_S4_RU11MTLconstantK12GenMipParamsE2sA, i64 0, i64 %143
  %154 = load float, ptr addrspace(3) %153, align 4, !tbaa !34
  %155 = insertelement <4 x float> %152, float %154, i64 3
  br label %156

156:                                              ; preds = %141, %138
  %157 = phi <4 x float> [ %155, %141 ], [ %101, %138 ]
  %158 = or i1 %122, %140
  br i1 %158, label %174, label %159

159:                                              ; preds = %156
  %160 = add nuw i32 %102, 9
  %161 = zext i32 %160 to i64
  %162 = getelementptr inbounds [64 x float], ptr addrspace(3) @_ZZ19generateCubeMipmapsjDv3_tN5metal11texturecubeIfLNS0_6accessE0EvEENS1_IfLS2_2EvEES4_S4_S4_RU11MTLconstantK12GenMipParamsE2sR, i64 0, i64 %161
  %163 = load float, ptr addrspace(3) %162, align 4, !tbaa !34
  %164 = insertelement <4 x float> undef, float %163, i64 0
  %165 = getelementptr inbounds [64 x float], ptr addrspace(3) @_ZZ19generateCubeMipmapsjDv3_tN5metal11texturecubeIfLNS0_6accessE0EvEENS1_IfLS2_2EvEES4_S4_S4_RU11MTLconstantK12GenMipParamsE2sG, i64 0, i64 %161
  %166 = load float, ptr addrspace(3) %165, align 4, !tbaa !34
  %167 = insertelement <4 x float> %164, float %166, i64 1
  %168 = getelementptr inbounds [64 x float], ptr addrspace(3) @_ZZ19generateCubeMipmapsjDv3_tN5metal11texturecubeIfLNS0_6accessE0EvEENS1_IfLS2_2EvEES4_S4_S4_RU11MTLconstantK12GenMipParamsE2sB, i64 0, i64 %161
  %169 = load float, ptr addrspace(3) %168, align 4, !tbaa !34
  %170 = insertelement <4 x float> %167, float %169, i64 2
  %171 = getelementptr inbounds [64 x float], ptr addrspace(3) @_ZZ19generateCubeMipmapsjDv3_tN5metal11texturecubeIfLNS0_6accessE0EvEENS1_IfLS2_2EvEES4_S4_S4_RU11MTLconstantK12GenMipParamsE2sA, i64 0, i64 %161
  %172 = load float, ptr addrspace(3) %171, align 4, !tbaa !34
  %173 = insertelement <4 x float> %170, float %172, i64 3
  br label %174

174:                                              ; preds = %159, %156
  %175 = phi <4 x float> [ %173, %159 ], [ %139, %156 ]
  %176 = fadd fast <4 x float> %139, %101
  %177 = fadd fast <4 x float> %176, %157
  %178 = fadd fast <4 x float> %177, %175
  %179 = fmul fast <4 x float> %178, splat (float 2.500000e-01)
  %180 = getelementptr inbounds %struct.IndexConversionParams, ptr addrspace(2) %7, i64 0, i32 2
  %181 = load i8, ptr addrspace(2) %180, align 4, !tbaa !31, !range !32, !alias.scope !26, !noalias !29
  %182 = icmp eq i8 %181, 0
  br i1 %182, label %196, label %183

183:                                              ; preds = %174
  %184 = shufflevector <4 x float> %179, <4 x float> undef, <3 x i32> <i32 0, i32 1, i32 2>
  %185 = fmul fast <3 x float> %184, splat (float 0x3FB3D07220000000)
  %186 = fadd fast <3 x float> %184, splat (float 0x3FAC28F5C0000000)
  %187 = fmul fast <3 x float> %186, splat (float 0x3FEE54EDE0000000)
  %188 = tail call fast <3 x float> @air.fast_powr.v3f32(<3 x float> %187, <3 x float> splat (float 0x4003333340000000)) #2
  %189 = fcmp fast ole <3 x float> %184, splat (float 0x3FA4B5DCC0000000)
  %190 = tail call fast <3 x float> @air.convert.f.v3f32.u.v3i1(<3 x i1> %189) #2
  %191 = fsub fast <3 x float> %185, %188
  %192 = fmul fast <3 x float> %190, %191
  %193 = fadd fast <3 x float> %192, %188
  %194 = shufflevector <3 x float> %193, <3 x float> undef, <4 x i32> <i32 0, i32 1, i32 2, i32 poison>
  %195 = shufflevector <4 x float> %194, <4 x float> %179, <4 x i32> <i32 0, i32 1, i32 2, i32 7>
  br label %196

196:                                              ; preds = %183, %174
  %197 = phi <4 x float> [ %195, %183 ], [ %179, %174 ]
  %198 = lshr <2 x i16> %119, splat (i16 1)
  %199 = extractelement <3 x i16> %1, i64 2
  %200 = tail call <2 x i32> @air.convert.u.v2i32.u.v2i16(<2 x i16> %198) #2
  %201 = zext i16 %199 to i32
  tail call void @air.write_texture_cube.v4f32(ptr addrspace(1) nocapture %4, <2 x i32> %200, i32 %201, <4 x float> %197, i32 0, i32 2) #1, !alias.scope !29, !noalias !26
  %202 = extractelement <4 x float> %179, i64 0
  store float %202, ptr addrspace(3) %109, align 4, !tbaa !34
  %203 = extractelement <4 x float> %179, i64 1
  store float %203, ptr addrspace(3) %111, align 4, !tbaa !34
  %204 = extractelement <4 x float> %179, i64 2
  store float %204, ptr addrspace(3) %113, align 4, !tbaa !34
  %205 = extractelement <4 x float> %179, i64 3
  store float %205, ptr addrspace(3) %115, align 4, !tbaa !34
  br label %206

206:                                              ; preds = %196, %106
  %207 = phi <4 x float> [ %179, %196 ], [ %101, %106 ]
  %208 = load i32, ptr addrspace(2) %103, align 4, !tbaa !33, !alias.scope !26, !noalias !29
  %209 = icmp eq i32 %208, 2
  br i1 %209, label %399, label %210

210:                                              ; preds = %206
  tail call void @air.wg.barrier(i32 2, i32 1) #3
  %211 = and i32 %102, 27
  %212 = icmp eq i32 %211, 0
  br i1 %212, label %213, label %304

213:                                              ; preds = %210
  %214 = lshr <2 x i16> %17, splat (i16 1)
  %215 = tail call <2 x i16> @air.max.u.v2i16(<2 x i16> %214, <2 x i16> splat (i16 1)) #2
  %216 = shufflevector <3 x i16> %1, <3 x i16> undef, <2 x i32> <i32 0, i32 1>
  %217 = lshr <2 x i16> %216, splat (i16 1)
  %218 = add <2 x i16> %215, splat (i16 -1)
  %219 = icmp eq <2 x i16> %217, %218
  %220 = extractelement <2 x i1> %219, i64 0
  br i1 %220, label %236, label %221

221:                                              ; preds = %213
  %222 = add nuw i32 %102, 2
  %223 = zext i32 %222 to i64
  %224 = getelementptr inbounds [64 x float], ptr addrspace(3) @_ZZ19generateCubeMipmapsjDv3_tN5metal11texturecubeIfLNS0_6accessE0EvEENS1_IfLS2_2EvEES4_S4_S4_RU11MTLconstantK12GenMipParamsE2sR, i64 0, i64 %223
  %225 = load float, ptr addrspace(3) %224, align 4, !tbaa !34
  %226 = insertelement <4 x float> undef, float %225, i64 0
  %227 = getelementptr inbounds [64 x float], ptr addrspace(3) @_ZZ19generateCubeMipmapsjDv3_tN5metal11texturecubeIfLNS0_6accessE0EvEENS1_IfLS2_2EvEES4_S4_S4_RU11MTLconstantK12GenMipParamsE2sG, i64 0, i64 %223
  %228 = load float, ptr addrspace(3) %227, align 4, !tbaa !34
  %229 = insertelement <4 x float> %226, float %228, i64 1
  %230 = getelementptr inbounds [64 x float], ptr addrspace(3) @_ZZ19generateCubeMipmapsjDv3_tN5metal11texturecubeIfLNS0_6accessE0EvEENS1_IfLS2_2EvEES4_S4_S4_RU11MTLconstantK12GenMipParamsE2sB, i64 0, i64 %223
  %231 = load float, ptr addrspace(3) %230, align 4, !tbaa !34
  %232 = insertelement <4 x float> %229, float %231, i64 2
  %233 = getelementptr inbounds [64 x float], ptr addrspace(3) @_ZZ19generateCubeMipmapsjDv3_tN5metal11texturecubeIfLNS0_6accessE0EvEENS1_IfLS2_2EvEES4_S4_S4_RU11MTLconstantK12GenMipParamsE2sA, i64 0, i64 %223
  %234 = load float, ptr addrspace(3) %233, align 4, !tbaa !34
  %235 = insertelement <4 x float> %232, float %234, i64 3
  br label %236

236:                                              ; preds = %221, %213
  %237 = phi <4 x float> [ %235, %221 ], [ %207, %213 ]
  %238 = extractelement <2 x i1> %219, i64 1
  br i1 %238, label %254, label %239

239:                                              ; preds = %236
  %240 = add nuw i32 %102, 16
  %241 = zext i32 %240 to i64
  %242 = getelementptr inbounds [64 x float], ptr addrspace(3) @_ZZ19generateCubeMipmapsjDv3_tN5metal11texturecubeIfLNS0_6accessE0EvEENS1_IfLS2_2EvEES4_S4_S4_RU11MTLconstantK12GenMipParamsE2sR, i64 0, i64 %241
  %243 = load float, ptr addrspace(3) %242, align 4, !tbaa !34
  %244 = insertelement <4 x float> undef, float %243, i64 0
  %245 = getelementptr inbounds [64 x float], ptr addrspace(3) @_ZZ19generateCubeMipmapsjDv3_tN5metal11texturecubeIfLNS0_6accessE0EvEENS1_IfLS2_2EvEES4_S4_S4_RU11MTLconstantK12GenMipParamsE2sG, i64 0, i64 %241
  %246 = load float, ptr addrspace(3) %245, align 4, !tbaa !34
  %247 = insertelement <4 x float> %244, float %246, i64 1
  %248 = getelementptr inbounds [64 x float], ptr addrspace(3) @_ZZ19generateCubeMipmapsjDv3_tN5metal11texturecubeIfLNS0_6accessE0EvEENS1_IfLS2_2EvEES4_S4_S4_RU11MTLconstantK12GenMipParamsE2sB, i64 0, i64 %241
  %249 = load float, ptr addrspace(3) %248, align 4, !tbaa !34
  %250 = insertelement <4 x float> %247, float %249, i64 2
  %251 = getelementptr inbounds [64 x float], ptr addrspace(3) @_ZZ19generateCubeMipmapsjDv3_tN5metal11texturecubeIfLNS0_6accessE0EvEENS1_IfLS2_2EvEES4_S4_S4_RU11MTLconstantK12GenMipParamsE2sA, i64 0, i64 %241
  %252 = load float, ptr addrspace(3) %251, align 4, !tbaa !34
  %253 = insertelement <4 x float> %250, float %252, i64 3
  br label %254

254:                                              ; preds = %239, %236
  %255 = phi <4 x float> [ %253, %239 ], [ %207, %236 ]
  %256 = or i1 %220, %238
  br i1 %256, label %272, label %257

257:                                              ; preds = %254
  %258 = add nuw i32 %102, 18
  %259 = zext i32 %258 to i64
  %260 = getelementptr inbounds [64 x float], ptr addrspace(3) @_ZZ19generateCubeMipmapsjDv3_tN5metal11texturecubeIfLNS0_6accessE0EvEENS1_IfLS2_2EvEES4_S4_S4_RU11MTLconstantK12GenMipParamsE2sR, i64 0, i64 %259
  %261 = load float, ptr addrspace(3) %260, align 4, !tbaa !34
  %262 = insertelement <4 x float> undef, float %261, i64 0
  %263 = getelementptr inbounds [64 x float], ptr addrspace(3) @_ZZ19generateCubeMipmapsjDv3_tN5metal11texturecubeIfLNS0_6accessE0EvEENS1_IfLS2_2EvEES4_S4_S4_RU11MTLconstantK12GenMipParamsE2sG, i64 0, i64 %259
  %264 = load float, ptr addrspace(3) %263, align 4, !tbaa !34
  %265 = insertelement <4 x float> %262, float %264, i64 1
  %266 = getelementptr inbounds [64 x float], ptr addrspace(3) @_ZZ19generateCubeMipmapsjDv3_tN5metal11texturecubeIfLNS0_6accessE0EvEENS1_IfLS2_2EvEES4_S4_S4_RU11MTLconstantK12GenMipParamsE2sB, i64 0, i64 %259
  %267 = load float, ptr addrspace(3) %266, align 4, !tbaa !34
  %268 = insertelement <4 x float> %265, float %267, i64 2
  %269 = getelementptr inbounds [64 x float], ptr addrspace(3) @_ZZ19generateCubeMipmapsjDv3_tN5metal11texturecubeIfLNS0_6accessE0EvEENS1_IfLS2_2EvEES4_S4_S4_RU11MTLconstantK12GenMipParamsE2sA, i64 0, i64 %259
  %270 = load float, ptr addrspace(3) %269, align 4, !tbaa !34
  %271 = insertelement <4 x float> %268, float %270, i64 3
  br label %272

272:                                              ; preds = %257, %254
  %273 = phi <4 x float> [ %271, %257 ], [ %237, %254 ]
  %274 = fadd fast <4 x float> %237, %207
  %275 = fadd fast <4 x float> %274, %255
  %276 = fadd fast <4 x float> %275, %273
  %277 = fmul fast <4 x float> %276, splat (float 2.500000e-01)
  %278 = getelementptr inbounds %struct.IndexConversionParams, ptr addrspace(2) %7, i64 0, i32 2
  %279 = load i8, ptr addrspace(2) %278, align 4, !tbaa !31, !range !32, !alias.scope !26, !noalias !29
  %280 = icmp eq i8 %279, 0
  br i1 %280, label %294, label %281

281:                                              ; preds = %272
  %282 = shufflevector <4 x float> %277, <4 x float> undef, <3 x i32> <i32 0, i32 1, i32 2>
  %283 = fmul fast <3 x float> %282, splat (float 0x3FB3D07220000000)
  %284 = fadd fast <3 x float> %282, splat (float 0x3FAC28F5C0000000)
  %285 = fmul fast <3 x float> %284, splat (float 0x3FEE54EDE0000000)
  %286 = tail call fast <3 x float> @air.fast_powr.v3f32(<3 x float> %285, <3 x float> splat (float 0x4003333340000000)) #2
  %287 = fcmp fast ole <3 x float> %282, splat (float 0x3FA4B5DCC0000000)
  %288 = tail call fast <3 x float> @air.convert.f.v3f32.u.v3i1(<3 x i1> %287) #2
  %289 = fsub fast <3 x float> %283, %286
  %290 = fmul fast <3 x float> %288, %289
  %291 = fadd fast <3 x float> %290, %286
  %292 = shufflevector <3 x float> %291, <3 x float> undef, <4 x i32> <i32 0, i32 1, i32 2, i32 poison>
  %293 = shufflevector <4 x float> %292, <4 x float> %277, <4 x i32> <i32 0, i32 1, i32 2, i32 7>
  br label %294

294:                                              ; preds = %281, %272
  %295 = phi <4 x float> [ %293, %281 ], [ %277, %272 ]
  %296 = lshr <2 x i16> %216, splat (i16 2)
  %297 = extractelement <3 x i16> %1, i64 2
  %298 = tail call <2 x i32> @air.convert.u.v2i32.u.v2i16(<2 x i16> %296) #2
  %299 = zext i16 %297 to i32
  tail call void @air.write_texture_cube.v4f32(ptr addrspace(1) nocapture %5, <2 x i32> %298, i32 %299, <4 x float> %295, i32 0, i32 2) #1, !alias.scope !29, !noalias !26
  %300 = extractelement <4 x float> %277, i64 0
  store float %300, ptr addrspace(3) %109, align 4, !tbaa !34
  %301 = extractelement <4 x float> %277, i64 1
  store float %301, ptr addrspace(3) %111, align 4, !tbaa !34
  %302 = extractelement <4 x float> %277, i64 2
  store float %302, ptr addrspace(3) %113, align 4, !tbaa !34
  %303 = extractelement <4 x float> %277, i64 3
  store float %303, ptr addrspace(3) %115, align 4, !tbaa !34
  br label %304

304:                                              ; preds = %294, %210
  %305 = phi <4 x float> [ %277, %294 ], [ %207, %210 ]
  %306 = phi <2 x i16> [ %215, %294 ], [ %17, %210 ]
  %307 = load i32, ptr addrspace(2) %103, align 4, !tbaa !33, !alias.scope !26, !noalias !29
  %308 = icmp eq i32 %307, 3
  br i1 %308, label %399, label %309

309:                                              ; preds = %304
  tail call void @air.wg.barrier(i32 2, i32 1) #3
  %310 = and i32 %102, 63
  %311 = icmp eq i32 %310, 0
  br i1 %311, label %312, label %399

312:                                              ; preds = %309
  %313 = lshr <2 x i16> %306, splat (i16 1)
  %314 = tail call <2 x i16> @air.max.u.v2i16(<2 x i16> %313, <2 x i16> splat (i16 1)) #2
  %315 = shufflevector <3 x i16> %1, <3 x i16> undef, <2 x i32> <i32 0, i32 1>
  %316 = lshr <2 x i16> %315, splat (i16 2)
  %317 = add <2 x i16> %314, splat (i16 -1)
  %318 = icmp eq <2 x i16> %316, %317
  %319 = extractelement <2 x i1> %318, i64 0
  br i1 %319, label %335, label %320

320:                                              ; preds = %312
  %321 = add nuw i32 %102, 4
  %322 = zext i32 %321 to i64
  %323 = getelementptr inbounds [64 x float], ptr addrspace(3) @_ZZ19generateCubeMipmapsjDv3_tN5metal11texturecubeIfLNS0_6accessE0EvEENS1_IfLS2_2EvEES4_S4_S4_RU11MTLconstantK12GenMipParamsE2sR, i64 0, i64 %322
  %324 = load float, ptr addrspace(3) %323, align 4, !tbaa !34
  %325 = insertelement <4 x float> undef, float %324, i64 0
  %326 = getelementptr inbounds [64 x float], ptr addrspace(3) @_ZZ19generateCubeMipmapsjDv3_tN5metal11texturecubeIfLNS0_6accessE0EvEENS1_IfLS2_2EvEES4_S4_S4_RU11MTLconstantK12GenMipParamsE2sG, i64 0, i64 %322
  %327 = load float, ptr addrspace(3) %326, align 4, !tbaa !34
  %328 = insertelement <4 x float> %325, float %327, i64 1
  %329 = getelementptr inbounds [64 x float], ptr addrspace(3) @_ZZ19generateCubeMipmapsjDv3_tN5metal11texturecubeIfLNS0_6accessE0EvEENS1_IfLS2_2EvEES4_S4_S4_RU11MTLconstantK12GenMipParamsE2sB, i64 0, i64 %322
  %330 = load float, ptr addrspace(3) %329, align 4, !tbaa !34
  %331 = insertelement <4 x float> %328, float %330, i64 2
  %332 = getelementptr inbounds [64 x float], ptr addrspace(3) @_ZZ19generateCubeMipmapsjDv3_tN5metal11texturecubeIfLNS0_6accessE0EvEENS1_IfLS2_2EvEES4_S4_S4_RU11MTLconstantK12GenMipParamsE2sA, i64 0, i64 %322
  %333 = load float, ptr addrspace(3) %332, align 4, !tbaa !34
  %334 = insertelement <4 x float> %331, float %333, i64 3
  br label %335

335:                                              ; preds = %320, %312
  %336 = phi <4 x float> [ %334, %320 ], [ %305, %312 ]
  %337 = extractelement <2 x i1> %318, i64 1
  br i1 %337, label %353, label %338

338:                                              ; preds = %335
  %339 = add nuw i32 %102, 32
  %340 = zext i32 %339 to i64
  %341 = getelementptr inbounds [64 x float], ptr addrspace(3) @_ZZ19generateCubeMipmapsjDv3_tN5metal11texturecubeIfLNS0_6accessE0EvEENS1_IfLS2_2EvEES4_S4_S4_RU11MTLconstantK12GenMipParamsE2sR, i64 0, i64 %340
  %342 = load float, ptr addrspace(3) %341, align 4, !tbaa !34
  %343 = insertelement <4 x float> undef, float %342, i64 0
  %344 = getelementptr inbounds [64 x float], ptr addrspace(3) @_ZZ19generateCubeMipmapsjDv3_tN5metal11texturecubeIfLNS0_6accessE0EvEENS1_IfLS2_2EvEES4_S4_S4_RU11MTLconstantK12GenMipParamsE2sG, i64 0, i64 %340
  %345 = load float, ptr addrspace(3) %344, align 4, !tbaa !34
  %346 = insertelement <4 x float> %343, float %345, i64 1
  %347 = getelementptr inbounds [64 x float], ptr addrspace(3) @_ZZ19generateCubeMipmapsjDv3_tN5metal11texturecubeIfLNS0_6accessE0EvEENS1_IfLS2_2EvEES4_S4_S4_RU11MTLconstantK12GenMipParamsE2sB, i64 0, i64 %340
  %348 = load float, ptr addrspace(3) %347, align 4, !tbaa !34
  %349 = insertelement <4 x float> %346, float %348, i64 2
  %350 = getelementptr inbounds [64 x float], ptr addrspace(3) @_ZZ19generateCubeMipmapsjDv3_tN5metal11texturecubeIfLNS0_6accessE0EvEENS1_IfLS2_2EvEES4_S4_S4_RU11MTLconstantK12GenMipParamsE2sA, i64 0, i64 %340
  %351 = load float, ptr addrspace(3) %350, align 4, !tbaa !34
  %352 = insertelement <4 x float> %349, float %351, i64 3
  br label %353

353:                                              ; preds = %338, %335
  %354 = phi <4 x float> [ %352, %338 ], [ %305, %335 ]
  %355 = or i1 %319, %337
  br i1 %355, label %371, label %356

356:                                              ; preds = %353
  %357 = add nuw i32 %102, 36
  %358 = zext i32 %357 to i64
  %359 = getelementptr inbounds [64 x float], ptr addrspace(3) @_ZZ19generateCubeMipmapsjDv3_tN5metal11texturecubeIfLNS0_6accessE0EvEENS1_IfLS2_2EvEES4_S4_S4_RU11MTLconstantK12GenMipParamsE2sR, i64 0, i64 %358
  %360 = load float, ptr addrspace(3) %359, align 4, !tbaa !34
  %361 = insertelement <4 x float> undef, float %360, i64 0
  %362 = getelementptr inbounds [64 x float], ptr addrspace(3) @_ZZ19generateCubeMipmapsjDv3_tN5metal11texturecubeIfLNS0_6accessE0EvEENS1_IfLS2_2EvEES4_S4_S4_RU11MTLconstantK12GenMipParamsE2sG, i64 0, i64 %358
  %363 = load float, ptr addrspace(3) %362, align 4, !tbaa !34
  %364 = insertelement <4 x float> %361, float %363, i64 1
  %365 = getelementptr inbounds [64 x float], ptr addrspace(3) @_ZZ19generateCubeMipmapsjDv3_tN5metal11texturecubeIfLNS0_6accessE0EvEENS1_IfLS2_2EvEES4_S4_S4_RU11MTLconstantK12GenMipParamsE2sB, i64 0, i64 %358
  %366 = load float, ptr addrspace(3) %365, align 4, !tbaa !34
  %367 = insertelement <4 x float> %364, float %366, i64 2
  %368 = getelementptr inbounds [64 x float], ptr addrspace(3) @_ZZ19generateCubeMipmapsjDv3_tN5metal11texturecubeIfLNS0_6accessE0EvEENS1_IfLS2_2EvEES4_S4_S4_RU11MTLconstantK12GenMipParamsE2sA, i64 0, i64 %358
  %369 = load float, ptr addrspace(3) %368, align 4, !tbaa !34
  %370 = insertelement <4 x float> %367, float %369, i64 3
  br label %371

371:                                              ; preds = %356, %353
  %372 = phi <4 x float> [ %370, %356 ], [ %336, %353 ]
  %373 = fadd fast <4 x float> %336, %305
  %374 = fadd fast <4 x float> %373, %354
  %375 = fadd fast <4 x float> %374, %372
  %376 = fmul fast <4 x float> %375, splat (float 2.500000e-01)
  %377 = getelementptr inbounds %struct.IndexConversionParams, ptr addrspace(2) %7, i64 0, i32 2
  %378 = load i8, ptr addrspace(2) %377, align 4, !tbaa !31, !range !32, !alias.scope !26, !noalias !29
  %379 = icmp eq i8 %378, 0
  br i1 %379, label %393, label %380

380:                                              ; preds = %371
  %381 = shufflevector <4 x float> %376, <4 x float> undef, <3 x i32> <i32 0, i32 1, i32 2>
  %382 = fmul fast <3 x float> %381, splat (float 0x3FB3D07220000000)
  %383 = fadd fast <3 x float> %381, splat (float 0x3FAC28F5C0000000)
  %384 = fmul fast <3 x float> %383, splat (float 0x3FEE54EDE0000000)
  %385 = tail call fast <3 x float> @air.fast_powr.v3f32(<3 x float> %384, <3 x float> splat (float 0x4003333340000000)) #2
  %386 = fcmp fast ole <3 x float> %381, splat (float 0x3FA4B5DCC0000000)
  %387 = tail call fast <3 x float> @air.convert.f.v3f32.u.v3i1(<3 x i1> %386) #2
  %388 = fsub fast <3 x float> %382, %385
  %389 = fmul fast <3 x float> %387, %388
  %390 = fadd fast <3 x float> %389, %385
  %391 = shufflevector <3 x float> %390, <3 x float> undef, <4 x i32> <i32 0, i32 1, i32 2, i32 poison>
  %392 = shufflevector <4 x float> %391, <4 x float> %376, <4 x i32> <i32 0, i32 1, i32 2, i32 7>
  br label %393

393:                                              ; preds = %380, %371
  %394 = phi <4 x float> [ %392, %380 ], [ %376, %371 ]
  %395 = lshr <2 x i16> %315, splat (i16 3)
  %396 = extractelement <3 x i16> %1, i64 2
  %397 = tail call <2 x i32> @air.convert.u.v2i32.u.v2i16(<2 x i16> %395) #2
  %398 = zext i16 %396 to i32
  tail call void @air.write_texture_cube.v4f32(ptr addrspace(1) nocapture %6, <2 x i32> %397, i32 %398, <4 x float> %394, i32 0, i32 2) #1, !alias.scope !29, !noalias !26
  br label %399

399:                                              ; preds = %393, %309, %304, %206, %100
  ret void
}

; Function Attrs: nounwind memory(argmem: readwrite)
declare void @air.write_texture_cube.v4f32(ptr addrspace(1) nocapture, <2 x i32>, i32, <4 x float>, i32, i32) local_unnamed_addr #1

; Function Attrs: nounwind memory(none)
declare <2 x i32> @air.convert.u.v2i32.u.v2i16(<2 x i16>) local_unnamed_addr #2

; Function Attrs: nounwind memory(none)
declare <3 x float> @air.convert.f.v3f32.u.v3i1(<3 x i1>) local_unnamed_addr #2

; Function Attrs: nounwind memory(none)
declare <3 x float> @air.fast_powr.v3f32(<3 x float>, <3 x float>) local_unnamed_addr #2

; Function Attrs: nounwind memory(none)
declare <2 x i16> @air.max.u.v2i16(<2 x i16>, <2 x i16>) local_unnamed_addr #2

; Function Attrs: convergent nounwind
declare void @air.wg.barrier(i32, i32) local_unnamed_addr #3

; Function Attrs: convergent nounwind memory(argmem: read)
declare <4 x float> @air.sample_texture_cube.v4f32(ptr addrspace(1) nocapture readonly, ptr addrspace(2) nocapture readonly, <3 x float>, i1, float, i32) local_unnamed_addr #4

; Function Attrs: nounwind memory(none)
declare float @air.convert.f.f32.u.i32(i32) local_unnamed_addr #2

; Function Attrs: nounwind memory(none)
declare <2 x float> @air.convert.f.v2f32.u.v2i16(<2 x i16>) local_unnamed_addr #2

; Function Attrs: nounwind memory(argmem: read)
declare i32 @air.get_height_texture_cube(ptr addrspace(1) nocapture readonly, i32) local_unnamed_addr #5

; Function Attrs: nounwind memory(argmem: read)
declare i32 @air.get_width_texture_cube(ptr addrspace(1) nocapture readonly, i32) local_unnamed_addr #5

attributes #0 = { convergent nounwind "approx-func-fp-math"="true" "frame-pointer"="all" "min-legal-vector-width"="128" "no-builtins" "no-infs-fp-math"="true" "no-nans-fp-math"="true" "no-signed-zeros-fp-math"="true" "no-trapping-math"="true" "stack-protector-buffer-size"="8" "unsafe-fp-math"="true" }
attributes #1 = { nounwind memory(argmem: readwrite) }
attributes #2 = { nounwind memory(none) }
attributes #3 = { convergent nounwind }
attributes #4 = { convergent nounwind memory(argmem: read) }
attributes #5 = { nounwind memory(argmem: read) }

!llvm.module.flags = !{!0}
!llvm.ident = !{!1}
!air.version = !{!2}
!air.language_version = !{!3}
!air.compile_options = !{!4, !5, !6}
!air.kernel = !{!7}
!air.sampler_states = !{!19}

!0 = !{i32 1, !"wchar_size", i32 4}
!1 = !{!"Apple metal version 32023.921 (metalfe-32023.921.6)"}
!2 = !{i32 2, i32 1, i32 0}
!3 = !{!"Metal", i32 2, i32 1, i32 0}
!4 = !{!"air.compile.denorms_disable"}
!5 = !{!"air.compile.fast_math_enable"}
!6 = !{!"air.compile.framebuffer_fetch_disable"}
!7 = !{ptr @generateCubeMipmaps, !8, !9}
!8 = !{}
!9 = !{!10, !11, !12, !13, !14, !15, !16, !17}
!10 = !{i32 0, !"air.thread_index_in_threadgroup", !"air.arg_type_name", !"uint", !"air.arg_name", !"lIndex"}
!11 = !{i32 1, !"air.thread_position_in_grid", !"air.arg_type_name", !"ushort3", !"air.arg_name", !"gIndices"}
!12 = !{i32 2, !"air.texture", !"air.location_index", i32 0, i32 1, !"air.sample", !"air.arg_type_name", !"texturecube<float, sample>", !"air.arg_name", !"srcTexture"}
!13 = !{i32 3, !"air.texture", !"air.location_index", i32 1, i32 1, !"air.write", !"air.arg_type_name", !"texturecube<float, write>", !"air.arg_name", !"dstMip1"}
!14 = !{i32 4, !"air.texture", !"air.location_index", i32 2, i32 1, !"air.write", !"air.arg_type_name", !"texturecube<float, write>", !"air.arg_name", !"dstMip2"}
!15 = !{i32 5, !"air.texture", !"air.location_index", i32 3, i32 1, !"air.write", !"air.arg_type_name", !"texturecube<float, write>", !"air.arg_name", !"dstMip3"}
!16 = !{i32 6, !"air.texture", !"air.location_index", i32 4, i32 1, !"air.write", !"air.arg_type_name", !"texturecube<float, write>", !"air.arg_name", !"dstMip4"}
!17 = !{i32 7, !"air.buffer", !"air.buffer_size", i32 12, !"air.location_index", i32 0, i32 1, !"air.read", !"air.struct_type_info", !18, !"air.arg_type_size", i32 12, !"air.arg_type_align_size", i32 4, !"air.arg_type_name", !"GenMipParams", !"air.arg_name", !"options"}
!18 = !{i32 0, i32 4, i32 0, !"uint", !"srcLevel", i32 4, i32 4, i32 0, !"uint", !"numMipLevelsToGen", i32 8, i32 1, i32 0, !"bool", !"sRGB"}
!19 = !{!"air.sampler_state", ptr addrspace(2) @__air_sampler_state}
!20 = !{!21, !22, i64 0}
!21 = !{!"_ZTS12GenMipParams", !22, i64 0, !22, i64 4, !25, i64 8}
!22 = !{!"int", !23, i64 0}
!23 = !{!"omnipotent char", !24, i64 0}
!24 = !{!"Simple C++ TBAA"}
!25 = !{!"bool", !23, i64 0}
!26 = !{!27}
!27 = distinct !{!27, !28, !"air-alias-scope-arg(7)"}
!28 = distinct !{!28, !"air-alias-scopes(generateCubeMipmaps)"}
!29 = !{!30}
!30 = distinct !{!30, !28, !"air-alias-scope-textures"}
!31 = !{!21, !25, i64 8}
!32 = !{i8 0, i8 2}
!33 = !{!21, !22, i64 4}
!34 = !{!35, !35, i64 0}
!35 = !{!"float", !23, i64 0}
