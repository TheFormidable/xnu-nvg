#!/bin/bash
# Every card generation NVIDIA's 620.85.02 drives, without the card: NVGMetal's shader plan (ws_pipelines: air2nvvm,
# NVIDIA's own compiler, the S3 state and blob) for the compute capabilities of the RTX 20/GTX 16 (7.5), 30 (8.6) and
# 40 (8.9), against the RTX 50's (12.0, the templates' card), over
#   - ws_ops.py: each Metal math, conversion and integer operation alone, in a fragment, a kernel and a vertex function;
#   - every function of every *.metallib under the given directories (macOS's own: /System/Library on the Mac).
# PASS: no generation refuses what the RTX 50's plan takes. The compiler of a generation that gives no NVuc, or a
# section we refuse, is a FAIL of ours, not of the card: the plan must write what that compiler takes.
# usage: test_generaciones.sh <ws_pipelines binary> <NVIDIA lib dir|libnvg_vulkan.dylib> <metallib dir>...
#   GEN_CC="7.5 8.6 8.9"  the generations; GEN_JOBS (4); GEN_OUT (a new temporary dir); LLVM_AS and LLVM_DIS
# Prints one line "GENERACIONES PASS ..." and exits 0, or "GENERACIONES FAIL ..." with what was refused, and exits 1.
set -uo pipefail
[ $# -ge 3 ] || { echo "usage: $0 <ws_pipelines> <NVIDIA lib dir> <metallib dir>..." >&2; exit 2; }
B=$1; L=$2; shift 2
here=$(cd "$(dirname "$0")" && pwd); X=$(cd "$here/../.." && pwd); R=$X/shader/nvvm_graphics
CCS=${GEN_CC:-7.5 8.6 8.9}; J=${GEN_JOBS:-4}
export NVG_COMPILE_TIMEOUT=${NVG_COMPILE_TIMEOUT:-300}   # a loaded machine is slow, never a refusal
O=${GEN_OUT:-$(mktemp -d "${TMPDIR:-/tmp}/generaciones.XXXXXX")}; mkdir -p "$O"
export WS_FUNCS_CACHE=${WS_FUNCS_CACHE:-$O/funcs.json}   # llvm-dis once for every generation
tool() { for c in ${1}-20 ${1}-19 ${1}-18 $1 /opt/local/libexec/llvm-20/bin/$1 /opt/local/libexec/llvm-19/bin/$1; do command -v "$c" >/dev/null && { echo "$c"; return; }; done; }
AS=${LLVM_AS:-$(tool llvm-as)}; export LLVM_DIS=${LLVM_DIS:-$(tool llvm-dis)}
[ -n "$AS" ] && [ -n "$LLVM_DIS" ] || { echo "GENERACIONES FAIL no llvm-as/llvm-dis (LLVM_AS, LLVM_DIS)"; exit 1; }
RUN=("$B" run "$L" "$R/air2nvvm/templates" "$R/interpose/dp-templates" "$X/metal/frontal/compute-layout" "$X/metal/frontal/graphics-layout")

# 1. the operations; a compiler that traps takes its ws_pipelines with it: the job is a FAIL (CRASH), the rest goes on
python3 -I "$here/ws_ops.py" "$O/ops" "$AS" >/dev/null || { echo "GENERACIONES FAIL ws_ops.py"; exit 1; }
ops() {   # <cc|base> <out>
  local c=$1 o=$2 n d=0; : > "$o"; n=$(wc -l < "$O/ops/jobs")
  while [ $d -lt $n ]; do
    tail -n +$((d + 1)) "$O/ops/jobs" > "$o.jobs"
    if [ "$c" = base ]; then "${RUN[@]}" < "$o.jobs" >> "$o" 2>/dev/null; else WSP_CC=$c "${RUN[@]}" < "$o.jobs" >> "$o" 2>/dev/null; fi
    d=$(wc -l < "$o")
    [ $d -lt $n ] && { printf '%s\tFAIL\tCRASH\n' "$(sed -n "$((d + 1))p" "$O/ops/jobs" | cut -f2)" >> "$o"; d=$((d + 1)); }
  done
  rm -f "$o.jobs"
}
# 2. the system's libraries, each its own (ws_pipelines.py WS_PIPELINES_ALL), from one directory of links
mkdir -p "$O/ml"
for d in "$@"; do
  find -L "$d" -name '*.metallib' -type f 2>/dev/null
done | python3 -I -c '
import os, sys   # one link per real file: a framework reached by Versions/A and Versions/Current is one library
seen = set()
for p in sorted(l.rstrip("\n") for l in sys.stdin):
    q = os.path.realpath(p)
    if q not in seen: seen.add(q); print(p)' | while IFS= read -r f; do ln -sf "$f" "$O/ml/$(echo "${f#/}" | tr '/ ' '__')"
done
nml=$(ls "$O/ml" | wc -l | tr -d ' ')
sys() {   # <cc|base> <out dir>
  if [ "$1" = base ]; then WS_PIPELINES_ALL=1 python3 -I "$here/ws_pipelines.py" "$B" "$L" "$O/ml" "$2" "$J" > "$2.log" 2>&1
  else WSP_CC=$1 WS_PIPELINES_ALL=1 python3 -I "$here/ws_pipelines.py" "$B" "$L" "$O/ml" "$2" "$J" > "$2.log" 2>&1; fi
}
for c in base $CCS; do
  ops "$c" "$O/ops.$c.tsv"
  [ "$nml" -gt 0 ] && sys "$c" "$O/sys.$c"
done
# 3. what the RTX 50 takes and a generation does not
python3 -I - "$O" "$CCS" <<'PY'
import os, sys
O, ccs = sys.argv[1], sys.argv[2].split()
def ops(c):
    r = {}
    for l in open('%s/ops.%s.tsv' % (O, c)):
        f = l.rstrip('\n').split('\t')
        if len(f) >= 2: r[f[0]] = (f[1], ' '.join(f[2:]))
    return r
def sysr(c):
    p = '%s/sys.%s/results.tsv' % (O, c); r = {}
    if not os.path.exists(p): return r
    for l in open(p):
        f = l.rstrip('\n').split('\t')
        if len(f) >= 4: r[tuple(f[:3])] = (f[3], ' '.join(f[4:]))
    return r
bo, bs = ops('base'), sysr('base')
bad, total = [], 0
for c in ccs:
    go, gs = ops(c), sysr(c)
    for base, gen, what in ((bo, go, 'op'), (bs, gs, 'metallib')):
        for k, (st, det) in base.items():
            if st != 'OK': continue
            total += 1
            g = gen.get(k, ('MISSING', ''))
            if g[0] != 'OK': bad.append('%s cc %s %s: %s %s' % (what, c, '/'.join(k) if isinstance(k, tuple) else k, g[0], g[1][:160]))
n50 = sum(1 for v in bo.values() if v[0] == 'OK') + sum(1 for v in bs.values() if v[0] == 'OK')
open(O + '/rechazos.txt', 'w').write('\n'.join(bad) + '\n')
if bad:
    print('GENERACIONES FAIL %d refused of %d (cc %s; the RTX 50 takes %d); %s/rechazos.txt' % (len(bad), total, ' '.join(ccs), n50, O))
    for b in bad[:40]: print('  ' + b)
    sys.exit(1)
print('GENERACIONES PASS cc %s: all %d that the RTX 50 takes (%d ops, %d metallib jobs); %s' % (' '.join(ccs), n50, len(bo), len(bs), O))
PY
