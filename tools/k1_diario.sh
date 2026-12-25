#!/bin/bash
# tools/k1_diario.sh [MetalTest dir]: the ONE command of the "daily use" K1 (audit 14-dic). Checks everything the audit left for
# hardware, in order, and writes k1-results/diario-<date>/pasos.txt (paste it in the thread, or commit and push the folder).
#   1. IOSurface row pitch on this Mac (tools/iosa): can WindowServer's surfaces get 128-byte rows (no P3 copy)?
#   2. tools/k1_todo.sh        MetalTest (all but MetalFX), micro, scene, ioreg, collect
#   3. tools/k1_rendimiento.sh ws_gpu + MetalTest with/without NVG_FETCH_LOCAL=1, MetalTest with NVG_PAGEABLE=1 (PR #274)
#   4. tools/k1_paridad.sh     bar1-auto (no xnvgbar1), ASPM, PM, HDR reads, pb53/pb54, pageable
#   5. by hand, one at a time, Enter after each: Launchpad x3, Control Center, Chess (NVIDIA GL, PR #270),
#      an H.264 video in QuickTime (PR #271), refresh rate 85->60->85; the log of each window is checked for Xid, refusals, crashes
#   6. tools/k1_auto.sh        rotation 90/0 and a real sleep with automatic wake (sleep is on by default now)
#   7. whole boot: Xid, WindowServer crash reports, NVGA counters; then tools/k1_collect.sh
# No kexts, no reboot. sudo once (sleep). Shutdown afterwards from the Apple menu; if it hangs: sudo spindump -notarget 10 first.
set -u
X=$(cd "$(dirname "$0")/.." && pwd)
M=${1:-$HOME/xnu-nvg-work/k1/metaltest-src}
sysctl -n kern.bootargs | grep -q 'xnvg=1' || { echo "k1_diario.sh: this is not a K1 boot"; exit 2; }
D=$X/k1-results/diario-$(date +%Y%m%d-%H%M%S); mkdir -p "$D" || exit 2
P=$D/pasos.txt
note() { echo "[$(date '+%H:%M:%S')] $*" | tee -a "$P"; }
since() { log show --start "$1" --style compact --predicate 'eventMessage CONTAINS "Xid" OR eventMessage CONTAINS "_REFUSED" OR eventMessage CONTAINS[c] "vkCreateVideoSession" OR eventMessage CONTAINS "NVGGL" OR eventMessage CONTAINS "lost" OR (process == "ReportCrash")' 2>/dev/null | grep -v '^Timestamp' | cut -c1-200; }
hand() { # what to do
  t=$(date '+%Y-%m-%d %H:%M:%S'); printf '\n>>> %s\n    (Enter cuando termines) ' "$1"; read -r _
  note "hecho: $1"; o=$(since "$t"); echo "$o" > "$D/hand-$(date +%H%M%S).log"
  note "  Xid $(echo "$o" | grep -c 'Xid')  rechazos $(echo "$o" | grep -c '_REFUSED')  NVGGL $(echo "$o" | grep -c NVGGL)  vídeo $(echo "$o" | grep -ci vkCreateVideoSession)  WS vivo: $(pgrep -x WindowServer)"
  echo "$o" | grep -E 'Xid|_REFUSED|keeps Apple|vkCreateVideoSession' | sort | uniq -c | sort -rn | head -8 >> "$P"; }
note "boot-args: $(sysctl -n kern.bootargs)"; note "rama: $(git -C "$X" log --oneline -1)"; ws0=$(pgrep -x WindowServer)
echo ">>> contraseña una sola vez (sueño del paso 6)"
sudo -v && { while sudo -n true 2>/dev/null; do sleep 50; done & SK=$!; trap 'kill $SK 2>/dev/null' EXIT; }

note "1/7 pitch de IOSurface"
clang -O1 -framework IOSurface -framework CoreFoundation "$X/tools/iosa/iosa.c" -o "$D/iosa" 2>>"$P" && "$D/iosa" | tee -a "$P"
ioreg -rxw0 -c IOSurfaceRoot -d1 | grep -iE 'align|row|limit' | cut -c1-160 >> "$P"
strings -a /System/Library/Extensions/IOSurface.kext/Contents/MacOS/IOSurface 2>/dev/null | grep -iE 'align|bytesperrow|rowbytes' | sort -u | head -20 > "$D/iosurface-strings.txt"

note "2/7 k1_todo.sh"; "$X/tools/k1_todo.sh" "$M" > "$D/todo.out" 2>&1; note "rc=$?"
grep -E '^(PASS|FAIL) [0-9]|^RESULT|rc=' "$D/todo.out" | tail -20 | cut -c1-160 >> "$P"; grep -E '^FAIL ' "$D/todo.out" | cut -c1-140 >> "$P"
note "3/7 k1_rendimiento.sh"; METALTEST=$M "$X/tools/k1_rendimiento.sh" > "$D/rend.out" 2>&1; note "rc=$?"; grep -vE '^/' "$D/rend.out" | tail -25 | cut -c1-200 >> "$P"
note "4/7 k1_paridad.sh"; "$X/tools/k1_paridad.sh" "$M" > "$D/paridad.out" 2>&1; note "rc=$?"
sed -n '/^== XnuNvgRM/,/^== log/p' "$D/paridad.out" | head -20 >> "$P"; grep -E 'bar1-auto|aspm|Xid' "$D/paridad.out" | tail -10 | cut -c1-160 >> "$P"

note "5/7 a mano (anota nada: el script guarda la hora)"
hand "Abre y cierra Launchpad 3 veces"
hand "Abre el Centro de Control 3 veces (Xid 69)"
hand "Abre Ajedrez 3 veces seguidas, juega 30 s, ciérralo (GL de NVIDIA: ¿tablero? ¿se cierra solo?)"
hand "Firefox: VSBM (Start, anota FPS) y about:support > Versión del controlador WebGL 2 (debe decir NVIDIA y la versión del driver instalado)"
hand "Abre un vídeo H.264 en QuickTime, reproduce 30 s y salta 2 veces (o Angry Birds 1 min)"
hand "Ajustes > Pantallas: tasa 85 -> 60 -> 85 (si queda negro 10 s, desenchufa y enchufa HDMI)"

note "6/7 k1_auto.sh (rotación + sueño)"; "$X/tools/k1_auto.sh" > "$D/auto.out" 2>&1; note "rc=$?"; grep -E 'rotaci|sueño|despierto|responde|Xid|suspend|resume' "$D/auto.out" | tail -20 | cut -c1-200 >> "$P"

note "7/7 arranque completo"
note "Xid desde el arranque: $(log show --last boot --predicate 'eventMessage CONTAINS "NVRM: Xid"' 2>/dev/null | grep -c Xid)"
log show --last boot --predicate 'eventMessage CONTAINS "NVRM: Xid"' 2>/dev/null | grep -oE 'Xid[^,]*, [^,]*' | sort | uniq -c | head -10 >> "$P"
note "auditoría F1/F2/F3/F18/R7/A7 (NVGFB lit, reintentos, cerrojo):"
log show --last boot --style compact --predicate 'eventMessage CONTAINS "NVGFB" AND (eventMessage CONTAINS "lit:" OR eventMessage CONTAINS "system wake" OR eventMessage CONTAINS "looking again" OR eventMessage CONTAINS "first mode set refused")' 2>/dev/null | cut -c1-200 | tail -12 >> "$P"
ioreg -rxw0 -c NVGAccelerator | grep -E 'nvga-lock-waits' | cut -c1-200 >> "$P"; "$X/tools/nvg-smi" >> "$P" 2>&1
note "WindowServer: pid al empezar $ws0, ahora $(pgrep -x WindowServer); informes de caída de hoy: $(ls /Library/Logs/DiagnosticReports 2>/dev/null | grep -c "WindowServer.*$(date +%Y-%m-%d)")"
ioreg -rxw0 -c NVGAccelerator | grep -E 'nvga-copy-stats|pipe-transactions' | cut -c1-200 >> "$P"
"$X/tools/k1_collect.sh" 45 > "$D/collect.out" 2>&1; note "collect rc=$?"; tail -2 "$D/collect.out" >> "$P"
echo; cat "$P"; echo "$D"
echo "Sube: cd $X && tools/subir-registros.sh $D && git add k1-results && git commit -qm 'K1 diario' && git push"
