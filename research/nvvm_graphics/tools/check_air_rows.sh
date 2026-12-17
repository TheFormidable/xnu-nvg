#!/bin/sh
# Rows of docs/COMPORTAMIENTOS-REFERENCIA.md (area AIR) on air2nvvm: each entry of fixtures/metal-src/air_rows.ll must
# translate, and its NVVM must show the lowering the row asks for (the values themselves need the GPU; the math
# precision is ulp/'s CPU probe and mathlib/test_math). Cloud only; no NVIDIA library.
# usage: check_air_rows.sh <air2nvvm command>      (last line: "AIR_ROWS PASS" or "AIR_ROWS FAIL n")
set -u
A=$1
here=$(cd "$(dirname "$0")" && pwd); R=$(cd "$here/.." && pwd)
F=$R/air2nvvm/fixtures/metal-src/air_rows.ll
t=$(mktemp -d); trap 'rm -rf "$t"' EXIT
bad=0
ok() { echo "ok: $1"; }
no() { echo "FAIL: $1"; bad=$((bad+1)); }
run() {   # entry row -> $t/<entry>.ll, .json
    if "$A" "$F" --entry "$1" -o "$t/$1.ll" --reflect "$t/$1.json" --local-size 32,1,1 --link-auto > "$t/$1.err" 2>&1; then return 0; fi
    no "$2 $1 refused: $(tail -1 "$t/$1.err")"; return 1
}
has() { grep -q -- "$2" "$t/$1.ll"; }
cnt() { grep -c -- "$2" "$t/$1.ll"; }

if run rowMath AIR-004/005; then
    has rowMath '@air\.' && no "AIR-004/005 rowMath: an air.* call is left" || ok "AIR-004/005 sinpi/cospi/tanpi/asinh/acosh/atanh (+fast, half, vector) translated"
fi
if run rowSincos AIR-006; then
    has rowSincos '@air\.' && no "AIR-006 rowSincos: an air.* call is left" || ok "AIR-006 sincos (+fast, vector) translated"
fi
if run rowDistance AIR-007; then
    has rowDistance '@air\.' && no "AIR-007 rowDistance: an air.* call is left" || ok "AIR-007 distance (+fast, half) translated"
    # distance(a, b) is length(a - b): the difference of the operands, then the square root of its dot with itself
    # (4 square roots: distance, length, fast distance, half distance)
    [ "$(cnt rowDistance 'call [fast ]*[a-z]* @llvm.sqrt')" -eq 4 ] && has rowDistance 'fsub <3 x float> %a' && \
        ok "AIR-007 distance(a,b) = length(a-b)" || no "AIR-007 distance(a,b) is not length(a-b)"
fi
if run rowRateMap AIR-001; then
    python3 -I - "$t/rowRateMap.ll" <<'PY' && ok "AIR-001 map_*_coordinates return their input" || no "AIR-001 the coordinate is not stored unchanged"
import re, sys
s = open(sys.argv[1]).read()
if '@air.' in s: sys.exit(1)
st = re.findall(r'store <2 x float> (%[\w.]+)', s)
ld = set(re.findall(r'(%[\w.]+) = load <2 x float>', s))
sys.exit(0 if st and all(v in ld for v in st) else 1)
PY
fi
if run rowGatherCompare AIR-002; then
    [ "$(cnt rowGatherCompare 'call <4 x float> @llvm.nvvm.tex.gather.compare.v4f32')" -ge 1 ] && \
    [ "$(cnt rowGatherCompare 'call <4 x float> @llvm.nvvm.tex.gather.compare.offset.v4f32')" -ge 1 ] && \
        ok "AIR-002 gather_compare: tex.gather.compare with and without offset" || no "AIR-002 gather_compare is not a tex.gather.compare"
fi
if run rowReadDepth AIR-003; then
    [ "$(cnt rowReadDepth 'call <4 x float> @llvm.nvvm.tex.load.v4f32')" -eq 3 ] && \
        ok "AIR-003 read_depth_2d/_array/_ms: three texel loads" || no "AIR-003 read of a depth texture is not a texel load"
fi
if run rowEmptyAsm C-107; then
    has rowEmptyAsm 'asm' && no "C-107 the empty asm is left" || ok "C-107 empty inline asm dropped (tied value passed through)"
fi
run rowMemset C-143 && ok "C-143 memset of a local struct"
run rowHelperBuffer C-125 && ok "C-125 device buffer passed to a helper"
if run rowTextureArray C-112; then
    python3 -I - "$t/rowTextureArray.json" <<'PY' && ok "C-112 array<texture2d, 4>: slots 0..3 bound, each index its texture" || no "C-112 the texture array does not bind slots 0..3"
import json, sys
j = json.load(open(sys.argv[1]))
res = j.get('resources', j.get('bindings', []))
slots = sorted(r.get('slot') for r in res if r.get('kind') in ('texture', 'image', 'texheap'))
sys.exit(0 if slots == [0, 1, 2, 3] else 1)
PY
fi
if run rowBranchSample C-060; then
    has rowBranchSample 'tex.fetch' && ok "C-060 sample in a branch kept" || no "C-060 the sample in a branch was dropped"
fi
if run rowConstexprSampler C-113; then
    python3 -I - "$t/rowConstexprSampler.json" <<'PY' && ok "C-113 constexpr samplers as i64 / {i64, i64}: state words kept" || no "C-113 a constexpr sampler lost its state words"
import json, sys
w = sorted(tuple(r['words']) for r in json.load(open(sys.argv[1]))['resources'] if r['kind'] == 'sampler')
sys.exit(0 if w == [(34901797601020489, 7), (34901797601028681, 0)] else 1)
PY
fi
if run rowEeveeBits C-158; then
    has rowEeveeBits '@air\.' && no "C-158 an air.* call is left" || ok "C-158 image atomic in an out-of-line helper in a loop, simd_is_first"
fi
if run rowIntOps AIR-008; then
    has rowIntOps '@air\.' && no "AIR-008 an air.* call is left" || ok "AIR-008 mad_hi, max3/min3/median3 of integers"
fi
if run rowQuadCount AIR-012; then
    # 32 threads (--local-size 32,1,1): (32 + 3) >> 2 = 8 quadgroups, folded or computed from the workgroup size
    grep -q 'store i32 8,\|lshr i32 %.*, 2' "$t/rowQuadCount.ll" && ok "AIR-012 quadgroups_per_threadgroup" || no "AIR-012 quadgroups_per_threadgroup is not ceil(n/4)"
fi
if run rowSimdRotate AIR-009; then
    # every rotate / and_fill is a shfl.idx at a computed lane (and_fill: data and filling, then a select): 4 rotates,
    # 4 and_fill of a float, one of a half4 (4 lanes x 2), one rotate of a uint
    if has rowSimdRotate '@air\.'; then no "AIR-009 an air.* call is left"
    elif [ "$(cnt rowSimdRotate 'call {.*} @llvm.nvvm.shfl.idx.i32p')" -eq 21 ]; then ok "AIR-009 shuffle_rotate_up/down, shuffle_and_fill_up/down (simd, quad)"
    else no "AIR-009 rotate/and_fill are not shfl.idx at a computed lane"; fi
fi
if run rowPack AIR-017; then
    # the formulas on the CPU (ulp/cpu_exec.py: only the ABI glue is replaced), every word against the formats
    "$A" "$F" --entry rowPack -o "$t/rowPack.bc" --local-size 32,1,1 --link-auto > /dev/null 2>&1 && \
    python3 -I "$R/ulp/cpu_exec.py" "$t/rowPack.bc" rowPack "$t/rowPack.o" && \
    clang-18 -O1 -o "$t/pack" "$R/air2nvvm/fixtures/metal-src/air_rows_pack.c" "$t/rowPack.o" -lm && "$t/pack" > "$t/pack.out" && \
        ok "AIR-017 unpack rgb10a2/rg11b10f/rgb9e5, pack rgb10a2: $(tail -1 "$t/pack.out")" || no "AIR-017 pack/unpack: $(tail -3 "$t/pack.out" 2>/dev/null)"
fi
if run rowBf16 AIR-018; then
    # the conversions on the CPU (ulp/cpu_exec.py), each against the nearest bfloat to the exact value
    if has rowBf16 '@air\.'; then no "AIR-018 an air.* call is left"
    elif "$A" "$F" --entry rowBf16 -o "$t/rowBf16.bc" --local-size 32,1,1 --link-auto > /dev/null 2>&1 && \
         python3 -I "$R/ulp/cpu_exec.py" "$t/rowBf16.bc" rowBf16 "$t/rowBf16.o" && \
         clang-18 -O1 -o "$t/bf16" "$R/air2nvvm/fixtures/metal-src/air_rows_bf16.c" "$t/rowBf16.o" -lm && "$t/bf16" > "$t/bf16.out"; then
        ok "AIR-018 float/half/int <-> bfloat, nearest even: $(tail -1 "$t/bf16.out")"
    else no "AIR-018 bfloat conversions: $(tail -3 "$t/bf16.out" 2>/dev/null)"; fi
fi
if run rowAsyncCopy AIR-011; then
    # the copies on the CPU (ulp/cpu_exec.py), against their definitions
    if has rowAsyncCopy '@air\.'; then no "AIR-011 an air.* call is left"
    elif "$A" "$F" --entry rowAsyncCopy -o "$t/rowAsyncCopy.bc" --local-size 64,1,1 --link-auto > /dev/null 2>&1 && \
         python3 -I "$R/ulp/cpu_exec.py" "$t/rowAsyncCopy.bc" rowAsyncCopy "$t/rowAsyncCopy.o" && \
         clang-18 -O1 -o "$t/acopy" "$R/air2nvvm/fixtures/metal-src/air_rows_acopy.c" "$t/rowAsyncCopy.o" && "$t/acopy" > "$t/acopy.out"; then
        ok "AIR-011 simdgroup async_copy 1d/2d (clamp to zero / edge), wait, null events: $(tail -1 "$t/acopy.out")"
    else no "AIR-011 async_copy: $(tail -3 "$t/acopy.out" 2>/dev/null)"; fi
fi
if run rowStructVec C-061; then
    # the float3 of a scalar array keeps its 4-byte alignment (a 16-byte vector access would read the wrong bytes)
    grep -q 'load <3 x float>, ptr addrspace(1) .*, align 4$' "$t/rowStructVec.ll" && ok "C-061 float3 from a struct's float array: one load, align 4" || \
        no "C-061 the float3 load lost its 4-byte alignment"
fi
if run rowTgScalar C-064; then
    # on the CPU (ulp/cpu_exec.py): scalar indexing of a float4 threadgroup array, pointer comparisons by offset
    if "$A" "$F" --entry rowTgScalar -o "$t/rowTgScalar.bc" --local-size 16,1,1 --link-auto > /dev/null 2>&1 && \
       python3 -I "$R/ulp/cpu_exec.py" "$t/rowTgScalar.bc" rowTgScalar "$t/rowTgScalar.o" && \
       clang-18 -O1 -o "$t/tg" "$R/air2nvvm/fixtures/metal-src/air_rows_tg.c" "$t/rowTgScalar.o" && "$t/tg" > "$t/tg.out"; then
        ok "C-064 threadgroup float4 array indexed as scalars, select of pointers compared: $(tail -1 "$t/tg.out")"
    else no "C-064 threadgroup scalar indexing / pointer compare: $(tail -3 "$t/tg.out" 2>/dev/null)"; fi
fi
if run rowTgAtomicNoIndex C-087; then
    grep -q 'nv.glv.atomic_p3_i' "$t/rowTgAtomicNoIndex.ll" && ok "C-087 atomic on threadgroup atomic_int a[1] with no index" || \
        no "C-087 the atomic on a[1] is not a threadgroup atomic"
fi
# C-127: debug information (its own module: its llvm.dbg.cu is module-wide)
if "$A" "$R/air2nvvm/fixtures/metal-src/air_rows_dbg.ll" --entry rowDebug -o "$t/rowDebug.ll" --local-size 32,1,1 --link-auto > "$t/rowDebug.err" 2>&1; then
    grep -q '!dbg\|!DI\|llvm\.dbg' "$t/rowDebug.ll" && no "C-127 debug information left in the NVVM" || ok "C-127 debug information (-g, -gline-tables-only) dropped"
else no "C-127 rowDebug refused: $(head -1 "$t/rowDebug.err")"; fi
# C-137: translation time bounded on a large kernel (8000 blocks, 88k lines: 8 s before, quadratic in the calls)
python3 -I "$R/air2nvvm/fixtures/metal-src/air_rows_big.py" 8000 "$F" > "$t/big.ll"
s0=$(date +%s%N)
if "$A" "$t/big.ll" --entry big -o "$t/big.bc" --local-size 32,1,1 --link-auto > "$t/big.err" 2>&1; then
    ms=$(( ($(date +%s%N) - s0) / 1000000 ))
    [ $ms -lt 5000 ] && ok "C-137 a kernel of 8000 library calls translates in $ms ms (< 5 s)" || no "C-137 a kernel of 8000 library calls took $ms ms"
else no "C-137 big kernel refused: $(head -1 "$t/big.err")"; fi
[ $bad = 0 ] && echo "AIR_ROWS PASS" || echo "AIR_ROWS FAIL $bad"
[ $bad = 0 ]
