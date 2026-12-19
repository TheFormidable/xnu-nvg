#!/bin/sh
# libair2nvvm (air2nvvm_api.h) against the command: every case of check_glvc_writer.sh (the interposer payload's shaders
# with their command lines, pb31's meshes, the object and payload functions), with and without --opt 2, translated by
# air2nvvm_translate twice in one process from the AIR in memory; the bitcode, GLVC and reflection must be the
# command's byte for byte, and the structured reflection (air2nvvm_info) the JSON's (tools/reflect_info.py). Cloud only; no NVIDIA library.
# usage: check_air2nvvm_lib.sh <air2nvvm command> [llvm-config]
set -eu
A=$1; LC=${2:-${LLVM_CONFIG:-llvm-config-18}}
here=$(cd "$(dirname "$0")" && pwd); R=$(cd "$here/.." && pwd)
t=$(mktemp -d); trap 'rm -rf "$t"' EXIT
TPL="$R/air2nvvm/templates"; DPT="$R/interpose/dp-templates"
LLVM_CONFIG=$LC sh "$R/air2nvvm/build.sh" --lib "$t"
cc -std=c11 -O1 -Wall -Wextra -Werror -I"$R/air2nvvm" -c "$R/air2nvvm/test_lib.c" -o "$t/test_lib.o"
c++ "$t/test_lib.o" "$t/libair2nvvm.a" -o "$t/test_lib" $($LC --ldflags) -lLLVM-$($LC --version | cut -d. -f1)
python3 -I - "$R/interpose/payload/manifest.json" > "$t/cases" <<'PY'
import json, shlex, sys
for r in json.load(open(sys.argv[1])):
    if r.get('status') != 'ok':
        continue
    a = shlex.split(r['air2nvvm'])[1:]
    i = a.index('-o'); del a[i:i + 2]
    i = a.index('--reflect'); del a[i:i + 2]
    print(r['glvc'][:-5], ' '.join(['metaltest/' + a[0]] + a[1:]))
PY
echo "tv metaltest/tess.ll --entry tessVert --link generated(5colorDv4_f)=0" >> "$t/cases"
echo "tvxy metaltest/tess_xy.ll --entry tessVert --link generated(5colorDv4_f)=0" >> "$t/cases"
echo "mt metaltest/mesh.ll --entry meshTriangle --local-size 4,1,1 --link generated(5colorDv4_f)=0" >> "$t/cases"
echo "obj metal-src/meshobj.air --entry objectMain --local-size 2,1,1" >> "$t/cases"
echo "mpl metal-src/meshobj.air --entry meshPayload --local-size 4,1,1" >> "$t/cases"
n=0; bad=0; tw=0
while read -r name args; do
    set -f; set -- $args; set +f
    src=$R/air2nvvm/fixtures/$1; shift
    for opt in "" 2; do
        o="$t/$name$opt"
        "$A" "$src" "$@" -o "$o.c.bc" --reflect "$o.c.json" --glvc "$o.c.glvc" --templates "$TPL" --dp-templates "$DPT" ${opt:+--opt $opt}
        if ! "$t/test_lib" "$src" "$o.l" "$@" --templates "$TPL" --dp-templates "$DPT" ${opt:+--opt $opt} 2> "$o.err"; then
            bad=$((bad+1)); echo "FAIL $name${opt:+ --opt $opt}: $(tail -1 "$o.err")"; continue; fi
        n=$((n+1))
        for x in bc json glvc; do
            cmp -s "$o.c.$x" "$o.l.$x" || { bad=$((bad+1)); echo "FAIL $name${opt:+ --opt $opt}: .$x differs"; }
        done
        python3 -I "$here/reflect_info.py" "$o.c.json" > "$o.c.info"
        cmp -s "$o.c.info" "$o.l.info" || { bad=$((bad+1)); echo "FAIL $name${opt:+ --opt $opt}: info $(cat "$o.l.info") vs $(cat "$o.c.info")"; }
        tw=$((tw + $(grep -c ' twin ' "$o.l.info" || true)))
    done
done < "$t/cases"
# a refusal: the library's message is the command's
"$A" "$R/air2nvvm/fixtures/metal-src/meshobj.air" --entry objectMain -o "$t/x.bc" 2> "$t/c.err" && { echo "FAIL: the command did not refuse"; bad=$((bad+1)); }
"$t/test_lib" "$R/air2nvvm/fixtures/metal-src/meshobj.air" "$t/x" --entry objectMain 2> "$t/l.err" && { echo "FAIL: the library did not refuse"; bad=$((bad+1)); }
[ "$(sed 's/^air2nvvm: //' "$t/c.err")" = "$(sed 's/^air2nvvm: //' "$t/l.err")" ] || { echo "FAIL: refusals differ: $(cat "$t/c.err") / $(cat "$t/l.err")"; bad=$((bad+1)); }
# the evaluation stage's live control point reads: all four components of the corner interpolation, two when only x and y are kept
grep -q ' patch 2 4 0:4:15$' "$t/tv.l.info" && grep -q ' patch 2 4 0:4:3$' "$t/tvxy.l.info" || { echo "FAIL: patch reads: $(cat "$t/tv.l.info") / $(cat "$t/tvxy.l.info")"; bad=$((bad+1)); }
# several threads at once (PA3: NVGMetal with NVG_COMPILE_PARALLEL=1): every result the same as the lone translation
cc -std=c11 -O1 -Wall -Wextra -Werror -pthread -I"$R/air2nvvm" -c "$R/air2nvvm/test_threads.c" -o "$t/test_threads.o"
c++ "$t/test_threads.o" "$t/libair2nvvm.a" -o "$t/test_threads" $($LC --ldflags) -lLLVM-$($LC --version | cut -d. -f1) -lpthread
F=$R/air2nvvm/fixtures
"$t/test_threads" "$TPL" "$DPT" "$F/metaltest/core.air" integerOracle 64,1,1 "$F/metaltest/core.air" floatOracle 64,1,1 \
    "$F/metaltest/simd.air" simdOracle 64,1,1 "$F/metal-src/meshobj.air" objectMain 2,1,1 "$F/metal-src/meshobj.air" meshPayload 4,1,1 \
    || { echo "FAIL: translations on several threads differ from the lone ones"; bad=$((bad+1)); }
echo "check_air2nvvm_lib: $n translations (x2 in one process each, $tw with a fragment twin), $bad differ"
[ "$bad" = 0 ]
