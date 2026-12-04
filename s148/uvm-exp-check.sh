#!/bin/bash
# s148/uvm-exp-check.sh TAG : the first physical check of /dev/nvidia-uvm, run on the separate UVM test boot (the
# OpenCore stick of nvidia-macos-driver tools/uvm_exp_usb.sh). No sudo, nothing installed or loaded by hand.
#   1. Records which boot this is: boot-args, the NullMoth kexts loaded, which NVRM owns the card, NVGUVM and its ABI,
#      WindowServer, the 30 NVRM/NVAccel fault counters and the guard's NVRAM start count. In s148/runs/TAG/boot.txt.
#   2. Stops unless the card's NVRM is the test build (com.nullmoth.NVRM.uvmexp) and NVGUVM published NVGUVMABI=2
#      (nvidia-uvm in the kext, stage149). RECORD_ONLY=1 stops after step 1 (the normal boot's before/after record).
#   3. Runs the same cuInit probe as Stage 146 (s146/rt-probe-run.sh, NVG_PROBE_PHASES=4 NVG_OPTIONAL_TRACE=1), whose
#      own guard compares WindowServer and the counters before and after. U1 routes only UVM_INITIALIZE,
#      UVM_DEINITIALIZE, UVM_PAGEABLE_MEM_ACCESS and UVM_MM_INITIALIZE: the next UVM ioctl cuInit sends is refused
#      with EINVAL, and that ioctl is what this run is for.
set -u
X=$(cd "$(dirname "$0")/.." && pwd)
T=${1:?tag}; D=$X/s148/runs/$T
[ -e "$D" ] && { echo "uvm-exp-check.sh: $D exists"; exit 2; }
mkdir -p "$D" || exit 2
V=7C436110-AB2A-4BBB-A880-FE41995C9F82
owner=$(ioreg -r -c NVRM -d 1 -w0 2>/dev/null | sed -n 's/.*"CFBundleIdentifier" = "\(.*\)"/\1/p' | head -1)
abi=$(ioreg -r -c NVGUVM -d 1 -w0 2>/dev/null | sed -n 's/.*"NVGUVMABI" = \([0-9]*\).*/\1/p' | head -1)
{ echo "date $(date)"; echo "boottime $(sysctl -n kern.boottime)"; echo "bootargs $(sysctl -n kern.bootargs)"
  echo "nvrm owner ${owner:-none}"; echo "nvguvm abi ${abi:-absent}"
  echo "guard starts $(nvram $V:nullmoth-nv-starts 2>/dev/null | cut -f2) ok $(nvram $V:nullmoth-nv-ok 2>/dev/null | cut -f2)"
  echo "windowserver $(pgrep -x WindowServer | head -1) $(ps -o lstart= -p "$(pgrep -x WindowServer | head -1)" 2>/dev/null)"
  echo "loaded:"; kmutil showloaded --list-only 2>/dev/null | grep -E 'nullmoth|Lilu'
  echo "counters:"; for n in nvrm_xid_count nvrm_chan_recovered nvrm_chan_gave_up nvrm_bugchecks nvrm_rm_asserts; do
    printf '  %s=%s\n' "$n" "$(sysctl -n debug.$n 2>/dev/null || echo absent)"; done
  echo "nvguvm:"; ioreg -r -c NVGUVM -d 1 -w0 2>/dev/null | grep -E 'NVGUVM|IOClass|IOMatchCategory'
} > "$D/boot.txt"
cat "$D/boot.txt"
[ "${RECORD_ONLY:-0}" = 1 ] && exit 0
[ "$owner" = com.nullmoth.NVRM.uvmexp ] || { echo "STOP: the card's NVRM is ${owner:-none}, not the UVM test build: this is not the test boot"; exit 3; }
[ "$abi" = 2 ] || { echo "STOP: NVGUVM did not publish NVGUVMABI=2 (${abi:-absent}): /dev/nvidia-uvm stays absent"; exit 4; }
NVG_PROBE_PHASES=${NVG_PROBE_PHASES:-4} NVG_OPTIONAL_TRACE=1 bash "$X/s146/rt-probe-run.sh" "s148-$T" 120 > "$D/run.txt" 2>&1
rc=$?
cat "$D/run.txt"
P=$X/s146/runs/s148-$T/probe.log
echo "UVM traffic:" | tee "$D/uvm.txt"
grep -E 'nvidia-uvm|NVG_UVM|NVG_IOCTL' "$P" 2>/dev/null | cut -c1-300 | tee -a "$D/uvm.txt"
echo "rc $rc" >> "$D/uvm.txt"
exit $rc
