# tools/tanda/lib-probes.sh: shared by 40-air.sh and 46-mtl-rechazos.sh (sourced). The NVGMetal GPU probes
# (metal/frontal/tools/nvgmetal_*.m) as build_macos.sh leaves them next to the bundle it builds, run against the INSTALLED
# bundle with a timeout; one CHECK line per probe section (fila = row of docs/AUDITORIA-REFERENCIA.md).
X=$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)
B=${NVGMETAL_BUNDLE:-/Library/GPUBundles/NVGMetal.bundle}
to() { local s=$1; shift; perl -e 'alarm shift; exec @ARGV' "$s" "$@"; }   # macOS timeout: rc 142 = hung
chk() { echo "CHECK $1 $2 $3 — $4"; }
# the probes' folder: NVG_TANDA_PROBES, else the build folder whose NVGMetal.bundle is the INSTALLED one (probes built for
# another NVIDIA release are refused by the device: reinicio15's tanda took reinicio14's), else the newest one that has
# nvgmetal_render + its metallib
probes_dir() {
  [ -n "${NVG_TANDA_PROBES:-}" ] && { echo "$NVG_TANDA_PROBES"; return; }
  local all f d
  all=$(ls -td "$X"/build/*/nvgmetal_render "$X"/build/*/*/nvgmetal_render 2>/dev/null)
  for f in $all; do d=${f%/*}
    [ -f "$d/nvgmetal_render.metallib" ] && cmp -s "$d/NVGMetal.bundle/Contents/MacOS/NVGMetal" "$B/Contents/MacOS/NVGMetal" && { echo "$d"; return; }; done
  for f in $all; do [ -f "${f%/*}/nvgmetal_render.metallib" ] && { echo "${f%/*}"; return; }; done
}
P=$(probes_dir)
# run_probe NAME SECONDS [ENV=V ...]: P/nvgmetal_NAME B P/nvgmetal_NAME.metallib > R/NAME[.tag].log; echo its rc
run_probe() {
  local n=$1 t=$2 tag=$3; shift 3
  local log=$R/$n${tag:+.$tag}.log
  env "$@" perl -e 'alarm shift; exec @ARGV' "$t" "$P/nvgmetal_$n" "$B" "$P/nvgmetal_$n.metallib" > "$log" 2>&1
  echo $? > "$log.rc"
}
# section LOG COMP FILA PATTERN [PASS-REGEX]: FAIL if a "FAIL <PATTERN>" line, SKIP if "PATTERN: skipped" or the probe never
# reached it, PASS if the section printed its result (PASS-REGEX, default "^PATTERN") and nothing failed
section() {
  local log=$1 c=$2 f=$3 pat=$4 okre=${5:-"^$4"}
  local rc; rc=$(cat "$log.rc" 2>/dev/null || echo ?)
  local fl; fl=$(grep -a "^FAIL .*$pat" "$log" | head -2 | tr '\n' ';' | cut -c1-200)
  local sk; sk=$(grep -a "^$pat.*skipped" "$log" | head -1 | cut -c1-200)
  local res; res=$(grep -aE "$okre" "$log" | grep -av "^FAIL\|^pipeline " | tail -1 | cut -c1-200)
  if [ -n "$fl" ]; then chk FAIL $c $f "$pat: $fl"
  elif [ -n "$sk" ]; then chk SKIP $c $f "$sk"
  elif [ -n "$res" ]; then chk PASS $c $f "$pat: $res"
  elif [ "$rc" = 142 ]; then chk FAIL $c $f "$pat: probe hung (rc 142) before this section"
  else chk SKIP $c $f "$pat: not reached (rc $rc; $(grep -a '^NVGMETAL_' "$log" | tail -1 | cut -c1-120))"; fi
}
probes_ok() {
  [ -d "$B" ] || { chk SKIP ${1:-MTL} bundle "$B does not exist"; return 1; }
  [ -n "$P" ] && [ -x "$P/nvgmetal_render" ] || { chk SKIP ${1:-MTL} probes "no nvgmetal_* probes under build/ (metal/frontal/build_macos.sh leaves them next to the bundle; NVG_TANDA_PROBES=DIR)"; return 1; }
  return 0
}
