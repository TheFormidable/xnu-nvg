#!/bin/bash
# tools/cuinit/rt-probe-run.sh TAG [SECONDS] : Stage 146 physical probe of the optional libcuda.so.1 module
# (build/test_rt_probe against this checkout's build/libnvg_vulkan.dylib). Under the guard of
# shader/nvvm_graphics/pb/guard.sh (WindowServer and the Xid and assert lines of the kernel log); any change is exit 10
# whatever the probe says. Results: tools/cuinit/runs/TAG/{probe.log,env.txt,features.txt}.
# Extra environment is passed through (NVG_PROBE_PHASES, NVG_LINK_TRACE=1, NVG_OPTIONAL_CUDA=0, ...).
set -u
export NVG_STDERR=1   # the runtime's own lines too, which it keeps out of a program's output (native/nvg_stderr.h)
X=$(cd "$(dirname "$0")/../.." && pwd)
T=${1:?tag}; S=${2:-120}
D=$X/tools/cuinit/runs/$T
[ -e "$D" ] && { echo "rt-probe-run.sh: $D exists"; exit 2; }
mkdir -p "$D" || exit 2
. "$X/shader/nvvm_graphics/pb/guard.sh"
P=$X/build/test_rt_probe; ICD=$X/build/libnvg_vulkan.dylib
{ echo "probe $(shasum -a256 "$P" | cut -c1-64)"; echo "icd $(shasum -a256 "$ICD" | cut -c1-64)"
  echo "abi $(shasum -a256 "$X/build/libnvg_abi.dylib" | cut -c1-64)"
  echo "optional manifest $(shasum -a256 "$X/build/nvg-optional-libcuda.manifest" | cut -c1-64)"
  echo "commit $(git -C "$X" rev-parse HEAD) $(git -C "$X" status --short | wc -l | tr -d ' ') dirty"
  env | grep -E '^NVG_' | sed 's/^/env /'; } > "$D/env.txt"
guard_begin "$D/env.txt"
cd "$D" || exit 2
"$X/tools/run_to.sh" "$S" ${NVG_RT_PROBE_WRAP:+"$NVG_RT_PROBE_WRAP"} "$P" "$ICD" > "$D/probe.log" 2>&1
rc=$?
echo "rc $rc" >> "$D/env.txt"
python3 "$X/tools/cuinit/decode_probe_features.py" "$D/probe.log" > "$D/features.txt" 2>&1 || true
echo "rc=$rc"
guard_end "$D/env.txt"; guard=$?
grep -E '^(OPTIONAL|RT_PROBE|RAYS|NVX|NVG_OPTIONAL|vkCreateDevice|build sizes|ray-query|PTX)' "$D/probe.log" | cut -c1-400
[ $guard = 10 ] && exit 10
exit $rc
