#!/bin/zsh
# SPDX-License-Identifier: GPL-3.0-only
# Brave lento con GPU: fps y traza de una página con varias configuraciones de Brave, para saber qué capa frena.
# Brave AISLADO (perfil en /tmp/brave-traza); no toca el de Isaac ni sus ventanas. Usa el cerrojo de la GPU.
# uso: ~/xnu-nvg/tools/pestanas/traza.sh [URL] [modos="gpu sw gl ganesh sincomp sinvsync"]
set -u
URL=${1:-https://theformidable.github.io/xnu-nvg/}; MODOS=(${=${2:-gpu sw gl ganesh sincomp sinvsync}})
D=${0:A:h}; W=$HOME/xnu-nvg-work; LOCK=$W/.gpu-lock; PORT=9336
O=$W/k1-results/traza-$(date +%Y%m%d-%H%M%S); mkdir -p $O
APP="/Applications/Brave Browser.app"
mkdir $LOCK 2>/dev/null || { echo "GPU en uso: $(cat $LOCK/owner 2>/dev/null)"; exit 3; }
echo "traza.sh $$ $(date +%T)" > $LOCK/owner
mios() { pgrep -f -- "--user-data-dir=/tmp/brave-traza" }
cerrar() { local p; p=($(mios)); [[ -z "${p:-}" ]] && return; kill -TERM $p 2>/dev/null; sleep 3; p=($(mios)); [[ -n "${p:-}" ]] && kill -9 $p 2>/dev/null; sleep 1 }
trap 'cerrar; rm -rf /tmp/brave-traza $LOCK' EXIT INT TERM
xid() { /usr/bin/log show --last boot --predicate 'process == "kernel" AND eventMessage CONTAINS "Xid"' 2>/dev/null | grep -c "NVRM.*Xid" }
X0=$(xid)
for m in $MODOS; do
  extra=()
  case $m in
    sw) extra=(--disable-gpu);;
    gl) extra=(--use-angle=gl);;                                   # sin NVGMetal en ANGLE: GL de NVIDIA
    ganesh) extra=(--disable-features=SkiaGraphite);;
    sincomp) extra=(--disable-gpu-compositing);;
    sinvsync) extra=(--disable-gpu-vsync --disable-frame-rate-limit);;
  esac
  cerrar; rm -rf /tmp/brave-traza
  open -na "$APP" --args --user-data-dir=/tmp/brave-traza --remote-debugging-port=$PORT --no-first-run \
    --no-default-browser-check --window-size=1280,900 $extra about:blank
  sleep 6
  echo "== $m ${extra:-}" | tee -a $O/RESUMEN.txt
  perl -e 'alarm 90; exec @ARGV' /usr/bin/python3 -I $D/traza.py $PORT "$URL" $O/$m 2>&1 | tee -a $O/RESUMEN.txt
  cerrar
  X1=$(xid); [[ $X1 != $X0 ]] && { echo "STOP: Xid nuevo ($X0 -> $X1) en modo $m" | tee -a $O/RESUMEN.txt; break; }
done
echo "resultados: $O"
