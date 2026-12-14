#!/bin/bash
# tools/k1_rot.sh [segundos]: rotation test with time for a photo (K1 with nvgfbxform=1). 90 degrees, wait, back to 0.
# Output: k1-results/k1-rot-<date>/rot.txt (k1disp, IOFBTransform, NVGFB's rotation log lines).
set -u
X=$(cd "$(dirname "$0")/.." && pwd); S=${1:-20}
D=$X/k1-results/k1-rot-$(date +%Y%m%d-%H%M%S); mkdir -p "$D" || exit 2
A=$D/rot.txt
clang -O1 -framework IOKit -framework CoreGraphics -framework CoreFoundation "$X/tools/k1disp/k1disp.c" -o "$D/k1disp" || exit 3
t0=$(date '+%Y-%m-%d %H:%M:%S')
echo ">>> girando a 90: haz la foto en los próximos $S s"
"$D/k1disp" rot 90 >> "$A" 2>&1; sleep "$S"
ioreg -rxw0 -c NVGFramebuffer | grep -E '"IOFBTransform"' >> "$A"
"$D/k1disp" rot 0 >> "$A" 2>&1; sleep 3
log show --start "$t0" --style compact --predicate 'sender CONTAINS[c] "NVGFramebuffer"' 2>/dev/null \
  | grep -iE 'rotat|DetailedTiming|scale-resolutions|refus' | grep -v 'not rotated' | tail -40 | cut -c1-200 >> "$A"
cat "$A"; echo "$D"
