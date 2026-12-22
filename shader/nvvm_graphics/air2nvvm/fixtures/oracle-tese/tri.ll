target datalayout = "e-p:64:64:64-i1:8:8-i8:8:8-i16:16:16-i32:32:32-i64:64:64-f32:32:32-f64:64:64-v16:16:16-v24:32:32-v32:32:32-v48:64:64-v64:64:64-v96:128:128-v128:128:128-v192:256:256-v256:256:256-v512:512:512-v1024:1024:1024-n8:16:32"
target triple = "air64_v28-apple-macosx26.0.0"

%struct._patch_control_point_t = type opaque

define <{ <4 x float>, <4 x float> }> @triVert(%struct._patch_control_point_t* %0, <3 x float> noundef %1, i32 noundef %2) local_unnamed_addr #1 {
  %a = tail call { <4 x float> } @_Z12ControlPoint.MTL_CONTROL_POINT_FN(i32 0, %struct._patch_control_point_t* %0)
  %a0 = extractvalue { <4 x float> } %a, 0
  %b = tail call { <4 x float> } @_Z12ControlPoint.MTL_CONTROL_POINT_FN(i32 1, %struct._patch_control_point_t* %0)
  %b0 = extractvalue { <4 x float> } %b, 0
  %c = tail call { <4 x float> } @_Z12ControlPoint.MTL_CONTROL_POINT_FN(i32 2, %struct._patch_control_point_t* %0)
  %c0 = extractvalue { <4 x float> } %c, 0
  %x = shufflevector <3 x float> %1, <3 x float> undef, <4 x i32> zeroinitializer
  %y = shufflevector <3 x float> %1, <3 x float> undef, <4 x i32> <i32 1, i32 1, i32 1, i32 1>
  %z = shufflevector <3 x float> %1, <3 x float> undef, <4 x i32> <i32 2, i32 2, i32 2, i32 2>
  %m0 = fmul fast <4 x float> %a0, %x
  %m1 = fmul fast <4 x float> %b0, %y
  %s0 = fadd fast <4 x float> %m0, %m1
  %m2 = fmul fast <4 x float> %c0, %z
  %pos = fadd fast <4 x float> %s0, %m2
  %pf = sitofp i32 %2 to float
  %col3 = shufflevector <3 x float> %1, <3 x float> undef, <4 x i32> <i32 0, i32 1, i32 2, i32 undef>
  %col = insertelement <4 x float> %col3, float %pf, i32 3
  %r0 = insertvalue <{ <4 x float>, <4 x float> }> undef, <4 x float> %pos, 0
  %r1 = insertvalue <{ <4 x float>, <4 x float> }> %r0, <4 x float> %col, 1
  ret <{ <4 x float>, <4 x float> }> %r1
}

declare { <4 x float> } @_Z12ControlPoint.MTL_CONTROL_POINT_FN(i32, %struct._patch_control_point_t*) local_unnamed_addr #2 section "air.externally_defined"

attributes #1 = { convergent mustprogress nofree nounwind readonly willreturn }
attributes #2 = { convergent mustprogress nofree nounwind readonly willreturn }

!air.vertex = !{!15}
!air.version = !{!35}

!15 = !{<{ <4 x float>, <4 x float> }> (%struct._patch_control_point_t*, <3 x float>, i32)* @triVert, !16, !19, !24}
!16 = !{!17, !18}
!17 = !{!"air.position", !"air.arg_type_name", !"float4", !"air.arg_name", !"position"}
!18 = !{!"air.vertex_output", !"generated(5colorDv4_f)", !"air.arg_type_name", !"float4", !"air.arg_name", !"color"}
!19 = !{!20, !23, !26}
!20 = !{i32 0, !"air.patch_control_point_input", !21, !22}
!21 = !{!"air.patch_control_point_function", { <4 x float> } (i32, %struct._patch_control_point_t*)* @_Z12ControlPoint.MTL_CONTROL_POINT_FN}
!22 = !{!"air.location_index", i32 0, i32 1, !"air.arg_type_name", !"float4", !"air.arg_name", !"position"}
!23 = !{i32 1, !"air.position_in_patch", !"air.arg_type_name", !"float3", !"air.arg_name", !"b"}
!26 = !{i32 2, !"air.patch_id", !"air.arg_type_name", !"uint", !"air.arg_name", !"pid"}
!24 = !{!"air.patch", !"triangle", !"air.patch_control_point", i32 3}
!35 = !{i32 2, i32 8, i32 0}
