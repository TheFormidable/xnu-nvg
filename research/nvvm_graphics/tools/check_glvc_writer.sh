#!/bin/sh
# air2nvvm --glvc against the Python writers it replaces (air2glvc.py + dp_template.py apply): byte for byte, for every
# shader of the interposer payload (interpose/payload/manifest.json, the command line each was translated with) and
# pb31's two mesh functions, with and without --opt 2. Cloud only (Python); no NVIDIA library.
# usage: check_glvc_writer.sh <air2nvvm>
set -eu
A=$1
here=$(cd "$(dirname "$0")" && pwd); R=$(cd "$here/.." && pwd)
t=$(mktemp -d); trap 'rm -rf "$t"' EXIT
TPL="$R/air2nvvm/templates"; DPT="$R/interpose/dp-templates"
python3 -I - "$R/interpose/payload/manifest.json" > "$t/cases" <<'PY'
import json, shlex, sys
for r in json.load(open(sys.argv[1])):
    if r.get('status') != 'ok':
        continue
    a = shlex.split(r['air2nvvm'])[1:]
    i = a.index('-o'); del a[i:i + 2]
    i = a.index('--reflect'); del a[i:i + 2]
    print(r['model'], r['glvc'][:-5], ' '.join(['metaltest/' + a[0]] + a[1:]))
PY
echo "5268 mt metaltest/mesh.ll --entry meshTriangle --local-size 4,1,1 --link generated(5colorDv4_f)=0" >> "$t/cases"
echo "5268 mt2 ../../pb/payload/mesh/mt2.ll --entry meshThreads --local-size 4,1,1 --link generated(5colorDv4_f)=0" >> "$t/cases"
echo "5267 obj metal-src/meshobj.air --entry objectMain --local-size 2,1,1" >> "$t/cases"
echo "5268 mpl metal-src/meshobj.air --entry meshPayload --local-size 4,1,1" >> "$t/cases"
n=0; bad=0
while read -r model name args; do
    set -f; set -- $args; set +f
    src=$1; shift
    for opt in "" 2; do
        o="$t/$name$opt"
        "$A" "$R/air2nvvm/fixtures/$src" "$@" -o "$o.bc" --reflect "$o.json" --glvc "$o.c.glvc" --templates "$TPL" \
            --dp-templates "$DPT" ${opt:+--opt $opt} 2>"$o.err" || { echo "FAIL $name: air2nvvm: $(tail -1 "$o.err")"; bad=$((bad+1)); continue; }
        python3 -I "$here/air2glvc.py" "$o.bc" "$o.json" "$o.raw.glvc" --templates "$TPL" ${opt:+--opt $opt}
        python3 -I "$here/dp_template.py" apply "$DPT" "$o.raw.glvc" "$model" "$o.py.glvc"
        n=$((n+1))
        if ! cmp -s "$o.c.glvc" "$o.py.glvc"; then bad=$((bad+1)); echo "FAIL $name${opt:+ --opt $opt}: $(cmp "$o.c.glvc" "$o.py.glvc" 2>&1 | head -1)"; fi
    done
done < "$t/cases"
echo "check_glvc_writer: $n GLVCs, $bad differ"
[ "$bad" = 0 ]
