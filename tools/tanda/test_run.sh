#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# Host test of tools/tanda/run.sh with fake checks: the background window, the repeat at rest and the selection.
set -u
X=$(cd "$(dirname "$0")" && pwd); T=$(mktemp -d); trap 'rm -rf "$T"' EXIT
mkdir "$T/s"
mk() { printf '#!/bin/sh\n%s\n' "$2" > "$T/s/$1.sh"; chmod +x "$T/s/$1.sh"; }
mk 10-a 'echo "CHECK PASS A uno — ok"'
mk 30-b 'sleep 1; echo "CHECK SKIP B dos — FAIL en el detalle"'
mk 45-mtl-ws 'if [ -f "'"$T"'/again" ]; then echo "CHECK PASS MTL ws — en reposo"; else : > "'"$T"'/again"; echo "CHECK FAIL MTL ws — (umbral < 20 %)"; fi'
mk 50-c 'echo "CHECK PASS C tres — ok"'
die() { echo "TANDA_RUN FAIL: $*"; exit 1; }
run() { NVG_TANDA_DIR="$T/s" bash "$X/run.sh" "$@" > "$T/log" 2>&1; }
run "$T/r1" || die "run.sh status"
grep -q '^RESUMEN: 3 PASS, 0 FAIL, 1 SKIP' "$T/r1/resumen.txt" || die "failed at rest passes: $(cat "$T/r1/resumen.txt")"
grep -q 'umbral' "$T/r1/45-mtl-ws/en-paralelo.txt" || die "first measure not kept"
[ "$(awk '/en paralelo/{print NR; exit}' "$T/r1/progreso.txt")" = 2 ] || die "45 must start after 10, before 30"
mk 45-mtl-ws 'echo "CHECK FAIL MTL ws — WindowServer se reinició durante la medida"'
run "$T/r2" || die "run.sh status"
grep -q '^RESUMEN: 2 PASS, 1 FAIL, 1 SKIP' "$T/r2/resumen.txt" || die "a restart must stay FAIL"
[ ! -e "$T/r2/45-mtl-ws/en-paralelo.txt" ] || die "a restart must not be measured again"
run "$T/r3" 50 || die "run.sh status"
grep -q '^RESUMEN: 1 PASS, 0 FAIL, 0 SKIP' "$T/r3/resumen.txt" || die "selection"
! run "$T/r4" 99 || die "an unknown number must fail"
echo "TANDA_RUN PASS"
