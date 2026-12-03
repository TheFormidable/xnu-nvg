; Original AIR fixture (not Apple bytes), AIR 2.8 metadata contract as observed by Stela.
; Metal source equivalent:
;   struct V { float4 pos [[position]]; float4 color [[user(color)]]; };
;   vertex V tri(uint vid [[vertex_id]]) { ... }
target datalayout = "e-p:64:64:64-i1:8:8-i8:8:8-i16:16:16-i32:32:32-i64:64:64-f32:32:32-f64:64:64-v16:16:16-v24:32:32-v32:32:32-v48:64:64-v64:64:64-v96:128:128-v128:128:128-v192:256:256-v256:256:256-v512:512:512-v1024:1024:1024-n8:16:32"
target triple = "air64_v28-apple-macosx26.0.0"

define <{ <4 x float>, <4 x float> }> @tri(i32 %vid) {
  %b0 = and i32 %vid, 1
  %b1 = lshr i32 %vid, 1
  %x0 = uitofp i32 %b0 to float
  %y0 = uitofp i32 %b1 to float
  %x = call fast float @air.fast_fma.f32(float %x0, float 2.0, float -1.0)
  %y = call fast float @air.fast_fma.f32(float %y0, float 2.0, float -1.0)
  %p0 = insertelement <4 x float> <float 0.0, float 0.0, float 0.0, float 1.0>, float %x, i32 0
  %p1 = insertelement <4 x float> %p0, float %y, i32 1
  %c0 = insertelement <4 x float> <float 0.0, float 0.0, float 1.0, float 1.0>, float %x0, i32 0
  %c1 = insertelement <4 x float> %c0, float %y0, i32 1
  %r0 = insertvalue <{ <4 x float>, <4 x float> }> undef, <4 x float> %p1, 0
  %r1 = insertvalue <{ <4 x float>, <4 x float> }> %r0, <4 x float> %c1, 1
  ret <{ <4 x float>, <4 x float> }> %r1
}
declare float @air.fast_fma.f32(float, float, float)

!air.vertex = !{!0}
!air.version = !{!9}
!0 = !{ptr @tri, !1, !2}
!1 = !{!10, !11}
!10 = !{!"air.position", !"air.arg_type_name", !"float4", !"air.arg_name", !"pos"}
!11 = !{!"air.vertex_output", !"user(color)", !"air.arg_type_name", !"float4", !"air.arg_name", !"color"}
!2 = !{!20}
!20 = !{i32 0, !"air.vertex_id", !"air.arg_type_name", !"uint", !"air.arg_name", !"vid"}
!9 = !{i32 2, i32 8, i32 0}
