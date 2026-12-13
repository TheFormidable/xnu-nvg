#!/bin/bash
# tools/k1_13dic.sh [MetalTest dir]: EVERY test of the parity K1 (13-dic) in one command, without sudo. Automatic parts run alone;
# the display and sleep tests run alone too (tools/k1_auto.sh).
#   1. tools/k1_todo.sh      MetalTest (all but MetalFX), micro, scene, ioreg, k1_collect
#   2. tools/k1_paridad.sh   kernel reads (bar1-auto, ASPM, PM, HDR), oracles pb53/pb54 (ICB by GPU), MetalTest with NVG_PAGEABLE=1
#   3. AIR->NVVM RT round    ~/xnu-nvg-work/wt-rt (branch claude/air2nvvm-rt-op): tools/k1_air2nvvm_gpu.sh --rq
#   4. tools/k1_auto.sh: rotation 90/0 (WindowServer), sleep with automatic wake (sudo asks the password once)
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
echo ">>> contraseña una sola vez (para el sueño del paso 4); luego todo va solo"
sudo -v && { while sudo -n true 2>/dev/null; do sleep 50; done & SK=$!; trap 'kill $SK 2>/dev/null' EXIT; }

note "1/5 k1_todo.sh"
"$X/tools/k1_todo.sh" "$M" > "$D/todo.out" 2>&1; note "k1_todo rc=$?"; grep -E "PASS|FAIL|RESULT|rc=" "$D/todo.out" | tail -40 | cut -c1-160 >> "$P"
grep -E '^FAIL ' "$D/todo.out" | cut -c1-140 >> "$P"

note "2/5 k1_paridad.sh"
"$X/tools/k1_paridad.sh" "$M" > "$D/paridad.out" 2>&1; note "k1_paridad rc=$?"
sed -n '/^== XnuNvgRM/,/^== log/p' "$D/paridad.out" | head -30 >> "$P"
grep -E '^ORACLE (PASS|FAIL)|ORACLE .*(refused|failed|error)|^RESULT|pb5[34]' "$D/paridad.out" | tail -20 | cut -c1-160 >> "$P"

note "3/5 RT de AIR->NVVM"
[ -d "$X/vendor-local/Vulkan-Headers/include" ] && export NVG_VULKAN_INCLUDE=${NVG_VULKAN_INCLUDE:-$X/vendor-local/Vulkan-Headers/include}
if [ -x "$RT/tools/k1_air2nvvm_gpu.sh" ]; then
  git -C "$RT" pull -q --no-edit origin claude/air2nvvm-rt-op >> "$D/rt.out" 2>&1
  "$RT/tools/k1_air2nvvm_gpu.sh" --rq >> "$D/rt.out" 2>&1; note "rt rc=$?"; grep -E '^(section|trace:|FAIL|rc=)' "$D/rt.out" | tail -20 >> "$P"; tail -6 "$D/rt.out" >> "$P"
else note "rt: no hay $RT (worktree de claude/air2nvvm-rt-op): saltado"; fi

note "4/5 pantalla y sueño (automático: tools/k1_auto.sh)"
"$X/tools/k1_auto.sh" > "$D/auto.out" 2>&1; note "auto rc=$?"; sed -n '1,200p' "$D/auto.out" | grep -v "^$" | tail -80 >> "$P"

note "5/5 k1_collect.sh"
"$X/tools/k1_collect.sh" 45 > "$D/collect.out" 2>&1; note "collect rc=$?"; tail -3 "$D/collect.out" >> "$P"
echo; cat "$P"; echo; echo "$D"
echo "Sube los resultados: cd $X && git add k1-results && git commit -qm 'K1 13-dic' && git push   (o pega pasos.txt en el hilo)"
