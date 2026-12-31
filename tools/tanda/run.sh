#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-only
# tools/tanda/run.sh OUT [--larga] [NN ...]: the NN-*.sh checks (all of them, or only those whose number is given), in order.
# Quick by default; --larga (NVG_TANDA_LARGA=1) runs the long versions: 3 min window, every GL switch, every clip.
# 45-mtl-ws watches WindowServer doing nothing itself, so in a run with other checks it watches WHILE they run
# (started once 10 and 20 are done: 20 sleeps the display). Same window and same thresholds. Other work can only raise
# WindowServer's CPU and memory, so a PASS holds; a FAIL is measured again alone, at rest, and that is the verdict (a
# WindowServer restart is never measured again). Writes OUT/progreso.txt, OUT/checks.txt and OUT/resumen.txt; exit 0 = TODO BIEN.
set -u
export NVG_STDERR=1   # the runtime's own lines too, which it keeps out of a program's output (native/nvg_stderr.h)
S=${NVG_TANDA_DIR:-$(cd "$(dirname "$0")" && pwd)}
R=${1:?carpeta de resultados}; shift
if [ "${1:-}" = --larga ]; then export NVG_TANDA_LARGA=1; shift; fi
mkdir -p "$R" || exit 2; R=$(cd "$R" && pwd)
list=()
for t in "$S"/[0-9]*.sh; do
  [ -x "$t" ] || continue
  n=$(basename "$t" .sh)
  if [ $# -gt 0 ]; then
    want=0; for w in "$@"; do case "$n" in "$w"|"$w"-*) want=1;; esac; done
    [ $want = 1 ] || continue
  fi
  list+=("$t")
done
[ ${#list[@]} -gt 0 ] || { echo "run.sh: ninguna comprobación ($*)"; exit 2; }

# the Xid count before anything runs: 30-acc blames this pass only for the ones that appear during it
NVG_TANDA_XID0=0
# shellcheck disable=SC1091
[ -f "$S/lib-ioreg.sh" ] && NVG_TANDA_XID0=$(set -- "$R"; . "$S/lib-ioreg.sh"; num "$(ior XnuNvgRM | grep '"xnvg-xid"')" count)
export NVG_TANDA_XID0

stage() {   # script, output folder name
  mkdir -p "$R/$2"; echo "== $2 $(date +%H:%M:%S)" >> "$R/progreso.txt"; echo "== $2"
  local t0=$SECONDS
  "$1" "$R/$2" > "$R/$2/out.txt" 2>&1
  echo "== $2 fin $((SECONDS - t0)) s" >> "$R/progreso.txt"
  grep -E '^CHECK ' "$R/$2/out.txt" || true
}
bg=; bgpid=
for t in "${list[@]}"; do [ "$(basename "$t")" = 45-mtl-ws.sh ] && [ ${#list[@]} -gt 1 ] && bg=$t; done
start_bg() {
  mkdir -p "$R/45-mtl-ws"; echo "== 45-mtl-ws $(date +%H:%M:%S) (en paralelo)" >> "$R/progreso.txt"
  ( t0=$SECONDS; rm -f "$R/45-mtl-ws/stop"; NVG_TANDA_STOP="$R/45-mtl-ws/stop" "$bg" "$R/45-mtl-ws"; echo "== 45-mtl-ws fin $((SECONDS - t0)) s" >> "$R/progreso.txt" ) > "$R/45-mtl-ws/out.txt" 2>&1 & bgpid=$!
}
for t in "${list[@]}"; do
  [ "$t" = "$bg" ] && continue
  n=$(basename "$t" .sh)
  if [ -n "$bg" ] && [ -z "$bgpid" ]; then case "$n" in [01]*|2*) ;; *) start_bg ;; esac; fi
  stage "$t" "$n"
done
if [ -n "$bg" ]; then
  [ -n "$bgpid" ] || start_bg
  : > "$R/45-mtl-ws/stop"; echo "== esperando a 45-mtl-ws"; wait "$bgpid"
  if grep -q '^CHECK FAIL .*umbral' "$R/45-mtl-ws/out.txt"; then
    echo "== 45-mtl-ws: se repite en reposo"
    mv "$R/45-mtl-ws/out.txt" "$R/45-mtl-ws/en-paralelo.txt"
    NVG_TANDA_LARGA=1 stage "$bg" 45-mtl-ws   # a quick FAIL is confirmed with the long window
  else
    grep -E '^CHECK ' "$R/45-mtl-ws/out.txt" || true
  fi
fi

: > "$R/checks.txt"
for t in "${list[@]}"; do grep -h '^CHECK ' "$R/$(basename "$t" .sh)/out.txt" >> "$R/checks.txt" 2>/dev/null; done
# the status is the 2nd field (CHECK PASS|FAIL|SKIP ...): a SKIP whose detail says FAIL is still a SKIP
st() { awk -v s="$1" '$2 == s' "$R/checks.txt"; }
{ echo "RESUMEN: $(st PASS | wc -l | tr -d ' ') PASS, $(st FAIL | wc -l | tr -d ' ') FAIL, $(st SKIP | wc -l | tr -d ' ') SKIP -> $R/checks.txt"
  echo "TIEMPO: $SECONDS s$([ "${NVG_TANDA_LARGA:-0}" = 1 ] && echo ' (larga)')"
  st FAIL
  if [ -z "$(st FAIL)" ] && [ -n "$(st PASS)" ]; then echo "RESULTADO: TODO BIEN"; else echo "RESULTADO: $(st FAIL | wc -l | tr -d ' ') FALLOS (arriba)"; fi; } | tee "$R/resumen.txt"
grep -q '^RESULTADO: TODO BIEN' "$R/resumen.txt"   # exit 1 on any FAIL, or if nothing passed
