#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# NVIDIA's compiler gives no NVuc for llvm.rint/llvm.round in the stages before the rasteriser (src/passes.cpp,
# expandRounding): the vertex module must come out without them; fragment keeps them. CPU only.
# test_vertex_round.sh AIR2NVVM
set -eu
bin=$1; f=$(dirname "$0")/fixtures/metaltest/core.ll; o=$(mktemp -d); trap 'rm -rf "$o"' EXIT
awk '/define .*@testVert\(/ { v = 1 }
     v && /%13 = insertelement/ { print "  %p = call i32 @air.pack.unorm4x8.v4f32(<4 x float> %11)\n  %b = bitcast i32 %p to float\n  %q = call float @air.rint.f32(float %b)\n  %w = call float @air.round.f32(float %q)\n  %vr = fadd float %w, %12" ; sub(/<4 x float> %11, float 1.000000e\+00/, "<4 x float> %11, float %vr"); v = 0 }
     { print }
     END { print "declare i32 @air.pack.unorm4x8.v4f32(<4 x float>)\ndeclare float @air.rint.f32(float)" }' "$f" > "$o/v.ll"
"$bin" "$o/v.ll" --entry testVert --local-size 64,1,1 -o "$o/out.ll" --reflect "$o/v.json"
grep -q 'call float @llvm.trunc.f32' "$o/out.ll"
if grep -E 'call .*@llvm\.(rint|round|roundeven|nearbyint)\.' "$o/out.ll"; then echo "FAIL: a rounding intrinsic left in a vertex shader"; exit 1; fi
echo "test_vertex_round: PASS"
