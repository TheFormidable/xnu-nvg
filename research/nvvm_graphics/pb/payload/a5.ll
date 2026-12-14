; pb53 (WebGL refusals, research/webgl/k1e.tgz): a3.ll with Brave/Graphite's refused fragment interface: location 0 a
; flat uint, location 1 a noperspective varying, and gl_FragCoord read on x, y, z and w (z and w through compares that
; never hold, so the words written stay a3's and the probe's check is unchanged). Same create info as s3 (no depth).
source_filename = "pb53/a5.metal"
target datalayout = "e-p:64:64:64-i1:8:8-i8:8:8-i16:16:16-i32:32:32-i64:64:64-f32:32:32-f64:64:64-v16:16:16-v24:32:32-v32:32:32-v48:64:64-v64:64:64-v96:128:128-v128:128:128-v192:256:256-v256:256:256-v512:512:512-v1024:1024:1024-n8:16:32"
target triple = "air64_v28-apple-macosx26.0.0"

define <{ <4 x float>, i32, <2 x float> }> @a5Vert(i32 noundef %vid) {
  %s = shl i32 %vid, 1
  %xi = and i32 %s, 2
  %yi = and i32 %vid, 2
  %x = uitofp i32 %xi to float
  %y = uitofp i32 %yi to float
  %uv0 = insertelement <2 x float> undef, float %x, i64 0
  %uv = insertelement <2 x float> %uv0, float %y, i64 1
  %px = fmul float %x, 2.0
  %py = fmul float %y, 2.0
  %qx = fsub float %px, 1.0
  %qy = fsub float %py, 1.0
  %p0 = insertelement <4 x float> <float poison, float poison, float 0.0, float 1.0>, float %qx, i64 0
  %p = insertelement <4 x float> %p0, float %qy, i64 1
  %r0 = insertvalue <{ <4 x float>, i32, <2 x float> }> undef, <4 x float> %p, 0
  %r1 = insertvalue <{ <4 x float>, i32, <2 x float> }> %r0, i32 1000007, 1
  %r = insertvalue <{ <4 x float>, i32, <2 x float> }> %r1, <2 x float> %uv, 2
  ret <{ <4 x float>, i32, <2 x float> }> %r
}

define i32 @a5Frag(<4 x float> %pos, i32 %k, <2 x float> %uv) {
  %fx = extractelement <4 x float> %pos, i64 0
  %fy = extractelement <4 x float> %pos, i64 1
  %x = fptoui float %fx to i32
  %y = fptoui float %fy to i32
  %y64 = mul i32 %y, 64
  %i = add i32 %x, %y64
  %i3 = mul i32 %i, 3
  %a = add i32 %i3, %k
  %b = sub i32 %a, 1000006
  %u = extractelement <2 x float> %uv, i64 0
  %c = fcmp olt float %u, -1.0
  %ci = zext i1 %c to i32
  %fz = extractelement <4 x float> %pos, i64 2
  %fw = extractelement <4 x float> %pos, i64 3
  %cz = fcmp olt float %fz, -1.0
  %cw = fcmp olt float %fw, -1.0
  %czw = or i1 %cz, %cw
  %czwi = zext i1 %czw to i32
  %o0 = add i32 %b, %ci
  %o = add i32 %o0, %czwi
  ret i32 %o
}

!llvm.module.flags = !{!0, !1}
!air.vertex = !{!10}
!air.fragment = !{!20}
!air.version = !{!30}
!air.language_version = !{!31}

!0 = !{i32 7, !"air.max_device_buffers", i32 31}
!1 = !{i32 7, !"air.max_textures", i32 128}
!10 = !{ptr @a5Vert, !11, !15}
!11 = !{!12, !14, !13}
!12 = !{!"air.position", !"air.arg_type_name", !"float4", !"air.arg_name", !"position"}
!13 = !{!"air.vertex_output", !"generated(2uvDv2_f)", !"air.arg_type_name", !"float2", !"air.arg_name", !"uv"}
!14 = !{!"air.vertex_output", !"generated(1kj)", !"air.arg_type_name", !"uint", !"air.arg_name", !"k"}
!15 = !{!16}
!16 = !{i32 0, !"air.vertex_id", !"air.arg_type_name", !"uint", !"air.arg_name", !"vid"}
!20 = !{ptr @a5Frag, !21, !23}
!21 = !{!22}
!22 = !{!"air.render_target", i32 0, i32 0, !"air.arg_type_name", !"uint", !"air.arg_name", !"o"}
!23 = !{!24, !26, !25}
!24 = !{i32 0, !"air.position", !"air.center", !"air.no_perspective", !"air.arg_type_name", !"float4", !"air.arg_name", !"position"}
!25 = !{i32 2, !"air.fragment_input", !"generated(2uvDv2_f)", !"air.center", !"air.no_perspective", !"air.arg_type_name", !"float2", !"air.arg_name", !"uv"}
!26 = !{i32 1, !"air.fragment_input", !"generated(1kj)", !"air.flat", !"air.arg_type_name", !"uint", !"air.arg_name", !"k"}
!30 = !{i32 2, i32 8, i32 0}
!31 = !{!"Metal", i32 3, i32 2, i32 0}
