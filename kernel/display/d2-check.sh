#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-only
# NVGDisplay D2: what the display stack did on this boot, read only. Run as the logged-in user in the K1 boot that
# also injects NVGDisplay.kext (and, for the image steps, NVGFramebuffer's native build), and once more in the normal
# boot afterwards (recovery check). Nothing is loaded, unloaded or written outside kernel/display/runs/TAG.
#
#   kernel/display/d2-check.sh TAG
#
# Steps it reports, in the order of 2508c38b:docs/historico/diseno/D0-D1-nvgdisplay.md "D2":
#   D2.1 NVGDisplay.kext loaded after XnuNvgRM          kmutil
#   D2.2 NVKMS started (nvKmsModuleLoad, its RM client)  no "NVKMS did not start", nub present
#   D2.3 nub NVGDisplayDevice on the 5050                nvg-gpu-id, nvg-kapi-version equal to selected OGKM release, nvg-display-abi 1
#   D2.4 NVKMS messages                                  every "nvidia-modeset:" line; ERROR and WARNING counted
#   D2.5 KAPI client (NVGFramebuffer)                     displays, connectors, EDID, modes, BAR1 aperture, vblank
# The expected connectors of the RTX 5050 board (DCB, nvdriver issue #189): 3 DisplayPort + 1 HDMI. Compared by
# hand with the "dpy" lines: nothing here decides that a display works; the photo of the screen does.
set -u
PATH=/usr/bin:/bin:/usr/sbin:/sbin
[ "$(uname -s)" = Darwin ] || { echo "d2-check.sh: macOS only"; exit 2; }
[ "$(id -u)" = 0 ] && { echo "d2-check.sh: run as the logged-in user, not root"; exit 2; }
X=$(cd "$(dirname "$0")/../.." && pwd)
NVERSION=${NVG_DRIVER_VERSION:-$(PYTHONPATH="$X" python3 -c 'from driver_versions import DEFAULT_VERSION; print(DEFAULT_VERSION)')}
case "$NVERSION" in 620.70.06|620.85.02) ;; *) echo "unsupported NVG_DRIVER_VERSION: $NVERSION" >&2; exit 2;; esac
T=${1:?tag}
D=$X/kernel/display/runs/$T
[ -e "$D" ] && { echo "d2-check.sh: $D exists"; exit 2; }
mkdir -p "$D" || exit 2
sum() { echo "$*" | tee -a "$D/summary.txt"; }

{ echo "date $(date -u +%Y-%m-%dT%H:%M:%SZ)"
  echo "boot-args $(sysctl -n kern.bootargs 2>/dev/null)"
  echo "macos $(sw_vers -productVersion) $(sw_vers -buildVersion) kernel $(uname -r)"
  echo "boot-uuid $(sysctl -n kern.bootsessionuuid 2>/dev/null)"
  echo "booted-from $(diskutil info / 2>/dev/null | sed -n 's/^ *Device Node: *//p')"
  echo "expected-nvidia-version $NVERSION"
  echo "commit $(git -C "$X" rev-parse HEAD 2>/dev/null)"
} > "$D/env.txt" 2>&1
kmutil showloaded --list-only 2>/dev/null | grep -iE 'xnu-nvg|nvrm|nvaccel|nvgfb|nmdrm|nvidia' > "$D/kexts.txt" || true
ioreg -r -l -w0 -c NVGDisplayDevice > "$D/ioreg-nvgdisplay.txt" 2>&1
ioreg -r -l -w0 -c XnuNvgRM -d 1 > "$D/ioreg-nvgrm.txt" 2>&1
# D-D15: the layer's own log ring (nvg-log), independent of the unified log
ioreg -r -a -c NVGDisplayDevice > "$D/ioreg-nvgdisplay.plist" 2>/dev/null
plutil -extract 0.nvg-log raw -o "$D/nvgdisplay-ring.log" "$D/ioreg-nvgdisplay.plist" 2>/dev/null || : > "$D/nvgdisplay-ring.log"
ioreg -r -l -w0 -c NVGFramebuffer > "$D/ioreg-nvgfb.txt" 2>&1
log show --last boot --style compact --predicate \
  'eventMessage CONTAINS "nvidia-modeset:" OR eventMessage CONTAINS "NVGDisplay" OR eventMessage CONTAINS "NVGFB:"' \
  > "$D/display.log" 2>&1

sum "D2 $T $(sed -n 's/^boot-args //p' "$D/env.txt")"
prop() { sed -n "s/.*\"$1\" = \(.*\)/\1/p" "$D/ioreg-nvgdisplay.txt" | head -1; }
grep -q 'com.theformidable.xnu-nvg.NVGRM' "$D/kexts.txt" && sum "D2.0 NVGRM loaded: yes" || sum "D2.0 NVGRM loaded: NO"
grep -q 'com.theformidable.xnu-nvg.NVGDisplay' "$D/kexts.txt" && sum "D2.1 NVGDisplay loaded: yes" \
  || sum "D2.1 NVGDisplay loaded: NO (not injected, or its start failed)"
if grep -q 'NVKMS did not start' "$D/display.log"; then sum "D2.2 NVKMS started: NO"
elif grep -q 'NVGDisplayDevice' "$D/ioreg-nvgdisplay.txt"; then sum "D2.2 NVKMS started: yes"
else sum "D2.2 NVKMS started: unknown (no nub, no failure line)"; fi
ACTUAL_KAPI_VERSION=$(prop nvg-kapi-version | tr -d '"')
sum "D2.3 nub: gpu-id $(prop nvg-gpu-id) kapi $ACTUAL_KAPI_VERSION expected $NVERSION abi $(prop nvg-display-abi) console-at-start $(prop nvg-console) (0 off, 1 pending, 2 restored, 3 failed)"
[ "$ACTUAL_KAPI_VERSION" = "$NVERSION" ] && sum "D2.3 KAPI version: MATCH" || sum "D2.3 KAPI version: MISMATCH (do not treat this boot as a valid $NVERSION test)"
sum "D2.3b console (D-D14), from nvg-log: $(grep -E 'console \(GPU' "$D/nvgdisplay-ring.log" | tail -3 | sed -E 's/.*console \(GPU/(GPU/' | tr '\n' ' ')"
sum "D2.3c nvg-log (nvgdisplay-ring.log): $(wc -l < "$D/nvgdisplay-ring.log" | tr -d ' ') lines, ERROR $(grep -c 'ERROR' "$D/nvgdisplay-ring.log"), WARNING $(grep -c 'WARNING' "$D/nvgdisplay-ring.log")"
grep -E 'ERROR|WARNING' "$D/nvgdisplay-ring.log" | head -15 | sed 's/^/     /' | tee -a "$D/summary.txt"
grep -q 'no NVGRM GPU' "$D/display.log" && sum "     nub refused: $(grep 'no NVGRM GPU' "$D/display.log" | head -1)"
sum "D2.4 NVKMS lines $(grep -c 'nvidia-modeset:' "$D/display.log"), ERROR $(grep -c 'nvidia-modeset: ERROR' "$D/display.log"), WARNING $(grep -c 'nvidia-modeset: WARNING' "$D/display.log")"
grep -E 'nvidia-modeset: (ERROR|WARNING)' "$D/display.log" | head -10 | sed 's/^/     /' | tee -a "$D/summary.txt"
grep -q 'BAR1 .*never put' "$D/display.log" && sum "     BAR1 mapping never put: $(grep -c 'never put' "$D/display.log")"
n=$(grep -c 'NVGFB: dpy ' "$D/display.log")
sum "D2.5 NVGFramebuffer: $(grep -c 'NVGFB:' "$D/display.log") lines, $n display lines (expected board: 3 DP + 1 HDMI)"
grep -E 'NVGFB: (dpy |aperture|vblank|mode|flip)' "$D/display.log" | head -20 | sed 's/^/     /' | tee -a "$D/summary.txt"
echo "results: $D"
