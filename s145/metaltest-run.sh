#!/bin/bash
# s145/metaltest-run.sh TAG SECONDS [MetalTest args...]
#
# Stage 145: MetalTest as an ordinary Metal process on NVIDIA's proprietary backend. Nothing is installed: the
# development NVMTLDriver (NVMTL_PLUGIN, default ~/nvg-metal/plugin-dev/NVMTLDriver) is put in a bundle of its own
# whose other files link to a round-31 installed bundle (INST: Info.plist, Resources, air-runtime, the AIR -> SPIR-V
# translator), and MetalTest loads it with --nvmtl-plugin under --require-nvidia-proprietary with xnu-nvg's in-process
# facade (build/libnvg_vulkan.dylib) as the Vulkan driver. Records WindowServer's PID and start time and NVRM's fault
# counters before and after; a changed WindowServer or a risen counter is a failed run whatever MetalTest says.
# Results: s145/runs/TAG/{report.json,report.driver.log,run.log,env.txt}.
set -u
X=$(cd "$(dirname "$0")/.." && pwd)
T=${1:?tag}; S=${2:?seconds}; shift 2
D=$X/s145/runs/$T
[ -e "$D" ] && { echo "metaltest-run.sh: $D exists"; exit 2; }
P=${NVMTL_PLUGIN:-$HOME/nvg-metal/plugin-dev/NVMTLDriver}
INST=${NVMTL_INST:-$HOME/nullmoth-claude/air2nir/w38/inst}
MT=${METALTEST:-$HOME/nvg-metal/metaltest/build}
ICD=$X/build/libnvg_vulkan.dylib
B=$D/bundle/NVMTLDriver.bundle/Contents
mkdir -p "$B/MacOS" "$D/tmp" || exit 2
cp "$P" "$B/MacOS/NVMTLDriver"
ln -s "$INST/Contents/Info.plist" "$B/Info.plist"; ln -s "$INST/Contents/Resources" "$B/Resources"
for f in "$INST"/Contents/MacOS/*; do n=$(basename "$f"); [ "$n" = NVMTLDriver ] || ln -s "$f" "$B/MacOS/$n"; done
counters() { for n in debug.nvrm_xid_count debug.nvrm_chan_recovered debug.nvrm_chan_gave_up debug.nvrm_chan_dropped; do printf '%s=%s ' "${n#debug.}" "$(sysctl -n $n)"; done; }
ws() { pid=$(pgrep -x WindowServer | head -1); echo "$pid $(ps -o lstart= -p "$pid" 2>/dev/null)"; }
w0=$(ws); c0=$(counters)
{ echo "plugin $(shasum -a256 "$P" | cut -c1-64) $P"; echo "icd $(shasum -a256 "$ICD" | cut -c1-64) $ICD"; echo "inst $INST"
  echo "metaltest $(shasum -a256 "$MT/MetalTest" | cut -c1-64)"; echo "args $*"; echo "windowserver before: $w0"; echo "counters before: $c0"; } > "$D/env.txt"
cd "$D" || exit 2
TMPDIR="$D/tmp" NVMTL_AIRCACHE="$D/aircache" NVG_INPROC_QUIET=${NVG_INPROC_QUIET:-} \
  "$X/s145/run_to.sh" "$S" "$MT/MetalTest" --libs "$MT" --output "$D/report.json" --nvmtl-plugin "$B/MacOS/NVMTLDriver" \
  --require-nvidia-proprietary --icd "$ICD" "$@" > "$D/run.log" 2>&1
rc=$?
w1=$(ws); c1=$(counters)
{ echo "rc $rc"; echo "windowserver after: $w1"; echo "counters after: $c1"; } >> "$D/env.txt"
echo "rc=$rc"; echo "WindowServer before: $w0"; echo "WindowServer after:  $w1"; echo "counters before: $c0"; echo "counters after:  $c1"
[ "$w0" = "$w1" ] || echo "WINDOWSERVER CHANGED"
[ "$c0" = "$c1" ] || echo "COUNTER ROSE"
tail -n 3 "$D/run.log"
exit $rc
