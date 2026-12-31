#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-only
# Host test of tools/prueba (Linux, no NVIDIA GPU): fake macOS commands and fake loads; carga_vk on lavapipe if present.
set -u
X=$(cd "$(dirname "$0")/../.." && pwd); P=$X/tools/prueba
T=$(mktemp -d); trap 'rm -rf "$T"' EXIT
F=$T/bin; mkdir -p "$F" "$T/home"
fail=0
ok()  { echo "PASS $1"; }
mal() { echo "FAIL $1"; [ -n "${2:-}" ] && printf '%s\n' "$2" | tail -30; fail=1; }
has() { if printf '%s\n' "$3" | grep -qE -- "$2"; then ok "$1"; else mal "$1" "$3"; fi; }
hasnt() { if printf '%s\n' "$3" | grep -qE -- "$2"; then mal "$1" "$3"; else ok "$1"; fi; }
mk() { printf '#!/bin/sh\n%s\n' "$2" > "$F/$1"; chmod +x "$F/$1"; }

# fake Mac: driver loaded, 0 Xid and WindowServer 159 unless a file says otherwise
mk uname 'echo "${1:+x86_64}" | grep . || echo Darwin'
mk ioreg 'case "$*" in *XnuNvgRM*) echo "  \"xnvg-xid\" = {\"count\"=$(cat '"$T"'/xid),\"last\"=0}";; *NVGAccelerator*) echo "  \"PerformanceStatistics\" = {\"vramUsedBytes\"=$(($(cat '"$T"'/vram) * 1048576))}";; esac'
mk pgrep 'cat '"$T"'/ws'
mk ps 'echo 524288'
mk sysctl 'echo "{ sec = 1000, usec = 0 }"'
mk caffeinate 'while kill -0 "$3" 2>/dev/null; do sleep 1; done'   # like caffeinate -w: lives as long as the script
casas=0   # each case gets a fresh HOME; the old one is set aside, and all go with $T
reset() { echo 1024 > "$T/vram"; echo 0 > "$T/xid"; echo 159 > "$T/ws"; casas=$((casas + 1)); [ ! -d "$T/home" ] || mv "$T/home" "$T/home.$casas"; mkdir -p "$T/home"; }

# fake tanda (the quick pass) and fake loads
mkdir -p "$T/tanda" "$T/cargas"
mk_t() { printf '#!/bin/sh\n%s\n' "$2" > "$T/tanda/$1.sh"; chmod +x "$T/tanda/$1.sh"; }
cp "$X/tools/tanda/run.sh" "$T/tanda/run.sh"
mk_t 10-rmp 'echo "CHECK PASS RMP enlace — ok"'
mk_c() { rm -f "$T/cargas/"*; printf '#!/bin/sh\n%s\n' "$2" > "$T/cargas/$1.sh"; chmod +x "$T/cargas/$1.sh"; }
add_c() { printf '#!/bin/sh\n%s\n' "$2" > "$T/cargas/$1.sh"; chmod +x "$T/cargas/$1.sh"; }

env_p() { env NVG_DURA_MUESTRA=0.2 NVG_LLENA_ESPERA=0 PATH="$F:/usr/bin:/bin" HOME="$T/home" NVG_TANDA_DIR="$T/tanda" NVG_CARGAS_DIR="$T/cargas" NVG_PRUEBA_BIN="$T" NVG_DURA_PASO=1 NVG_DURA_REPOSO=0 "$@"; }
corta() { env_p bash "$P/corta.sh" "$@" 2>&1; }
dura() { env_p bash "$P/dura.sh" --si --segundos 3 "$@" 2>&1; }

# --- corta: the installer's contract
reset; out=$(corta "$T/c1"); rc=$?
has "corta: verdict" '^RESULTADO: TODO BIEN' "$out"; [ $rc = 0 ] && ok "corta: rc 0" || mal "corta: rc 0 ($rc)" "$out"
mk_t 10-rmp 'echo "CHECK FAIL RMP enlace — roto"'
reset; out=$(corta "$T/c2"); rc=$?
[ $rc != 0 ] && ok "corta: rc != 0 with a FAIL" || mal "corta: rc != 0 with a FAIL" "$out"
mk_t 10-rmp 'echo "CHECK PASS RMP enlace — ok"'
reset; mk ioreg 'exit 0'; out=$(corta "$T/c3"); rc=$?
has "corta: no driver" 'CHECK FAIL PRUEBA driver' "$out"; [ $rc != 0 ] && ok "corta: no driver rc" || mal "corta: no driver rc"
mk ioreg 'case "$*" in *XnuNvgRM*) echo "  \"xnvg-xid\" = {\"count\"=$(cat '"$T"'/xid),\"last\"=0}";; *NVGAccelerator*) echo "  \"PerformanceStatistics\" = {\"vramUsedBytes\"=$(($(cat '"$T"'/vram) * 1048576))}";; esac'
# the GPU lock
reset; mkdir -p "$T/home/xnu-nvg-work/.gpu-lock"; echo "otro hilo" > "$T/home/xnu-nvg-work/.gpu-lock/owner"
out=$(corta "$T/c4"); has "corta: GPU lock respected" 'GPU en uso.*otro hilo' "$out"
[ -d "$T/home/xnu-nvg-work/.gpu-lock" ] && ok "corta: foreign lock kept" || mal "corta: foreign lock removed"

# --- dura: concurrent loads and verdict
reset; mk_c 10-a 'echo vuelta; exit 0'; add_c 20-b 'sleep 1; exit 0'; add_c 30-no 'echo "no hay CUDA"; exit 2'
out=$(dura "$T/d1"); rc=$?
has "dura: apt" '^VEREDICTO: APTO' "$out"; [ $rc = 0 ] && ok "dura: rc 0" || mal "dura: rc 0 ($rc)" "$out"
has "dura: load counted" 'CHECK PASS DURA carga-a — [0-9]+ vueltas, 0 fallos' "$out"
has "dura: unavailable load is SKIP" 'CHECK SKIP DURA carga-no — no hay CUDA' "$out"
[ ! -e "$T/d1/EN-CURSO" ] && ok "dura: marker removed" || mal "dura: marker removed"
[ -d "$T/home/xnu-nvg-work/.gpu-lock" ] && mal "dura: lock released" || ok "dura: lock released"

reset; mk_c 10-mala '[ -f '"$T"'/n ] && { echo "FAIL pixel"; exit 1; }; : > '"$T"'/n; exit 0'; rm -f "$T/n"
out=$(dura "$T/d2"); rc=$?
has "dura: failing load" 'CHECK FAIL DURA carga-mala — .*FAIL pixel' "$out";
has "dura: says how full the card was when it failed" 'CHECK FAIL DURA carga-mala — .*VRAM en uso 1024 MB' "$out";
has "dura: a retired load is not everything at once" 'CHECK FAIL DURA estabilidad — 1 de 1 cargas se retiraron' "$out"; has "dura: not apt" '^VEREDICTO: NO APTO' "$out"
[ $rc != 0 ] && ok "dura: rc != 0" || mal "dura: rc != 0"

reset; mk_c 10-colgada '# limite: 2
[ -f '"$T"'/m ] && exec sleep 30; : > '"$T"'/m'; rm -f "$T/m"
out=$(dura "$T/d3")
has "dura: hung load" 'CHECK FAIL DURA carga-colgada — .*colgad' "$out"

reset; mk_c 10-x '[ -f '"$T"'/k ] && echo 2 > '"$T"'/xid; : > '"$T"'/k; sleep 1'; rm -f "$T/k"
s=$(date +%s); out=$(env_p bash "$P/dura.sh" --si --segundos 60 "$T/d4" 2>&1); s=$(($(date +%s) - s))
has "dura: new Xid stops and fails" 'CHECK FAIL DURA estabilidad — .*Xid' "$out"
[ $s -lt 40 ] && ok "dura: stops early ($s s)" || mal "dura: stops early ($s s)"

reset; mk_c 10-w '[ -f '"$T"'/w ] && echo 999 > '"$T"'/ws; : > '"$T"'/w; sleep 1'; rm -f "$T/w"
out=$(dura "$T/d5"); has "dura: WindowServer restart" 'CHECK FAIL DURA estabilidad — .*WindowServer' "$out"

reset; mk_c 10-a 'exit 0'; mkdir -p "$T/home/xnvg-prueba/vieja"; echo "minuto 12" > "$T/home/xnvg-prueba/vieja/EN-CURSO"
ln -s "$T/home/xnvg-prueba/vieja" "$T/home/xnvg-prueba/ultima"
out=$(dura "$T/d6"); has "dura: reports the run that never ended" 'anterior no terminó.*minuto 12' "$out"

reset; mk_c 10-a 'exit 0'; out=$(printf 'no\n' | env_p bash "$P/dura.sh" --segundos 3 "$T/d7" 2>&1); rc=$?
has "dura: asks first" 'Cancelado' "$out"; [ ! -e "$T/d7/dura.txt" ] && [ $rc != 0 ] && ok "dura: nothing ran" || mal "dura: nothing ran" "$out"

reset; mk_c 10-no 'exit 2'; out=$(dura "$T/d8"); rc=$?
has "dura: no load ran is not apt" 'CHECK FAIL DURA estabilidad — ninguna carga' "$out"; [ $rc != 0 ] && ok "dura: rc without loads" || mal "dura: rc without loads"

# 30-acc's "0 Xid": only a Xid that appears during the pass is a fault of the pass
mkdir -p "$T/acc"; cp "$X/tools/tanda/run.sh" "$X/tools/tanda/lib-ioreg.sh" "$X/tools/tanda/lib-probes.sh" "$X/tools/tanda/30-acc.sh" "$T/acc/"
acc() { env_p NVG_TANDA_DIR="$T/acc" NVG_TANDA_SIN_CAPTURA=1 NVGMETAL_DIR="$T/nada" bash "$T/acc/run.sh" "$@" 2>&1; }
reset; out=$(acc "$T/a1" 30); has "acc: no Xid passes" '^CHECK PASS ACC Estabilidad' "$out"
reset; echo 2 > "$T/xid"; out=$(acc "$T/a2" 30); has "acc: Xid from before is not this pass's fault" '^CHECK SKIP ACC Estabilidad.*2 Xid anteriores' "$out"
printf '#!/bin/sh\necho 3 > %s\n' "$T/xid" > "$T/acc/10-x.sh"; chmod +x "$T/acc/10-x.sh"
reset; echo 2 > "$T/xid"; out=$(acc "$T/a3" 10 30); has "acc: a new Xid fails" '^CHECK FAIL ACC Estabilidad.*1 Xid nuevos' "$out"
reset; out=$(acc "$T/a4" 10 30); has "acc: a first Xid fails" '^CHECK FAIL ACC Estabilidad.*3 Xid nuevos' "$out"

# 63: the desktop's recovery line. A build that logs it and did not is a fault; an older build or a purged log is not
mk log 'case "$*" in *recovery*) cat '"$T"'/armed;; *) cat '"$T"'/wslog;; esac'
printf 'xx NVGMetal: recovery after a GPU fault %%s xx' > "$T/nuevo.bin"; echo nada > "$T/viejo.bin"
r63() { env_p NVG_ENV_TXT="$T/env.txt" NVG_MTL_BIN="$T/$1" bash "$X/tools/tanda/63-recuperacion.sh" "$T/r63" 2>/dev/null; }
reset; : > "$T/env.txt"; echo "WindowServer: NVGMetal: recovery after a GPU fault armed" > "$T/armed"; echo "WindowServer: hola" > "$T/wslog"
has "63: armed passes" '^CHECK PASS MTL Recuperación armada' "$(r63 nuevo.bin)"
: > "$T/armed"; has "63: a release build without the line fails" '^CHECK FAIL MTL Recuperación armada' "$(r63 nuevo.bin)"
has "63: an older build is a skip" '^CHECK SKIP MTL .*anterior' "$(r63 viejo.bin)"
: > "$T/wslog"; has "63: a purged log is a skip" '^CHECK SKIP MTL .*registro' "$(r63 nuevo.bin)"
echo NVG_RECOVER=0 > "$T/env.txt"; has "63: turned off is a skip" '^CHECK SKIP MTL .*desactivada' "$(r63 nuevo.bin)"
echo NVG_RECOVER=1 > "$T/env.txt"; echo "x NVGMetal: recovery after a GPU fault armed" > "$T/armed"
has "63: forced by env.txt says so" '^CHECK PASS MTL .*env.txt' "$(r63 nuevo.bin)"
rm -f "$F/log"

# the card is shared: in the concurrent phase the filling load leaves what the others used when alone, plus a margin
reset; mk_c 10-vram 'echo "dejar=${NVG_DURA_VRAM_DEJAR:-no}" >> '"$T"'/dejar; sleep 1'; rm -f "$T/dejar"
add_c 20-b 'echo 3072 > '"$T"'/vram; sleep 1; echo 1024 > '"$T"'/vram'
out=$(env_p bash "$P/dura.sh" --si --segundos 3 "$T/d9" 2>&1)
has "dura: the filling load is alone first" '^dejar=no' "$(head -1 "$T/dejar")"
# the peaks are sampled and short loads slip through (reinicio36: 381 MB "asked", CUDA ran out): never under 3 GB
has "dura: then leaves room for the others" '^dejar=4096$' "$(tail -1 "$T/dejar")"
has "dura: says how it shares the card" 'reparto de VRAM.*2048 MB' "$out"
reset; rm -f "$T/dejar"; env_p NVG_DURA_RESERVA=0 bash "$P/dura.sh" --si --segundos 3 "$T/d11" >/dev/null 2>&1
has "dura: what was measured wins when it is more" '^dejar=3584$' "$(tail -1 "$T/dejar")"

# llena.sh: the card filled while three Metal probes run. Wrong data or a crash is the fault; running out of memory is not
llena() { env_p bash "$P/llena.sh" --segundos 2 "$T/$1" 2>&1; }
cuatro() { mk_c 10-vram 'echo "dejar=${NVG_DURA_VRAM_DEJAR:-no}" > '"$T"'/ldejar; sleep 1'; add_c 20-metal-render "${1:-sleep 1}"; add_c 22-metal-texturas "${2:-sleep 1}"; add_c 24-metal-tile "${3:-sleep 1}"; add_c 30-otra ': > '"$T"'/otra'; }
reset; cuatro; rm -f "$T/otra"; out=$(NVG_DURA_VRAM_DEJAR=9999 llena l1); rc=$?
has "llena: clean run passes" '^CHECK PASS DURA vram-llena' "$out"; [ $rc = 0 ] && ok "llena: rc 0" || mal "llena: rc 0 ($rc)" "$out"
has "llena: the filling load takes its 85 %" '^dejar=no$' "$(cat "$T/ldejar")"; [ ! -e "$T/otra" ] && ok "llena: only its four loads" || mal "llena: only its four loads"
reset; cuatro 'sleep 1' 'echo "nvg: texture SPILLED to system memory"; echo "FAIL ws-size RGBA16F 6016x3384: 64 bytes wrong"; exit 1'; out=$(llena l2); rc=$?
has "llena: wrong data fails" '^CHECK FAIL DURA vram-llena — .*datos erróneos.*metal-texturas' "$out"; [ $rc = 1 ] && ok "llena: rc 1" || mal "llena: rc 1 ($rc)" "$out"
has "llena: the whole round is kept" 'SPILLED' "$(cat "$T/l2/sola-metal-texturas/metal-texturas/fallo-1.txt" 2>/dev/null)"
reset; cuatro 'echo "NVGMETAL_RENDER FAIL NVGMTLDevice refused"; sleep 1; exit 1' 'sleep 1' 'echo "a: FAIL 0/4096 wrong, first pixel 0 0 0, status 5"; sleep 1; exit 1'; out=$(llena l3)
has "llena: out of memory is not wrong data" '^CHECK PASS DURA vram-llena — .*sin memoria o rechazadas' "$out"
reset; cuatro 'sleep 1' 'sleep 1' 'echo "a: FAIL 12/4096 wrong, first pixel 0 0 0, status 4"; exit 1'; out=$(llena l4)
has "llena: wrong pixels in tile" '^CHECK FAIL DURA vram-llena — .*metal-tile' "$out"
reset; cuatro 'kill -SEGV $$'; out=$(llena l5)
has "llena: a crash fails" '^CHECK FAIL DURA vram-llena — .*caída.*metal-render' "$out"
reset; cuatro '[ -f '"$T"'/k ] && echo 2 > '"$T"'/xid; : > '"$T"'/k; sleep 1'; rm -f "$T/k"; out=$(env_p bash "$P/llena.sh" --segundos 30 "$T/l6" 2>&1)
has "llena: a new Xid stops it" '^CHECK FAIL DURA vram-llena — .*Xid' "$out"
reset; cuatro; out=$(env_p bash "$P/dura.sh" --si --segundos 3 "$T/d10" 2>&1)
has "dura: includes the full card with the probes" '^CHECK PASS DURA vram-llena' "$out"

# from a checkout the three probes are built again (the ones in bin may predate their diagnostics); the rest is reused
mk xcrun 'while [ $# -gt 1 ]; do [ "$1" != -o ] || { echo nueva > "$2"; exit 0; }; shift; done'
mkdir -p "$T/vieja"; for f in nvgmetal_textures nvgmetal_render nvgmetal_tile nvgmetal_textures.metallib carga_vk; do echo vieja > "$T/vieja/$f"; done
reset; cuatro 'cat "$NVG_PRUEBA_BIN/nvgmetal_render" "$NVG_PRUEBA_BIN/nvgmetal_textures.metallib" > '"$T"'/usadas; sleep 1'
out=$(env_p NVG_PRUEBA_BIN="$T/vieja" bash "$P/llena.sh" --segundos 2 "$T/l7" 2>&1)
has "llena: the probes are built from the source" '^nueva vieja $' "$(tr '\n' ' ' < "$T/usadas")"
rm -f "$F/xcrun"

# 41-videotoolbox: vtenc asks for two key frames, and it keys every MaxKeyFrameInterval frames (read from vtenc.m)
ki=$(sed -n 's/.*MaxKeyFrameInterval, (__bridge CFTypeRef)@\([0-9]*\).*/\1/p' "$X/metal/video/gpu/vtenc.m")
mkdir -p "$T/vt/bin" "$T/vt/bundle/Contents/MacOS" "$T/vt/out"; : > "$T/vt/bundle/Contents/MacOS/NVGVideoDecoder"
cat > "$T/vt/bin/vtenc" <<EOS
#!/bin/sh
n=0; while [ \$# -gt 1 ]; do [ "\$1" != --frames ] || n=\$2; shift; done
k=\$(( (n + $ki - 1) / $ki )); r=PASS; [ \$k -ge 2 ] || r=FAIL
[ ! -f "$T/vt/roto" ] || r=FAIL
echo "\$n samples in 1.00 s (60.0 fps), 1000 bytes (8 kbit/s), format 'avc1', key frames at 0, 0 without NotSync"
echo "decoded \$n of \$n (0 errors), luma PSNR 40.00 dB"
echo "vtenc \$1: \$r"; [ \$r = PASS ]
EOS
printf '#!/bin/sh\nfor o; do :; done; printf "0 aa\\n1 bb\\n" > "$o"\n' > "$T/vt/bin/vtref"; chmod +x "$T/vt/bin/vtenc" "$T/vt/bin/vtref"
vt() { env_p NVG_PRUEBA_BIN="$T/vt/bin" NVGMETAL_BUNDLE="$T/vt/bundle" bash "$X/tools/prueba/cargas/41-videotoolbox.sh" "$T/vt/out" 2>&1; }
reset; out=$(vt); rc=$?; [ $rc = 0 ] && ok "videotoolbox: enough frames for vtenc" || mal "videotoolbox: enough frames for vtenc ($rc)" "$out"
: > "$T/vt/roto"; out=$(vt); has "videotoolbox: a failed encode says why" '^FAIL codificar avc1: key frames at 0.*decoded [0-9]+ of [0-9]+.*PSNR' "$out"

# --- curioso.sh: what a new, curious user does with each feature, hard but short
mk open '[ ! -f '"$T"'/noapp ] || { case "$*" in *"$(cat '"$T"'/noapp)"*) exit 1;; esac; }; echo "$*" >> '"$T"'/abiertas'
mk pgrep 'case "$*" in *WindowServer*) cat '"$T"'/ws;; *Chess*) [ ! -f '"$T"'/ajedrez_antes ] || echo 7; grep -q Chess '"$T"'/abiertas 2>/dev/null && echo 8;; *) echo 9;; esac'
mk pkill 'echo "$*" >> '"$T"'/cerradas'
mk afplay 'exit 0'
printf '#!/bin/sh\ncase "$1" in estado) echo "GPU OK";; informe) f=%s/informe.txt; cat %s/informe.in > "$f"; echo "OK informe en $f (revísalo antes de enviarlo)";; esac\n' "$T" "$T" > "$T/xnvg"
printf '#!/bin/sh\necho "PASS 4 modos y vuelta a 1920x1080 @99"\n' > "$T/modos"; chmod +x "$T/modos"
cur_reset() { reset; rm -f "$T/abiertas" "$T/cerradas" "$T/noapp" "$T/ajedrez_antes"; rm -rf "$T/crash"; mkdir -p "$T/crash"; echo "todo limpio" > "$T/informe.in"; }
curioso() { env_p NVG_CURIOSO_DIALOGO=0 USER=pepito NVG_XNVG="$T/xnvg" NVG_CRASH_DIR="$T/crash" NVG_CURIOSO_REPOSO=0 NVG_CURIOSO_VECES=2 NVG_CURIOSO_APP=0 NVG_CURIOSO_AVISO=0 NVG_CURIOSO_LLENA=1 NVG_CURIOSO_CORTE=1 bash "$P/curioso.sh" "$@" 2>&1; }
base_c() { mk_c 10-vram 'sleep 3'; add_c 20-metal-render "${1:-exit 0}"; add_c 30-vulkan 'exit 0'; add_c 50-opengl 'exit 0'; }
si() { printf 's\ns\ns\ns\ns\ns\n'; }

cur_reset; base_c; out=$(si | curioso "$T/u1"); rc=$?
has "curioso: apt" '^VEREDICTO: APTO' "$out"; [ $rc = 0 ] && ok "curioso: rc 0" || mal "curioso: rc 0 ($rc)" "$out"
has "curioso: includes the quick test" '^CHECK PASS RMP enlace' "$(cat "$T/u1/checks.txt")"
has "curioso: each load once" '^CHECK PASS USO carga-vulkan' "$out"
has "curioso: force-closing apps" '^CHECK PASS USO cierre-forzado — .*1 a medio trabajo' "$out"
has "curioso: several at once" '^CHECK PASS USO varias-a-la-vez' "$out"
has "curioso: open and close" '^CHECK PASS USO abrir-y-cerrar' "$out"
has "curioso: screen modes" '^CHECK PASS USO pantalla-modos — 4 modos' "$out"
has "curioso: apps open and do not crash, without asking" '^CHECK PASS USO app-ajedrez — se abre y no se cae' "$out"
has "curioso: the one thing still to be seen is asked" '^CHECK PASS USO mapas-sin-ruido' "$out"
hasnt "curioso: nothing about sound" 'campanadas|USO audio' "$out"
has "curioso: report without personal data" '^CHECK PASS USO informe' "$out"
has "curioso: stability" '^CHECK PASS USO estabilidad' "$out"
has "curioso: closes what it opened" 'Chess' "$(cat "$T/cerradas")"
[ -d "$T/home/xnu-nvg-work/.gpu-lock" ] && mal "curioso: lock released" || ok "curioso: lock released"

cur_reset; base_c; out=$(printf 'n\n' | curioso "$T/u2"); rc=$?
has "curioso: a no is a fail" '^CHECK FAIL USO mapas-sin-ruido' "$out"; [ $rc != 0 ] && ok "curioso: rc != 0" || mal "curioso: rc != 0"
cur_reset; base_c; out=$(curioso "$T/u2b" </dev/null)
has "curioso: no answer is not verified" '^CHECK SKIP USO mapas-sin-ruido — no verificado' "$out"

cur_reset; base_c; : > "$T/ajedrez_antes"; echo Maps > "$T/noapp"; out=$(si | curioso "$T/u3")
hasnt "curioso: an app that was open stays open" 'Chess' "$(cat "$T/cerradas" 2>/dev/null)"
has "curioso: an app that is not there is skipped" '^CHECK SKIP USO app-mapas' "$out"

cur_reset; base_c; mk open 'echo "$*" >> '"$T"'/abiertas; case "$*" in *Chess*) sleep 1; : > '"$T"'/crash/Chess-1.ips;; esac'; out=$(si | curioso "$T/u4")
has "curioso: an app that crashes fails" '^CHECK FAIL USO app-ajedrez — .*Chess-1.ips' "$out"
mk open '[ ! -f '"$T"'/noapp ] || { case "$*" in *"$(cat '"$T"'/noapp)"*) exit 1;; esac; }; echo "$*" >> '"$T"'/abiertas'

cur_reset; base_c 'echo "FAIL pixel"; exit 1'; out=$(curioso --sin-apps "$T/u5" </dev/null); rc=$?
has "curioso: a failing feature" '^CHECK FAIL USO carga-metal-render — .*FAIL pixel' "$out"; has "curioso: not apt" '^VEREDICTO: NO APTO' "$out"
[ ! -e "$T/abiertas" ] && ok "curioso: --sin-apps opens nothing" || mal "curioso: --sin-apps opens nothing"

cur_reset; base_c; echo "usuario pepito" > "$T/informe.in"; out=$(si | curioso "$T/u6")
has "curioso: the user name in the report fails" '^CHECK FAIL USO informe' "$out"

cur_reset; base_c; add_c 20-metal-render 'echo 2 > '"$T"'/xid'; add_c 30-vulkan ': > '"$T"'/despues'; rm -f "$T/despues"
out=$(si | curioso "$T/u7"); has "curioso: a new Xid stops everything" '^CHECK FAIL USO estabilidad — .*Xid' "$out"
[ ! -e "$T/despues" ] && [ ! -e "$T/abiertas" ] && ok "curioso: no more GPU after the Xid" || mal "curioso: no more GPU after the Xid" "$out"

# the card stays full only after the round that is killed (the second one)
cur_reset; base_c; rm -f "$T/v2"; add_c 10-vram '[ -f '"$T"'/v2 ] && echo 9000 > '"$T"'/vram; : > '"$T"'/v2; sleep 3'; out=$(curioso --sin-apps "$T/u8" </dev/null)
has "curioso: memory not given back after a force-close" '^CHECK FAIL USO cierre-forzado — .*1024 -> 9000' "$out"

# only what failed last time
cur_reset; base_c 'echo "FAIL pixel"; exit 1'; curioso --sin-apps "$T/u9" </dev/null >/dev/null
add_c 20-metal-render 'exit 0'; rm -f "$T/abiertas"
out=$(curioso --solo-fallos "$T/u10" </dev/null); rc=$?
has "solo-fallos: repeats what failed" '^CHECK PASS USO carga-metal-render' "$out"
hasnt "solo-fallos: and nothing else" 'USO (carga-vulkan|carga-opengl|carga-vram|varias|audio|informe)' "$out"
hasnt "solo-fallos: not the quick test" 'lo básico' "$out"; hasnt "solo-fallos: no apps" 'USO app-' "$out"
cur_reset; base_c; curioso --sin-apps "$T/u11" </dev/null >/dev/null
out=$(curioso --solo-fallos "$T/u12" </dev/null); has "solo-fallos: nothing failed" 'nada falló' "$out"

# the question as a window on top (an app window hides the Terminal): one click, "No lo sé" or no click is not verified
dlg() { env_p USER=pepito NVG_XNVG="$T/xnvg" NVG_CRASH_DIR="$T/crash" NVG_CURIOSO_REPOSO=0 NVG_CURIOSO_VECES=1 NVG_CURIOSO_APP=0 NVG_CURIOSO_AVISO=0 NVG_CURIOSO_LLENA=1 NVG_CURIOSO_CORTE=1 NVG_ESTADO="$T/no-hay" bash "$P/curioso.sh" "$@" </dev/null 2>&1; }
for r in 'Sí:PASS USO mapas-sin-ruido' 'No:FAIL USO mapas-sin-ruido' 'No lo sé:SKIP USO mapas-sin-ruido — no verificado \(respuesta: No lo sé\)'; do
  mk osascript 'for q; do :; done; echo "$q" >> '"$T"'/preguntas; echo "'"${r%%:*}"'"'
  cur_reset; base_c; rm -f "$T/preguntas"; out=$(dlg "$T/q1-$casas")
  has "curioso: a click on ${r%%:*}" "^CHECK ${r#*:}" "$out"
done
has "curioso: asks in a window" 'ruido' "$(cat "$T/preguntas")"
mk osascript 'exit 1'
cur_reset; base_c; out=$(printf 'SI\n' | curioso "$T/q2"); has "curioso: typed SI is yes" '^CHECK PASS USO mapas-sin-ruido' "$out"
cur_reset; base_c; out=$(printf 'quizas\nn\n' | curioso "$T/q2b"); has "curioso: an answer it does not know is asked again" '^CHECK FAIL USO mapas-sin-ruido' "$out"
rm -f "$F/osascript"

# --solo-fallos also asks again what nobody answered, and a quick-test failure repeats only its part
cur_reset; base_c; curioso "$T/q3" </dev/null >/dev/null; rm -f "$T/abiertas"
out=$(printf 's\n' | curioso --solo-fallos "$T/q4")
has "solo-fallos: asks again what had no answer" '^CHECK PASS USO mapas-sin-ruido' "$out"
hasnt "solo-fallos: unanswered only, no loads" 'USO carga-' "$out"
mk_t 62-vulkan 'echo "CHECK FAIL VK Video — roto"'; mk_t 10-rmp ': > '"$T"'/rmp; echo "CHECK PASS RMP enlace — ok"'
cur_reset; base_c; curioso --sin-apps "$T/q5" </dev/null >/dev/null
has "curioso: each line of the quick test once" '^1$' "$(grep -c '^CHECK FAIL VK' "$T/q5/checks.txt")"
rm -f "$T/rmp"; out=$(curioso --solo-fallos "$T/q6" </dev/null)
has "solo-fallos: the failed part of the quick test" 'CHECK FAIL VK' "$out"
[ ! -e "$T/rmp" ] && ok "solo-fallos: not its other parts" || mal "solo-fallos: not its other parts" "$out"
mv "$T/tanda/62-vulkan.sh" "$T/tanda/62.no"; mk_t 10-rmp 'echo "CHECK PASS RMP enlace — ok"'

# a run that never ended (hang, closed Terminal): what it did not reach is run too, and the video clip is made again
cur_reset; base_c; add_c 41-videotoolbox 'echo clip > "$1/avc1.mp4"'; curioso "$T/q7" </dev/null >/dev/null
grep -E 'USO (carga-vram|carga-metal-render) ' "$T/q7/checks.txt" > "$T/q7/a" ; mv "$T/q7/a" "$T/q7/checks.txt"; rm -f "$T/abiertas"
out=$(curioso --solo-fallos "$T/q8" </dev/null)
has "solo-fallos: what the unfinished run did not reach" 'USO carga-vulkan' "$out"
hasnt "solo-fallos: not what it had already passed" 'USO carga-metal-render' "$out"
has "solo-fallos: the video apps have their clip" 'video.mp4' "$(cat "$T/abiertas" 2>/dev/null)"

# a checkout keeps its programs between pulls: one older than its source is built again
C=$T/co; mkdir -p "$C/metal/video/gpu" "$C/metal/frontal/tools" "$C/tools/prueba/bin" "$C/tools/tanda/sondas" "$C/native/wsi"
cp "$P/comun.sh" "$C/tools/prueba/"
printf '#!/bin/sh\necho "$NVG_TANDA_PROBES" >> %s\n: > "$(dirname "$0")/bin/nvgvideo_gpu"\n' "$T/compilado" > "$C/tools/prueba/compilar.sh"
al_dia_t() { env_p bash -c '. "$1/tools/prueba/comun.sh"; NVG_PRUEBA_BIN=$1/tools/prueba/bin; al_dia' _ "$C" 2>&1; }
viejo() { touch -t 202001010000 "$C/metal/video/nvg_video.c" "$C/metal/frontal/tools/nvgmetal_present.m" "$C/tools/prueba/compilar.sh"
  echo vieja > "$C/tools/prueba/bin/nvgmetal_present"; : > "$C/tools/prueba/bin/nvgvideo_gpu"; touch -t 202101010000 "$C/tools/prueba/bin/nvgmetal_present" "$C/tools/prueba/bin/nvgvideo_gpu"; rm -f "$T/compilado"; }
mk xcrun 'while [ $# -gt 1 ]; do [ "$1" != -o ] || { echo nueva > "$2"; exit 0; }; shift; done'
viejo; al_dia_t >/dev/null; [ ! -e "$T/compilado" ] && [ "$(cat "$C/tools/prueba/bin/nvgmetal_present")" = vieja ] && ok "al dia: nothing changed, nothing built" || mal "al dia: nothing changed, nothing built"
viejo; touch "$C/metal/video/nvg_video.c"; al_dia_t >/dev/null; has "al dia: a newer source builds, keeping the Metal probes" 'tools/prueba/bin$' "$(cat "$T/compilado" 2>/dev/null)"
viejo; touch "$C/metal/frontal/tools/nvgmetal_present.m"; al_dia_t >/dev/null; has "al dia: a newer Metal probe is built" '^nueva$' "$(cat "$C/tools/prueba/bin/nvgmetal_present")"
mk xcrun 'exit 1'; viejo; touch "$C/metal/frontal/tools/nvgmetal_present.m"; out=$(al_dia_t)
has "al dia: if it does not compile, the old one stays, and says so" 'nvgmetal_present' "$out"; has "al dia: old one kept" '^vieja$' "$(cat "$C/tools/prueba/bin/nvgmetal_present")"
rm -f "$F/xcrun"

# --- the release of macOS 26: what the curious test looks at besides the card
mk sw_vers 'case "$1" in -buildVersion) echo 25G450;; *) cat '"$T"'/macos;; esac'
mk sysctl 'case "$*" in *bootargs*) cat '"$T"'/bootargs;; *) echo "{ sec = 1000, usec = 0 }";; esac'
mk log 'cat '"$T"'/registro 2>/dev/null'
mk kextstat 'echo " 1 0 0 0 0 com.theformidable.xnu-nvg.NVGRM (1) ABC-123 <>"'
printf '#!/bin/sh\ncat %s/hdr.out; exit $(cat %s/hdr.rc)\n' "$T" "$T" > "$T/hdr"; chmod +x "$T/hdr"
printf '#!/bin/sh\ncat %s/pkg.out; grep -q PASS %s/pkg.out\n' "$T" "$T" > "$T/verificar"
rel_reset() { cur_reset; base_c; echo 26.7.5 > "$T/macos"; echo "-v nvgfbhdr=1" > "$T/bootargs"; : > "$T/registro"; rm -f "$T/cudaok"
  echo "Ahora: HDR apagado, modo 1920x1080 99.00 Hz" > "$T/hdr.out"; echo 0 > "$T/hdr.rc"; echo "VERIFICAR PASS" > "$T/pkg.out"; : > "$T/x.pkg"
  rm -rf "$T/inst"; mkdir -p "$T/inst/tanda/b1" "$T/inst/usb/Kexts"; : > "$T/inst/usb/config.plist"; : > "$T/inst/tanda/b1/restore.sh"
  echo "nvggl backup: $T/inst/tanda/b1/restore.sh" > "$T/inst/tanda/nota"; echo "$T/inst/tanda/b1/restore.sh" > "$T/inst/tanda/vuelta-atras.txt"
  printf 'dir=%s\nversion=cand13\nusbbak=%s\nestado=completa\n' "$T/inst/tanda" "$T/inst/usb" > "$T/estado.txt"; }
rel() { curioso_env NVG_ESTADO="$T/estado.txt" NVG_PKG="$T/x.pkg" NVG_VERIFICAR="$T/verificar" NVG_CUDA_OK="$T/cudaok" bash "$P/curioso.sh" "$@" 2>&1; }
curioso_env() { env_p NVG_CURIOSO_DIALOGO=0 USER=pepito NVG_XNVG="$T/xnvg" NVG_CRASH_DIR="$T/crash" NVG_CURIOSO_REPOSO=0 NVG_CURIOSO_VECES=1 NVG_CURIOSO_APP=0 NVG_CURIOSO_AVISO=0 NVG_CURIOSO_LLENA=1 NVG_CURIOSO_CORTE=1 "$@"; }

rel_reset; out=$(echo s | rel "$T/r1"); rc=$?
has "release: the system, as it booted" '^CHECK PASS USO sistema — macOS 26.7.5' "$out"
has "release: HDR offered" '^CHECK PASS USO hdr' "$out"
has "release: the way back is whole" '^CHECK PASS USO vuelta — .*cand13' "$out"
has "release: the .pkg" '^CHECK PASS USO pkg' "$out"
has "release: no screen stall during the run" '^CHECK PASS USO atascos' "$out"
has "release: apt" '^VEREDICTO: APTO' "$out"; [ $rc = 0 ] && ok "release: rc 0" || mal "release: rc 0 ($rc)" "$out"

rel_reset; printf 'x NVGMetal: pipeline state creation failed\ny present stall 6 s\n' > "$T/registro"; echo 1 > "$T/hdr.rc"; echo "macOS dice que esta pantalla NO admite HDR ahora." > "$T/hdr.out"
echo "VERIFICAR FAIL 1 falta x" > "$T/pkg.out"; sed -i 's/completa/incompleta/' "$T/estado.txt"; out=$(rel --sin-apps "$T/r2" </dev/null)
has "release: errors in the log fail" '^CHECK FAIL USO sistema — .*pipeline' "$out"
has "release: a stall fails" '^CHECK FAIL USO atascos' "$out"
has "release: HDR on in the boot-args and not offered fails" '^CHECK FAIL USO hdr' "$out"
has "release: a broken .pkg fails" '^CHECK FAIL USO pkg — VERIFICAR FAIL' "$out"
has "release: an unfinished install fails" '^CHECK FAIL USO vuelta' "$out"

rel_reset; echo "-v" > "$T/bootargs"; echo 1 > "$T/hdr.rc"; rm "$T/x.pkg" "$T/inst/tanda/b1/restore.sh"; out=$(rel --sin-apps "$T/r3" </dev/null)
has "release: HDR off in this package is not a fail" '^CHECK SKIP USO hdr' "$out"
has "release: no .pkg here is a skip" '^CHECK SKIP USO pkg' "$out"
has "release: a missing restore script fails" '^CHECK FAIL USO vuelta — .*restore.sh' "$out"
rel_reset; rm "$T/estado.txt"; out=$(rel --sin-apps "$T/r4" </dev/null); has "release: installed by hand is a skip" '^CHECK SKIP USO vuelta' "$out"

# CUDA needs the user's yes for this boot: the script asks, and writes it only on a yes
rel_reset; out=$(echo s | rel --sin-apps --cuda "$T/r5"); has "cuda: a yes is written for the loaded NVGRM" '^ABC-123$' "$(cat "$T/cudaok" 2>/dev/null)"
rel_reset; out=$(echo n | rel --sin-apps --cuda "$T/r6"); [ ! -e "$T/cudaok" ] && ok "cuda: a no writes nothing" || mal "cuda: a no writes nothing" "$out"

# the new loads: Metal 4 and the macOS 26 fixes, against the installed bundle; NVENC, NVDEC, Optical Flow and OpenCL
mkdir -p "$T/ca/bin" "$T/ca/bundle" "$T/ca/out" "$T/ca/api"
for n in metal4 metal4x metal4rt tahoe reflect; do printf '#!/bin/sh\n[ ! -f %s/ca/roto-%s ] || { echo "section %s FAIL 0/1"; exit 1; }\necho "NVGMETAL_X PASS 1/1"\n' "$T" "$n" "$n" > "$T/ca/bin/nvgmetal_$n"; chmod +x "$T/ca/bin/nvgmetal_$n"; done
carga() { env_p NVG_PRUEBA_BIN="$T/ca/bin" NVGMETAL_BUNDLE="$T/ca/bundle" NVG_VIDEO_API_DIR="$T/ca/api" NVG_CUDA_OK="$T/cudaok" "${@:2}" bash "$P/cargas/$1.sh" "$T/ca/out" 2>&1; }
echo 26.7.5 > "$T/macos"; out=$(carga 26-metal4); rc=$?; [ $rc = 0 ] && ok "metal4: passes" || mal "metal4: passes ($rc)" "$out"
: > "$T/ca/roto-metal4rt"; out=$(carga 26-metal4); has "metal4: says which probe failed" '^FAIL Metal 4: metal4rt$' "$out"
echo 15.8.3 > "$T/macos"; carga 26-metal4 >/dev/null; [ $? = 2 ] && ok "metal4: not on macOS 15" || mal "metal4: not on macOS 15"
echo 26.7.5 > "$T/macos"; out=$(carga 27-macos26); rc=$?; [ $rc = 0 ] && ok "macos26: passes" || mal "macos26: passes ($rc)" "$out"
: > "$T/ca/roto-reflect"; out=$(carga 27-macos26); has "macos26: the reflect probe fails it" '^FAIL macOS 26: reflect$' "$out"
printf '#!/bin/sh\necho OPENCL_PASS\n' > "$T/ca/api/opencl_dylib_gpu"; printf '#!/bin/sh\necho NVENC_PASS\n' > "$T/ca/api/video_api_gpu"; chmod +x "$T/ca/api/"*
rm -f "$T/cudaok"; carga 61-video-api >/dev/null; [ $? = 2 ] && ok "video-api: without --cuda it is skipped" || mal "video-api: without --cuda"
out=$(carga 61-video-api NVG_DURA_CUDA=1); has "video-api: needs the yes of this boot" 'falta el OK' "$out"
echo ABC-123 > "$T/cudaok"; out=$(carga 61-video-api NVG_DURA_CUDA=1); rc=$?; [ $rc = 0 ] && ok "video-api: runs both probes" || mal "video-api: runs both probes ($rc)" "$out"
printf '#!/bin/sh\nexit 1\n' > "$T/ca/api/video_api_gpu"; out=$(carga 61-video-api NVG_DURA_CUDA=1); has "video-api: a failure says which" '^FAIL video_api_gpu' "$out"

# a checkout builds the new probes it never had, not every probe
mk xcrun 'while [ $# -gt 1 ]; do [ "$1" != -o ] || { echo nueva > "$2"; exit 0; }; shift; done'
viejo; : > "$C/metal/frontal/tools/nvgmetal_metal4.m"; : > "$C/metal/frontal/tools/nvgmetal_otra.m"; echo 26.7.5 > "$T/macos"; al_dia_t >/dev/null
has "al dia: a new probe of the test is built" '^nueva$' "$(cat "$C/tools/prueba/bin/nvgmetal_metal4" 2>/dev/null)"
[ ! -e "$C/tools/prueba/bin/nvgmetal_otra" ] && ok "al dia: not the others" || mal "al dia: not the others"
rm -f "$F/xcrun" "$F/sw_vers" "$F/log" "$F/kextstat"
mk sysctl 'echo "{ sec = 1000, usec = 0 }"'

# llena.sh --rapida: only the three probes together
reset; cuatro; out=$(env_p bash "$P/llena.sh" --rapida --segundos 2 "$T/l8" 2>&1)
has "llena --rapida: passes" '^CHECK PASS DURA vram-llena' "$out"; [ ! -e "$T/l8/sola-metal-render" ] && ok "llena --rapida: one phase" || mal "llena --rapida: one phase"

# --- tabla: what we claim against its result
printf 'RMP\tEnlace PCIe\tcorta\t^RMP enlace\t-\nFBR\tGamma\tcorta\t^FBR Gamma\t-\nFBR\tAudio\tmanual\t-\toír el monitor\nMTL\tSparse\tsin-prueba\t-\t-\nVK\tHiDPI\tno-verificado\t-\t-\nVID\tVideo\tcorta\t^VID \t-\n' > "$T/a.tsv"
printf 'PAN\tRotacion\tvalidado\t-\tIsaac, 31-dic\n' >> "$T/a.tsv"
printf 'CHECK PASS RMP enlace — ok\nCHECK SKIP FBR Gamma — nada\nCHECK PASS VID a — ok\nCHECK FAIL VID b — mal\n' > "$T/checks.txt"
out=$(NVG_AFIRMACIONES="$T/a.tsv" bash "$P/tabla.sh" "$T/checks.txt"); rc=$?
has "tabla: passed" 'BIEN.*Enlace PCIe' "$out"; has "tabla: only SKIP" 'SIN RESULTADO.*Gamma' "$out"
has "tabla: manual" 'A MANO.*Audio' "$out"; has "tabla: gap" 'SIN PRUEBA.*Sparse' "$out"
has "tabla: unverifiable" 'NO VERIFICADO.*HiDPI' "$out"; has "tabla: a FAIL wins" 'FALLA.*Video' "$out"
[ $rc != 0 ] && ok "tabla: rc != 0 when a claim fails" || mal "tabla: rc"
has "tabla: confirmed by the user" 'VALIDADO.*Rotacion.*31-dic' "$out"

# the real claim list: well formed, its document current, and every quick claim answered by a real run
A=$P/afirmaciones.tsv
awk -F'\t' '/^#/ || !NF {next} NF != 5 || $3 !~ /^(corta|curioso|dura|validado|manual|sin-prueba|no-verificado)$/ {print NR": "$0; b=1} END {exit b}' "$A" \
  && ok "afirmaciones: format" || mal "afirmaciones: format"
[ "$(bash "$P/tabla.sh" --md)" = "$(cat "$X/docs/PRUEBAS.md" 2>/dev/null)" ] && ok "docs/PRUEBAS.md is current" \
  || mal "docs/PRUEBAS.md is stale: tools/prueba/tabla.sh --md > docs/PRUEBAS.md"
# every pattern names a line some check really prints: a real run of 24-dic plus the checks added since
cat "$X/k1-results/tanda-20261224-164152/checks.txt" "$P/testdata/checks-nuevos.txt" > "$T/reales.txt"
huerfanas=$(awk -F'\t' '/^#/ || !NF {next} $3 == "corta" || $3 == "curioso" || $3 == "dura" {print $4}' "$A" | while IFS= read -r re; do
  sed -E 's/^CHECK [A-Z]+ //' "$T/reales.txt" | grep -qE -- "$re" || echo "$re"; done)
[ -z "$huerfanas" ] && ok "afirmaciones: no orphan pattern" || mal "afirmaciones: patterns with no check" "$huerfanas"

# --- carga_vk on a real Vulkan (lavapipe)
LIB=$(ls /usr/lib/x86_64-linux-gnu/libvulkan.so.1 2>/dev/null | head -1)
VKI=${NVG_VULKAN_INCLUDE:-/usr/include}
if [ -n "$LIB" ] && [ -f "$VKI/vulkan/vulkan.h" ] && ls /usr/share/vulkan/icd.d/*lvp* >/dev/null 2>&1; then
  cc -std=gnu11 -O2 -Wall -Wextra -Werror -I"$VKI" "$P/carga_vk.c" -o "$T/carga_vk" -ldl || mal "carga_vk builds"
  cc -std=gnu11 -O2 -Wall -Wextra -Werror -I"$VKI" -DCARGA_VK_ROMPER "$P/carga_vk.c" -o "$T/carga_rota" -ldl || mal "carga_vk builds (broken)"
  export VK_DRIVER_FILES; VK_DRIVER_FILES=$(ls /usr/share/vulkan/icd.d/*lvp* | head -1)
  out=$("$T/carga_vk" "$LIB" --mib 96 --bloque 32 --segundos 1 2>&1); rc=$?
  d=$("$T/carga_vk" "$LIB" --dejar 99999999 --bloque 32 --segundos 1 2>&1)
  has "carga_vk: no room left still checks two blocks" '^CARGA_VK PASS vueltas=[0-9]+ MiB=64' "$d"
  has "carga_vk: verifies the memory" '^CARGA_VK PASS vueltas=[0-9]+ MiB=96' "$out"; [ $rc = 0 ] || mal "carga_vk rc" "$out"
  out=$("$T/carga_rota" "$LIB" --mib 96 --bloque 32 --segundos 1 2>&1); rc=$?
  has "carga_vk: a changed word is caught" '^CARGA_VK FAIL bloque 1 palabra 5' "$out"; [ $rc = 1 ] || mal "carga_vk broken rc $rc" "$out"
else echo "SKIP carga_vk (no lavapipe or Vulkan headers)"; fi

[ $fail = 0 ] && echo "TEST_PRUEBA PASS" || { echo "TEST_PRUEBA FAIL"; exit 1; }
