#!/bin/zsh
# SPDX-License-Identifier: GPL-3.0-only
# Lentitud al abrir «Nueva pestaña» en Brave, con métricas y A/B de GPU. Prueba de GPU: usa el cerrojo.
# Arranca Brave AISLADO (perfil en /tmp, no toca el de Isaac) en cada modo, mide con pestanas.py y, durante la ráfaga,
# toma un sample del proceso GPU (pilas: dónde se va el tiempo) y del browser. Guarda log de NVG y Xid de la ventana.
# Modos: gpu (normal, NVGMetal/ANGLE), sw (--disable-gpu: sin nuestra pila; si aquí va rápido, la causa es nuestra).
# uso: ~/xnu-nvg/tools/pestanas/pestanas.sh [SEQ=10] [RAFAGA=8] [REPETICIONES=3] [modos="gpu sw"]
set -u
SEQ=${1:-10}; RAF=${2:-8}; REP=${3:-3}; MODOS=(${=${4:-gpu sw}})
D=${0:A:h}; W=$HOME/xnu-nvg-work; LOCK=$W/.gpu-lock; PORT=9334
O=$W/k1-results/pestanas-$(date +%Y%m%d-%H%M%S); mkdir -p $O
APP="/Applications/Brave Browser.app"; [[ -d $APP ]] || { echo "falta $APP"; exit 2; }
mkdir $LOCK 2>/dev/null || { echo "GPU en uso: $(cat $LOCK/owner 2>/dev/null)"; exit 3; }
echo "pestanas.sh $(date +%T)" > $LOCK/owner
brave_pids() { pgrep -f -- "--user-data-dir=/tmp/brave-pestanas" }
# SIGTERM first (the GPU process then exits normally: NVG_CB_TRACE prints its phases at exit), -9 after 8 s
cerrar() { local p i; p=($(brave_pids)); [[ -z "${p:-}" ]] && return; kill -TERM $p 2>/dev/null
  for i in $(seq 1 80); do [[ -z "$(brave_pids)" ]] && break; sleep 0.1; done
  p=($(brave_pids)); [[ -n "${p:-}" ]] && kill -9 $p 2>/dev/null; sleep 1 }
trap 'cerrar; rm -rf $LOCK' EXIT INT TERM
# contexto del arranque
{ date; sw_vers; uname -a; sysctl -n machdep.cpu.brand_string
  echo "--- env.txt"; cat /Users/Shared/xnu-nvg/env.txt 2>/dev/null
  echo "--- kexts"; kmutil showloaded 2>/dev/null | grep -iE 'nvg|nvidia|xnu' 
  echo "--- boot-args"; nvram boot-args 2>/dev/null
  echo "--- nvg-gpu"; [[ -x $W/medicion/bin/nvg-gpu ]] && $W/medicion/bin/nvg-gpu 2>&1 | head -40
  echo "--- carga"; uptime; top -l 1 -n 8 -o cpu -stats pid,command,cpu,mem 2>/dev/null | tail -10
} > $O/contexto.txt 2>&1
pmset -g therm >> $O/contexto.txt 2>&1
for modo in $MODOS; do for r in $(seq 1 $REP); do
  T=$O/$modo-$r; cerrar; rm -rf /tmp/brave-pestanas; ini=$(date "+%Y-%m-%d %H:%M:%S")
  extra=(); [[ $modo == sw ]] && extra=(--disable-gpu --disable-gpu-compositing)
  args=(--user-data-dir=/tmp/brave-pestanas --remote-debugging-port=$PORT --no-first-run
        --no-default-browser-check --disable-features=BraveRewards $extra about:blank)
  # PESTANAS_STDERR=1: Brave started directly, its stderr (and its GPU process's: NVG_CB_TRACE's phases, which the
  # GPU process cannot put in the unified log) kept in $T.stderr.txt; Brave is not one of the jobs waited for below
  if [[ ${PESTANAS_STDERR:-0} == 1 ]]; then ( "$APP/Contents/MacOS/Brave Browser" $args 2> $T.stderr.txt >/dev/null & )
  else open -na "$APP" --args $args; fi
  sleep 6
  /usr/bin/python3 -I $D/pestanas.py $PORT $SEQ $RAF $T > $T.txt 2>&1 &
  py=$!
  # sample del GPU y del browser durante la ráfaga (5 s)
  for _ in $(seq 1 600); do [[ -f $T.rafaga_ini ]] && break; kill -0 $py 2>/dev/null || break; sleep 0.1; done
  if [[ -f $T.rafaga_ini ]]; then
    read g b < $T.rafaga_ini
    [[ ${g:-0} != 0 ]] && sample $g 5 -file $T.sample-gpu.txt >/dev/null 2>&1 &
    [[ ${b:-0} != 0 ]] && sample $b 5 -file $T.sample-browser.txt >/dev/null 2>&1 &
  fi
  # pestanas.py and the two samples, bounded: 180 s, then the measurement is stopped
  for _ in $(seq 1 1800); do kill -0 $py 2>/dev/null || break; sleep 0.1; done
  kill -0 $py 2>/dev/null && { echo "  pestanas.py sin terminar en 180 s: parado" | tee -a $T.txt; kill $py 2>/dev/null; }
  wait
  cat $T.txt
  cerrar
  /usr/bin/log show --style compact --start "$ini" --predicate 'subsystem BEGINSWITH "com.theformidable" OR eventMessage CONTAINS[c] "xid" OR eventMessage CONTAINS "NVRM" OR eventMessage CONTAINS "nvg: command buffer phases"' > $T.log.txt 2>/dev/null
  echo "  log NVG: $(wc -l < $T.log.txt) líneas, Xid: $(grep -ci 'xid' $T.log.txt)"
done; done
cerrar
/usr/bin/python3 -I $D/comparar.py $O > $O/RESUMEN.txt; cat $O/RESUMEN.txt
echo "resultados: $O"
