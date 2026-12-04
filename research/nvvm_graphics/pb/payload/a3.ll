; pb25: hand-written AIR of a Metal vertex/fragment pair with g3.vert/g3.frag's interface (two varyings: uv, a float2
; with perspective interpolation, and k, a flat uint), for S3 graphics end to end: air2nvvm -> air2glvc -> NVIDIA's
; compiler on the CPU -> nvg_s3_blob graphics blobs; keys donated on the GPU with the twin of a3Frag's live reads.
; a3Vert: a fullscreen triangle, k = 1000007. a3Frag: (x + 64*y)*3 + k - 1000006 (+1 if uv.x < -1, never): the words
; g.frag writes, through both varyings, with k too large for any other shader of the probe to give the same.
source_filename = "pb25/a3.metal"
target datalayout = "e-p:64:64:64-i1:8:8-i8:8:8-i16:16:16-i32:32:32-i64:64:64-f32:32:32-f64:64:64-v16:16:16-v24:32:32-v32:32:32-v48:64:64-v64:64:64-v96:128:128-v128:128:128-v192:256:256-v256:256:256-v512:512:512-v1024:1024:1024-n8:16:32"
target triple = "air64_v28-apple-macosx26.0.0"

define <{ <4 x float>, <2 x float>, i32 }> @a3Vert(i32 noundef %vid) {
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
  %r0 = insertvalue <{ <4 x float>, <2 x float>, i32 }> undef, <4 x float> %p, 0
  %r1 = insertvalue <{ <4 x float>, <2 x float>, i32 }> %r0, <2 x float> %uv, 1
  %r = insertvalue <{ <4 x float>, <2 x float>, i32 }> %r1, i32 1000007, 2
  ret <{ <4 x float>, <2 x float>, i32 }> %r
}

define i32 @a3Frag(<4 x float> %pos, <2 x float> %uv, i32 %k) {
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
  %o = add i32 %b, %ci
  ret i32 %o
}

!llvm.module.flags = !{!0, !1}
!air.vertex = !{!10}
!air.fragment = !{!20}
!air.version = !{!30}
!air.language_version = !{!31}

!0 = !{i32 7, !"air.max_device_buffers", i32 31}
!1 = !{i32 7, !"air.max_textures", i32 128}
!10 = !{ptr @a3Vert, !11, !15}
!11 = !{!12, !13, !14}
!12 = !{!"air.position", !"air.arg_type_name", !"float4", !"air.arg_name", !"position"}
!13 = !{!"air.vertex_output", !"generated(2uvDv2_f)", !"air.arg_type_name", !"float2", !"air.arg_name", !"uv"}
!14 = !{!"air.vertex_output", !"generated(1kj)", !"air.arg_type_name", !"uint", !"air.arg_name", !"k"}
!15 = !{!16}
!16 = !{i32 0, !"air.vertex_id", !"air.arg_type_name", !"uint", !"air.arg_name", !"vid"}
!20 = !{ptr @a3Frag, !21, !23}
!21 = !{!22}
!22 = !{!"air.render_target", i32 0, i32 0, !"air.arg_type_name", !"uint", !"air.arg_name", !"o"}
!23 = !{!24, !25, !26}
!24 = !{i32 0, !"air.position", !"air.center", !"air.no_perspective", !"air.arg_type_name", !"float4", !"air.arg_name", !"position"}
!25 = !{i32 1, !"air.fragment_input", !"generated(2uvDv2_f)", !"air.center", !"air.perspective", !"air.arg_type_name", !"float2", !"air.arg_name", !"uv"}
!26 = !{i32 2, !"air.fragment_input", !"generated(1kj)", !"air.flat", !"air.arg_type_name", !"uint", !"air.arg_name", !"k"}
!30 = !{i32 2, i32 8, i32 0}
!31 = !{!"Metal", i32 3, i32 2, i32 0}
