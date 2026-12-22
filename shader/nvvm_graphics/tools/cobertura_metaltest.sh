#!/bin/sh
# Coverage of AIR->NVVM over every entry of fixtures/metaltest (Apple's compiler, metal 32023.883), CPU only:
#   air2nvvm -> air2glvc.py -> NVIDIA GLVDeserializeGLVC + GLVCompileNVVMIRToUCode (620.70.06, sm_120) -> NVuc
# One line per entry: OK, T0 (air2nvvm refused), G0 (GLVC writer), C0 (NVIDIA compiler). Visible functions
# ([[visible]]) are not entries: they compile linked into their caller (--visible), which is listed.
# Options as NVGMetal compiles (--heap-index raw, function constants at their default, varyings linked by name).
# usage: cobertura_metaltest.sh <air2nvvm> <probe_stages> <lib dir> <out dir>    (last line: "TOTAL ok/n")
set -u
A=$1; P=$2; L=$3; O=$4; D=$(cd "$(dirname "$0")/../air2nvvm" && pwd); T=$D/../tools
mkdir -p "$O"; ok=0; n=0
for ll in "$D"/fixtures/metaltest/*.ll; do m=$(basename "${ll%.ll}"); f=$D/fixtures/metaltest/$m.air; [ -f "$f" ] || continue
  vf=; for id in $(sed -n 's/^!air\.visible = !{\(.*\)}/\1/p' "$ll" | tr -d '!,'); do
    vf=$vf${vf:+,}$(grep -E "^!$id = " "$ll" | grep -oE '@[A-Za-z_0-9]+' | head -1 | tr -d @); done
  for e in $(grep -oE '^define [^@]*@[A-Za-z_0-9]+' "$ll" | sed 's/.*@//'); do
    b=$O/$m.$e
    r=$("$A" "$f" --entry "$e" -o "$b.bc" --reflect "$b.json" --local-size 32,1,1 --link-auto --fc-default --heap-index raw ${vf:+--visible "$vf"} 2>&1)
    case "$r" in *"no AIR entry"*|*"visible functions are not"*) continue;; esac
    n=$((n+1))
    [ -f "$b.bc" ] || { echo "T0 $m:$e $(echo "$r" | tail -1 | cut -c1-160)"; continue; }
    python3 -I "$T/air2glvc.py" "$b.bc" "$b.json" "$b.glvc" > "$b.g.log" 2>&1 || { echo "G0 $m:$e $(tail -1 "$b.g.log" | cut -c1-160)"; continue; }
    rm -f "$b.nvuc"; NOTRACE=1 STAGES=reload,compile GLVCIN="$b.glvc" UCOUT="$b.nvuc" "$P" "$L" 3 > "$b.log" 2>&1
    if [ -s "$b.nvuc" ]; then ok=$((ok+1)); echo "OK $m:$e"; else echo "C0 $m:$e $(grep -i -m1 'error\|fail' "$b.log" | cut -c1-160)"; fi
  done
done
echo "TOTAL $ok/$n"
