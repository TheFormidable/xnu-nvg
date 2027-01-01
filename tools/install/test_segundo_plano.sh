#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-only
# Host test (Linux or Mac, no root) of tools/install/segundo_plano.sh and of the download limit of tools/nvidia.sh: what
# does not fit in Installer.app's 600 seconds goes on by itself, from a folder that is gone and with a space in the paths.
set -u
X=$(cd "$(dirname "$0")/../.." && pwd); T=$(cd "$(mktemp -d)" && pwd -P); trap 'rm -rf "$T"' EXIT
F=$T/bin; A="$T/Application Support/paquete"; mkdir -p "$F" "$T/d" "$A/tools/install" "$A/payload"
mk() { printf '#!/bin/bash\n%s\n' "$2" > "$F/$1"; chmod +x "$F/$1"; }
n=0; fail=0; chk() { n=$((n + 1)); if eval "$2"; then echo "PASS $1"; else echo "FAIL $1"; fail=1; fi; }
mk launchctl 'echo "$*" >> "'"$T"'/launchctl"; case $1 in asuser) shift 2; exec "$@";; esac'
mk sudo 'while :; do case $1 in -u) shift 2;; -H) shift;; *) break;; esac; done; exec "$@"'
mk osascript 'echo "$*" >> "'"$T"'/ventanas"'
mk id 'echo 501'; mk caffeinate 'exit 0'; mk plutil 'exit 0'
mk stat 'c=$(cat "'"$T"'/n" 2>/dev/null || echo 0); echo $((c + 1)) > "'"$T"'/n"; [ $c -ge 2 ] && echo ana || echo root'   # nobody logged in at first
cp "$X/tools/install/segundo_plano.sh" "$A/tools/install/"; cp "$X/tools/nvidia.sh" "$A/tools/"
printf '#!/bin/bash\necho "xnvg $* fondo=${XNVG_FONDO:-} en=$(pwd)" >> "%s/xnvg"; exit $(cat "%s/rc")\n' "$T" "$T" > "$A/tools/xnvg"; chmod +x "$A/tools/xnvg"
export PATH=$F:$PATH XNVG_S="$T/Application Support/xnu-nvg" XNVG_DAEMONS=$T/d XNVG_LOG=$T/log XNVG_PAUSA=0
P=$T/d/com.theformidable.xnu-nvg.segundo-plano.plist; SP=$A/tools/install/segundo_plano.sh; mkdir -p "$XNVG_S"

chk "nada en marcha" '! "$SP" activo'
"$SP" poner cuda
chk "cuda: queda puesta para launchd" '"$SP" activo && grep -q "bootstrap system $P" "$T/launchctl"'
chk "cuda: corre el programa del paquete" 'grep -q "<string>$SP</string><string>trabajo</string><string>cuda</string>" "$P"'
echo 0 > "$T/rc"; (mkdir "$T/ida" && cd "$T/ida" && rmdir "$T/ida" && "$SP" trabajo cuda >/dev/null 2>&1)
chk "cuda: espera a que alguien entre y la pone" '[ "$(wc -l < "$T/xnvg")" -eq 1 ] && grep -q "xnvg cuda fondo=1" "$T/xnvg"'
chk "cuda: avisa y no se repite en otro arranque" 'grep -q "CUDA ya está lista" "$T/ventanas" && ! "$SP" activo'
echo 1 > "$T/rc"; : > "$T/xnvg"; "$SP" poner cuda; "$SP" trabajo cuda >/dev/null 2>&1
chk "cuda: tres intentos y dice que el driver sí está" '[ "$(wc -l < "$T/xnvg")" -eq 3 ] && grep -q "El driver está instalado, pero CUDA no" "$T/ventanas" && ! "$SP" activo'

# the download: stopped at its limit with what it has kept, ended by the job
printf 'NV_VER=1\nNV_RUN=n.run\nNV_URL=https://x/n.run\nNV_SHA=%s\n' "$(printf 'hola' | shasum -a 256 | awk '{print $1}')" > "$A/payload/NVIDIA.env"; : > "$A/payload/NVIDIA.sha256"
mk curl 'echo "$*" >> "'"$T"'/curl"; while [ $# -gt 0 ]; do [ "$1" != -o ] || o=$2; [ "$1" != --max-time ] || lim=1; shift; done; [ -n "${lim:-}" ] && { printf ho > "$o"; exit 28; }; printf la >> "$o"'
C=$T/cache; export XNVG_CACHE=$C
XNVG_LIMITE_DESCARGA=$(($(date +%s) + 50)) bash "$A/tools/nvidia.sh" poner "$A/payload" >/dev/null 2>&1; rc=$?
chk "descarga lenta: se deja para después, sin perder lo bajado" '[ $rc = 75 ] && [ "$(cat "$C/n.run.part")" = ho ]'
"$SP" poner descarga "$A/payload"; cp "$P" "$T/p"; S2="$XNVG_S/segundo-plano/tools/install/segundo_plano.sh"
mv "$A" "$A.fuera"   # Installer took the package away
"$S2" trabajo descarga >/dev/null 2>&1
chk "descarga: sigue donde quedó, sin el paquete" '[ "$(cat "$C/n.run")" = hola ]'
chk "descarga: avisa y se quita" 'grep -q "Abre otra vez el instalador" "$T/ventanas" && [ ! -e "$P" ] && [ ! -d "$XNVG_S/segundo-plano" ]'
XNVG_LIMITE_DESCARGA=1 bash "$A.fuera/tools/nvidia.sh" descargar "$A.fuera/payload" >/dev/null 2>&1; rc=$?
chk "descarga: ya bajado, no se baja más" '[ $rc = 0 ] && [ "$(wc -l < "$T/curl")" -eq 2 ]'
[ $fail = 0 ] && echo "TEST_SEGUNDO_PLANO PASS $n" || { echo TEST_SEGUNDO_PLANO FAIL; exit 1; }
