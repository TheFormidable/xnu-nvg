#!/bin/bash
# tools/k1_13dic.sh [MetalTest dir]: EVERY test of the parity K1 (13-dic) in one command, without sudo. Automatic parts run alone;
# the manual ones (rotation, DSR, sleep) are guided: the script says what to do and waits for Enter, noting the time of each step.
#   1. tools/k1_todo.sh      MetalTest (all but MetalFX), micro, scene, ioreg, k1_collect
#   2. tools/k1_paridad.sh   kernel reads (bar1-auto, ASPM, PM, HDR), oracles pb53/pb54 (ICB by GPU), MetalTest with NVG_PAGEABLE=1
#   3. AIR->NVVM RT round    ~/xnu-nvg-work/wt-rt (branch claude/air2nvvm-rt-op): tools/k1_air2nvvm_gpu.sh --rq
#   4. guided: rotation 90/0, a DSR mode, sleep and wake
#   5. tools/k1_collect.sh 45 (last)
# Output: k1-results/k1-13dic-<date>/pasos.txt (times and results of each step). Paste pasos.txt in the thread.
# Shutdown afterwards from the Apple menu; if it hangs: sudo tools/k1_collect.sh --spin 30 BEFORE forcing anything.
set -u
X=$(cd "$(dirname "$0")/.." && pwd)
M=${1:-$HOME/xnu-nvg-work/k1/metaltest-src}
RT=${NVG_RT_WT:-$HOME/xnu-nvg-work/wt-rt}
sysctl -n kern.bootargs | grep -q 'xnvg=1' || { echo "k1_13dic.sh: this is not a K1 boot"; exit 2; }
D=$X/k1-results/k1-13dic-$(date +%Y%m%d-%H%M%S); mkdir -p "$D" || exit 2
P=$D/pasos.txt
note() { echo "[$(date '+%H:%M:%S')] $*" | tee -a "$P"; }
fb() { ioreg -rxw0 -c NVGFramebuffer | grep -E '"(nvg-hdr|IOFBTransform|IOFBScalerInfo|nvgfb-flips)"' | cut -c1-160 >> "$P"; }
wait_enter() { printf '\n>>> %s\n    (Enter cuando termines) ' "$1"; read -r _; note "hecho: $1"; }
note "boot-args: $(sysctl -n kern.bootargs)"

note "1/5 k1_todo.sh"
"$X/tools/k1_todo.sh" "$M" > "$D/todo.out" 2>&1; note "k1_todo rc=$? ($(grep -cE '^PASS ' "$D/todo.out") PASS, $(grep -cE '^FAIL ' "$D/todo.out") FAIL)"
grep -E '^FAIL ' "$D/todo.out" | cut -c1-140 >> "$P"

note "2/5 k1_paridad.sh"
"$X/tools/k1_paridad.sh" "$M" > "$D/paridad.out" 2>&1; note "k1_paridad rc=$?"
sed -n '/^== XnuNvgRM/,$p' "$D/paridad.out" | head -80 >> "$P"

note "3/5 RT de AIR->NVVM"
if [ -x "$RT/tools/k1_air2nvvm_gpu.sh" ]; then
  git -C "$RT" pull -q --no-edit origin claude/air2nvvm-rt-op >> "$D/rt.out" 2>&1
  "$RT/tools/k1_air2nvvm_gpu.sh" --rq >> "$D/rt.out" 2>&1; note "rt rc=$?"; tail -12 "$D/rt.out" >> "$P"
else note "rt: no hay $RT (worktree de claude/air2nvvm-rt-op): saltado"; fi

note "4/5 pruebas a mano"
fb
wait_enter "Ajustes > Pantallas > Rotación: 90°. Mira que la imagen gire bien; luego vuelve a Estándar (0°)"
fb
wait_enter "Ajustes > Pantallas: elige un modo grande (DSR, 2880x1620 o 3840x2160 si sale) y vuelve al nativo 1920x1080"
fb
printf '\n>>> Ahora el Mac se dormirá (pmset sleepnow). Despiértalo con teclado/ratón tras ~15 s.\n    (Enter para dormir) '; read -r _
note "sleepnow"; pmset sleepnow >> "$P" 2>&1; sleep 20
wait_enter "Ya despierto: comprueba que el escritorio vuelve y una app se mueve con fluidez"
ioreg -rxw0 -c XnuNvgRM | grep -E '"xnvg-(pm|aspm)' | cut -c1-160 >> "$P"
log show --last 10m --style compact --predicate 'eventMessage CONTAINS[c] "suspend" OR eventMessage CONTAINS[c] "resume" OR eventMessage CONTAINS "Xid" OR eventMessage CONTAINS[c] "NVGFB: power" OR eventMessage CONTAINS[c] "wake"' 2>/dev/null | grep -iE 'xnvg|nvgfb|nvrm|xid' | tail -30 | cut -c1-200 >> "$P"

note "5/5 k1_collect.sh"
"$X/tools/k1_collect.sh" 45 > "$D/collect.out" 2>&1; note "collect rc=$?"; tail -3 "$D/collect.out" >> "$P"
echo; cat "$P"; echo; echo "$D"
echo "Sube los resultados: cd $X && git add k1-results && git commit -qm 'K1 13-dic' && git push   (o pega pasos.txt en el hilo)"
