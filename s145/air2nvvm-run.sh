#!/bin/bash
# s145/air2nvvm-run.sh TAG SECONDS [--variants "V ..."] [--splice LIST] [--rules FILE] [MetalTest args...]
# (the three options stand for AIR2NVVM_VARIANTS, NVG_AIR2NVVM_SPLICE and NVG_AIR2NVVM_RULES, which still work; an
# option wins over the variable), e.g. s145/air2nvvm-run.sh n19 900 --variants n19l --splice state,local,layout --tests-only
#
# The AIR -> NVVM SOLID research path on the RTX 5050, through s145/metaltest-run.sh unchanged, in three MetalTest
# runs (each with its own WindowServer and NVRM counter check):
#   TAG-capture  NVG_LINK_INTERPOSE with no map: every shader compiles as today; the hook saves, per compile, the
#                driver's own GLVC (real dp / glvlo / cgopts / records), the SPIR-V, the req/creq words and the NVuc
#   TAG-compute  the same, with integerOracle, atomicOracle and specialize compiled from air2nvvm's GLVC instead,
#                matched by the exact SPIR-V (research/nvvm_graphics/interpose/compute.map); the strict oracles decide
#   TAG-all      all seven kernels of the payload (all.map)
# AIR2NVVM_VARIANTS picks the runs (default "capture compute all"); any other name runs with interpose/<name>.map,
# e.g. AIR2NVVM_VARIANTS="group all" (group.map: groupOracle alone). NVG_AIR2NVVM_SPLICE and NVG_AIR2NVVM_RULES pass
# through to the hook (interpose/air2nvvm_hook.c); the rules default to interpose/rules-n9.txt.
# The hook never writes the vendor image and never falls back: a GLVC that does not deserialize or compile is a
# failed pipeline. MetalTest's identity carries "interpose":{path, sha256}, so these runs are marked experimental.
# Results: s145/runs/TAG-*/ (as metaltest-run.sh) plus air2nvvm/ (capture) and air2nvvm-summary.txt.
set -u
X=$(cd "$(dirname "$0")/.." && pwd)
T=${1:?tag}; S=${2:?seconds}; shift 2
rest=()
while [ $# -gt 0 ]; do
  case $1 in
    --variants) AIR2NVVM_VARIANTS=${2:?--variants needs a value}; shift 2 ;;
    --variants=*) AIR2NVVM_VARIANTS=${1#*=}; shift ;;
    --splice) export NVG_AIR2NVVM_SPLICE=${2:?--splice needs a value}; shift 2 ;;
    --splice=*) export NVG_AIR2NVVM_SPLICE=${1#*=}; shift ;;
    --rules) export NVG_AIR2NVVM_RULES=${2:?--rules needs a value}; shift 2 ;;
    --rules=*) export NVG_AIR2NVVM_RULES=${1#*=}; shift ;;
    *) rest+=("$1"); shift ;;
  esac
done
set -- ${rest[@]+"${rest[@]}"}
I=$X/research/nvvm_graphics/interpose
bash "$I/build_macos.sh" || exit 2
H=$X/build/libair2nvvm_hook.dylib
# rules for NVG_AIR2NVVM_SPLICE=...,layout (record words from the pipeline layout instead of the driver's GLVC)
export NVG_AIR2NVVM_RULES=${NVG_AIR2NVVM_RULES:-$I/rules-n9.txt}
mkmap() { sed "s#@/#$I/payload/#" "$I/$1" > "$2"; }
rc_all=0
# AIR2NVVM_VARIANTS picks the runs (default all three). metaltest-run.sh exits 10 when a run changed WindowServer, raised
# any NVRM fault counter or left a plugin fault report; every later variant is then skipped and this script exits 10.
stop=""
for v in ${AIR2NVVM_VARIANTS:-capture compute all}; do
  [ $v = capture ] || [ -f "$I/$v.map" ] || { echo "air2nvvm-run: no $I/$v.map"; exit 2; }
  if [ -n "$stop" ]; then
    echo "== $T-$v SKIPPED: $stop" | tee -a "$X/s145/runs/$T-air2nvvm-summary.txt"; continue; fi
  D=$X/s145/runs/$T-$v
  mkdir -p "$X/s145/runs/.air2nvvm-$T-$v"; C=$X/s145/runs/.air2nvvm-$T-$v
  M=""
  if [ $v != capture ]; then mkmap $v.map "$C/map.txt"; M=$C/map.txt; fi
  echo "== $T-$v"
  # NVIDIA's on-disk shader cache is pointed at a directory of this run only, so a substituted NVuc can never be
  # served to a later ordinary run (and a cached one cannot hide a compile from the hook)
  __GL_SHADER_DISK_CACHE=0 __GL_SHADER_DISK_CACHE_PATH=$C/glcache \
  NVG_LINK_INTERPOSE=$H NVG_AIR2NVVM_DIR=$C NVG_AIR2NVVM_MAP=$M NVG_INPROC_QUIET= \
    bash "$X/s145/metaltest-run.sh" "$T-$v" "$S" "$@"
  rc=$?; [ $rc = 0 ] || [ $rc_all = 10 ] || rc_all=$rc
  [ $rc = 10 ] && stop="the guard failed in $T-$v (see $T-$v/env.txt)"
  [ -d "$D" ] && mv "$C" "$D/air2nvvm"
  { echo "run $T-$v rc=$rc"
    grep -h "AIR2NVVM \(SUBSTITUTE\|interposed\|map\)" "$D/run.log" 2>/dev/null
    grep -c "AIR2NVVM lower" "$D/run.log" 2>/dev/null | sed 's/^/lowerings /'
    grep -h '"interpose"' "$D/report.json" 2>/dev/null | head -1
  } >> "$X/s145/runs/$T-air2nvvm-summary.txt"
done
cat "$X/s145/runs/$T-air2nvvm-summary.txt"
exit $rc_all
