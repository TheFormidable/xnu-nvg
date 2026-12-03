#!/bin/bash
# s145/air2nvvm-run.sh TAG SECONDS [MetalTest args...]
#
# The AIR -> NVVM SOLID research path on the RTX 5050, through s145/metaltest-run.sh unchanged, in three MetalTest
# runs (each with its own WindowServer and NVRM counter check):
#   TAG-capture  NVG_LINK_INTERPOSE with no map: every shader compiles as today; the hook saves, per compile, the
#                driver's own GLVC (real dp / glvlo / cgopts / records), the SPIR-V, the req/creq words and the NVuc
#   TAG-compute  the same, with integerOracle, atomicOracle and specialize compiled from air2nvvm's GLVC instead,
#                matched by the exact SPIR-V (research/nvvm_graphics/interpose/compute.map); the strict oracles decide
#   TAG-all      all seven kernels of the payload (all.map)
# AIR2NVVM_VARIANTS picks the runs (default "capture compute all"); any other name runs with interpose/<name>.map,
# e.g. AIR2NVVM_VARIANTS="group all" (group.map: groupOracle alone).
# The hook never writes the vendor image and never falls back: a GLVC that does not deserialize or compile is a
# failed pipeline. MetalTest's identity carries "interpose":{path, sha256}, so these runs are marked experimental.
# Results: s145/runs/TAG-*/ (as metaltest-run.sh) plus air2nvvm/ (capture) and air2nvvm-summary.txt.
set -u
X=$(cd "$(dirname "$0")/.." && pwd)
T=${1:?tag}; S=${2:?seconds}; shift 2
I=$X/research/nvvm_graphics/interpose
bash "$I/build_macos.sh" || exit 2
H=$X/build/libair2nvvm_hook.dylib
mkmap() { sed "s#@/#$I/payload/#" "$I/$1" > "$2"; }
rc_all=0
# AIR2NVVM_VARIANTS picks the runs (default all three); once a non-capture run raised the NVRM Xid count, later variants are skipped
xid() { sysctl -n debug.nvrm_xid_count 2>/dev/null || echo 0; }
xid0=""
for v in ${AIR2NVVM_VARIANTS:-capture compute all}; do
  [ $v = capture ] || [ -f "$I/$v.map" ] || { echo "air2nvvm-run: no $I/$v.map"; exit 2; }
  if [ $v != capture ] && [ -n "$xid0" ] && [ "$(xid)" != "$xid0" ]; then
    echo "== $T-$v SKIPPED: Xid count moved $xid0 -> $(xid) during an earlier run" | tee -a "$X/s145/runs/$T-air2nvvm-summary.txt"; continue; fi
  [ $v != capture ] && [ -z "$xid0" ] && xid0=$(xid)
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
  rc=$?; [ $rc = 0 ] || rc_all=$rc
  [ -d "$D" ] && mv "$C" "$D/air2nvvm"
  { echo "run $T-$v rc=$rc"
    grep -h "AIR2NVVM \(SUBSTITUTE\|interposed\|map\)" "$D/run.log" 2>/dev/null
    grep -c "AIR2NVVM lower" "$D/run.log" 2>/dev/null | sed 's/^/lowerings /'
    grep -h '"interpose"' "$D/report.json" 2>/dev/null | head -1
  } >> "$X/s145/runs/$T-air2nvvm-summary.txt"
done
cat "$X/s145/runs/$T-air2nvvm-summary.txt"
exit $rc_all
