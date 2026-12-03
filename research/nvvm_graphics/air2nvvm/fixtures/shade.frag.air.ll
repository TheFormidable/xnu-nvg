; Original AIR fixture. Metal source equivalent:
;   fragment float4 shade(float4 c [[user(color)]], uint id [[user(id), flat]]) {
;     float l = saturate(sqrt(dot(c.xyz, c.xyz)));
;     return float4(c.xyz * l, fract(float(id) * 0.5)); }
target datalayout = "e-p:64:64:64-i1:8:8-i8:8:8-i16:16:16-i32:32:32-i64:64:64-f32:32:32-f64:64:64-v16:16:16-v24:32:32-v32:32:32-v48:64:64-v64:64:64-v96:128:128-v128:128:128-v192:256:256-v256:256:256-v512:512:512-v1024:1024:1024-n8:16:32"
target triple = "air64_v28-apple-macosx26.0.0"

define <4 x float> @shade(<4 x float> %c, i32 %id) {
  %xyz = shufflevector <4 x float> %c, <4 x float> poison, <3 x i32> <i32 0, i32 1, i32 2>
  %d = call fast float @air.dot.v3f32(<3 x float> %xyz, <3 x float> %xyz)
  %s = call fast float @air.fast_sqrt.f32(float %d)
  %l = call fast float @air.fast_saturate.f32(float %s)
  %li = insertelement <3 x float> poison, float %l, i32 0
  %ls = shufflevector <3 x float> %li, <3 x float> poison, <3 x i32> zeroinitializer
  %m = fmul fast <3 x float> %xyz, %ls
  %f = uitofp i32 %id to float
  %h = fmul fast float %f, 0.5
  %a = call fast float @air.fast_fract.f32(float %h)
  %o3 = shufflevector <3 x float> %m, <3 x float> poison, <4 x i32> <i32 0, i32 1, i32 2, i32 undef>
  %o = insertelement <4 x float> %o3, float %a, i32 3
  ret <4 x float> %o
}
declare float @air.dot.v3f32(<3 x float>, <3 x float>)
declare float @air.fast_sqrt.f32(float)
declare float @air.fast_saturate.f32(float)
declare float @air.fast_fract.f32(float)

!air.fragment = !{!0}
!0 = !{ptr @shade, !1, !2}
!1 = !{!10}
!10 = !{!"air.render_target", i32 0, i32 0, !"air.arg_type_name", !"float4", !"air.arg_name", !"out"}
!2 = !{!20, !21}
!20 = !{i32 0, !"air.fragment_input", !"user(color)", !"air.center", !"air.perspective", !"air.arg_type_name", !"float4", !"air.arg_name", !"c"}
!21 = !{i32 1, !"air.fragment_input", !"user(id)", !"air.flat", !"air.arg_type_name", !"uint", !"air.arg_name", !"id"}
