#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# tools/vkapps_cube.sh LIB VKCUBE OUT: G5 without eyes. Runs Khronos's vkcube on libnvg_vkapps (LIB, a build, not
# installed: a manifest in OUT points the loader at it) for 200 frames, with NVG_VKAPPS_DUMP saving frames 120 and 150 as
# the layer got them, then checks them: a cube in the middle (not one colour, many colours) that moved between the two.
# No sudo. vkcube opens its window for about 3 s.
set -uo pipefail
LIB=${1:?libnvg_vkapps.dylib}; CUBE=${2:?vkcube}; O=${3:?carpeta}
mkdir -p "$O"; O=$(cd "$O" && pwd); LIB=$(cd "$(dirname "$LIB")" && pwd)/$(basename "$LIB")
printf '{\n  "file_format_version": "1.0.0",\n  "ICD": {\n    "library_path": "%s",\n    "api_version": "1.3.0"\n  }\n}\n' "$LIB" > "$O/icd.json"
rm -f "$O"/vkapps-*.ppm
env VK_DRIVER_FILES="$O/icd.json" VK_ICD_FILENAMES="$O/icd.json" NVG_VKAPPS_DUMP="$O" "$CUBE" --c 200 > "$O/vkcube.txt" 2>&1
echo "rc=$?" >> "$O/vkcube.txt"
/usr/bin/python3 -I - "$O" <<'PY'
import sys, glob
d = sys.argv[1]
fs = sorted(glob.glob(d + "/vkapps-*.ppm"), key=lambda p: int(p.rsplit("-", 1)[1][:-4]))
def load(p):
    b = open(p, "rb").read(); parts = b.split(b"\n", 3)
    w, h = map(int, parts[1].split()); return w, h, parts[3]
if len(fs) < 2:
    print("CHECK FAIL G5 vkcube en la capa —", len(fs), "cuadros volcados"); sys.exit(0)
(w, h, a), (_, _, b) = load(fs[0]), load(fs[1])
cols, diff, centre = set(), 0, set()
for y in range(0, h, 2):
    for x in range(0, w, 2):
        i = (y * w + x) * 3; pa, pb = a[i:i + 3], b[i:i + 3]
        cols.add(pa); diff += pa != pb
        if w // 3 < x < 2 * w // 3 and h // 3 < y < 2 * h // 3: centre.add(pa)
n = (h // 2) * (w // 2)
ok = len(cols) > 50 and len(centre) > 20 and diff > n // 100
print("CHECK %s G5 vkcube en la capa — %dx%d, %d colores (%d en el centro), %.1f %% de píxeles cambian entre los cuadros %s" % (
    "PASS" if ok else "FAIL", w, h, len(cols), len(centre), 100.0 * diff / n, " y ".join(p.rsplit("-", 1)[1][:-4] for p in fs[:2])))
PY
