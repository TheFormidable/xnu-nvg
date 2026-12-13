#!/bin/bash
# tools/k1_auto.sh: the K1's display and sleep tests with no hands (after tools/k1_13dic.sh's automatic part, or alone).
# Rotation 90 -> 0 and a DSR mode by tools/k1disp, then a real system sleep with an automatic wake 45 s later (pmset: asks
# the password once), then the kernel reads and the log of the last 10 minutes. Output: k1-results/k1-auto-<date>/auto.txt.
set -u
X=$(cd "$(dirname "$0")/.." && pwd)
D=$X/k1-results/k1-auto-$(date +%Y%m%d-%H%M%S); mkdir -p "$D" || exit 2
A=$D/auto.txt
note() { echo "[$(date '+%H:%M:%S')] $*" | tee -a "$A"; }
fb() { ioreg -rxw0 -c NVGFramebuffer | grep -E '"(nvg-hdr|IOFBTransform|IOFBScalerInfo)"' | cut -c1-160 >> "$A"; }
clang -O1 -framework IOKit -framework CoreGraphics -framework CoreFoundation "$X/tools/k1disp/k1disp.c" -o "$D/k1disp" 2>>"$A" || { note "k1disp no compila"; exit 3; }
t0=$(date '+%Y-%m-%d %H:%M:%S')
fb
note "rotación 90"; "$D/k1disp" rot 90 >> "$A" 2>&1; fb
note "rotación 0";  "$D/k1disp" rot 0 >> "$A" 2>&1; fb
note "DSR 8 s";     "$D/k1disp" dsr 8 >> "$A" 2>&1
note "sueño: despertar programado en 45 s (pide la contraseña)"
sudo pmset relative wake 45 >> "$A" 2>&1 && { pmset sleepnow >> "$A" 2>&1; sleep 75; }
note "despierto"; "$D/k1disp" now >> "$A" 2>&1
pmset -g log | grep -E '^[0-9-]+ [0-9:]+ .*(Sleep|Wake|DarkWake) ' | tail -6 | cut -c1-160 >> "$A"
ioreg -rxw0 -c XnuNvgRM | grep -E '"xnvg-(pm|aspm)' | cut -c1-160 >> "$A"
log show --start "$t0" --style compact --predicate 'sender CONTAINS[c] "XnuNvgRM" OR sender CONTAINS[c] "NVGFramebuffer" OR sender CONTAINS[c] "NVGA" OR eventMessage CONTAINS "Xid"' 2>/dev/null \
  | grep -iE 'suspend|resume|sleep|wake|power|rotation|transform|HDR|Xid|fail|refus' | tail -60 | cut -c1-200 >> "$A"
echo; cat "$A"; echo "$D"
