#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-only
# tools/prueba/dura.sh [--minutos N] [--cuda] [--si] [OUT]: the hard test of a release (default 2 h).
#   1. every check in its long version  2. the loads of tools/prueba/cargas all at once, watched every 10 s
#   3. memory given back, and the checks again.  Ends with "VEREDICTO: APTO" or "NO APTO" and the table of claims.
# It can make the Mac slow or hang it: save your work first. --si: do not ask. --cuda: CUDA load too (it also needs
# /Users/Shared/xnu-nvg/cuda-gpu-ok, the UUID of the loaded NVGRM). A new Xid, a WindowServer restart or a load that
# stops answering ends the loads at once. After a hang, the next run says where this one stopped.
set -u
. "$(dirname "$0")/comun.sh"
SEG=7200; SI=0; O=
while [ $# -gt 0 ]; do
  case $1 in
    --minutos) SEG=$(( ${2:?} * 60 )); shift ;;
    --segundos) SEG=${2:?}; shift ;;
    --cuda) export NVG_DURA_CUDA=1 ;;
    --si) SI=1 ;;
    -*) sed -n '3,10p' "$0"; exit 2 ;;
    *) O=$1 ;;
  esac; shift
done
CARGAS=${NVG_CARGAS_DIR:-$PRUEBA/cargas}; PASO=${NVG_DURA_PASO:-10}; REPOSO=${NVG_DURA_REPOSO:-60}
hay_driver || { echo "XnuNvgRM no está cargado: nada que probar"; exit 1; }
if [ $SI = 0 ]; then
  echo "Prueba dura: unos $((SEG / 60)) min más las comprobaciones. Puede dejar el Mac lento o colgarlo: guarda tu trabajo."
  printf 'Escribe si para empezar: '; read -r r || r=
  [ "$r" = si ] || { echo "Cancelado. No se ha probado nada."; exit 3; }
fi
O=${O:-$BASE/dura-$(date +%Y%m%d-%H%M%S)}; mkdir -p "$O" "$BASE" || exit 2; O=$(cd "$O" && pwd)
[ ! -f "$BASE/ultima/EN-CURSO" ] || echo "AVISO: la pasada anterior no terminó (cuelgue o apagado): $(cat "$BASE/ultima/EN-CURSO") — $(cd "$BASE/ultima" && pwd -P)" | tee "$O/anterior.txt"
cerrojo || exit 3
PIDS=()
parar() { touch "$O/parar"; [ ${#PIDS[@]} = 0 ] || for p in "${PIDS[@]}"; do pkill -TERM -P "$p" 2>/dev/null; done; }
trap 'soltar' EXIT
trap 'echo interrumpida; parar; exit 130' INT TERM HUP
rm -f "$O/parar"; rm -f "$BASE/ultima"; ln -s "$O" "$BASE/ultima"
echo "empezada $(date '+%F %T')" > "$O/EN-CURSO"; sync
binarios || exit 2
caffeinate -dims -w $$ >/dev/null 2>&1 &
: > "$O/checks.txt"
di() { echo "$*" | tee -a "$O/dura.txt"; }
chk() { echo "CHECK $1 DURA $2 — $3" | tee -a "$O/checks.txt" "$O/dura.txt"; }
comprobaciones() {   # label, folder
  [ -z "${NVG_DURA_SIN_COMPROBAR:-}" ] || { chk SKIP "comprobaciones-$1" "NVG_DURA_SIN_COMPROBAR: repetición corta de cargas"; return 0; }
  di "== comprobaciones $1 $(date +%H:%M:%S)"
  NVG_TANDA_LARGA=${NVG_TANDA_LARGA:-1} bash "$PRUEBA/corta.sh" "$O/$2" > "$O/$2.txt" 2>&1
  local rc=$?
  grep '^CHECK ' "$O/$2.txt" >> "$O/checks.txt"; grep -E '^(CHECK FAIL|RESULTADO)' "$O/$2.txt" | tee -a "$O/dura.txt"
  [ $rc = 0 ] || grep -q '^CHECK FAIL' "$O/$2.txt" || chk FAIL "comprobaciones-$1" "corta.sh salió con $rc sin decir qué ($2.txt)"
}
comprobaciones antes 1-antes

# --- the loads. A load is one script: exit 0 = a good round, 2 = not available here, else a failure. "# limite: S" = its limit
motivo_de() { { grep -aE '(^|_[A-Z]+ )FAIL' "$1" | head -2; grep -av '^NVG_' "$1" | tail -1; } | head -2 | tr '\n' ';' | cut -c1-200; }
# the most card memory in use while a load runs alone: what it will need next to the others
pico() { local m=0 v; while kill -0 $$ 2>/dev/null; do v=$(vram_mb); [ "${v:-0}" -le "$m" ] || { m=$v; echo "$m" > "$1"; }; sleep "${NVG_DURA_MUESTRA:-1}"; done; }
activas=(); suma=0
for c in "$CARGAS"/[0-9]*.sh; do
  [ -x "$c" ] || continue
  n=$(basename "$c" .sh); n=${n#*-}; mkdir -p "$O/cargas/$n"
  di "== carga $n sola $(date +%H:%M:%S)"
  base=$(vram_mb); echo "${base:-0}" > "$O/cargas/$n.pico"; pico "$O/cargas/$n.pico" & pp=$!
  ronda "$(limite "$c")" "$c" "$O/cargas/$n" > "$O/cargas/$n.sola.txt" 2>&1; rc=$?
  kill "$pp" 2>/dev/null; wait "$pp" 2>/dev/null
  pk=$(cat "$O/cargas/$n.pico" 2>/dev/null)
  [ $rc != 0 ] || [ "$n" = vram ] || [ "${pk:-0}" -le "${base:-0}" ] || suma=$((suma + pk - base))
  case $rc in
    0) activas+=("$c") ;;
    2) chk SKIP "carga-$n" "$(tail -1 "$O/cargas/$n.sola.txt" | cut -c1-200)" ;;
    142) chk FAIL "carga-$n" "colgada ya sola (más de $(limite "$c") s)" ;;
    *) chk FAIL "carga-$n" "falla sola (rc $rc): $(motivo_de "$O/cargas/$n.sola.txt")" ;;
  esac
done

x0=$(xid); w0=$(ws_pid); r0=$(ws_mb); v0=$(vram_mb); FIN=$(( $(date +%s) + SEG )); t0=$(date +%s)
bucle() {   # one load, round after round, until the time is up or it has failed 3 times
  local c=$1 n=$2 l v=0 f=0 rc; l=$(limite "$1")
  while [ ! -e "$O/parar" ] && [ "$(date +%s)" -lt $FIN ] && [ $f -lt 3 ]; do
    echo "$(date +%s) $l" > "$O/cargas/$n.ini"
    ronda "$l" "$c" "$O/cargas/$n" > "$O/cargas/$n.txt" 2>&1; rc=$?
    [ ! -e "$O/parar" ] || break
    if [ $rc = 0 ]; then v=$((v + 1))
    else
      f=$((f + 1)); [ -f "$O/cargas/$n.fallo.txt" ] || { cp "$O/cargas/$n.txt" "$O/cargas/$n.fallo.txt"
        if [ $rc = 142 ]; then echo "colgada (más de $l s)"; else echo "rc $rc (VRAM en uso $(vram_mb) MB): $(motivo_de "$O/cargas/$n.txt")"; fi > "$O/cargas/$n.motivo"; }
    fi
    echo "$v $f" > "$O/cargas/$n.cuenta"
  done
  rm -f "$O/cargas/$n.ini"
}
# sampled peaks miss short allocations (reinicio36: CUDA could not make its context): never leave less than 3 GB
resto=$((suma + ${NVG_DURA_MARGEN:-512})); [ $resto -ge "${NVG_DURA_RESERVA:-3072}" ] || resto=${NVG_DURA_RESERVA:-3072}
export NVG_DURA_VRAM_DEJAR=$((${v0:-0} + resto))
di "reparto de VRAM: en uso ${v0:-?} MB, las otras cargas pidieron $suma MB; carga-vram deja libres $NVG_DURA_VRAM_DEJAR MB de la tarjeta"
di "== ${#activas[@]} cargas a la vez durante $SEG s $(date +%H:%M:%S)"
if [ ${#activas[@]} -gt 0 ]; then
  for c in "${activas[@]}"; do n=$(basename "$c" .sh); n=${n#*-}; rm -f "$O/cargas/$n".{ini,cuenta,motivo,fallo.txt}; bucle "$c" "$n" & PIDS+=($!); done
fi
retiradas=0
vivas() { local p; [ ${#PIDS[@]} = 0 ] || for p in "${PIDS[@]}"; do kill -0 "$p" 2>/dev/null && return 0; done; return 1; }
motivo=
while vivas; do
  sleep "$PASO"
  x=$(xid); w=$(ws_pid); now=$(date +%s); m=$(( (now - t0) / 60 ))
  echo "$((now - t0)) s xid=${x:-?} ws=${w:-?} ws_mb=$(ws_mb) vram_mb=$(vram_mb)" >> "$O/monitor.txt"
  echo "minuto $m de $((SEG / 60)), $(date '+%F %T')" > "$O/EN-CURSO"; sync
  if ! hay_driver; then motivo="el driver ha desaparecido"
  elif [ "${x:-0}" -gt "${x0:-0}" ]; then motivo="Xid nuevo (${x0:-0} -> $x) en el minuto $m"
  elif [ "$w" != "$w0" ]; then motivo="WindowServer se reinició (PID $w0 -> ${w:-ninguno}) en el minuto $m"
  else for i in "$O"/cargas/*.ini; do
      [ -f "$i" ] && read -r a l < "$i" && [ $((now - a)) -gt $((l + 60)) ] && motivo="la carga $(basename "$i" .ini) no responde"
    done; fi
  [ -z "$motivo" ] || { di "PARO: $motivo"; parar; break; }
done
for _ in $(seq 1 30); do vivas || break; sleep 1; done   # a probe stuck in the kernel cannot be killed: do not wait for ever
if [ ${#activas[@]} -gt 0 ]; then
  for c in "${activas[@]}"; do
    n=$(basename "$c" .sh); n=${n#*-}; v=0; f=0
    [ ! -f "$O/cargas/$n.cuenta" ] || read -r v f < "$O/cargas/$n.cuenta"
    [ "$f" -lt 3 ] || retiradas=$((retiradas + 1))
    if [ "$f" -gt 0 ]; then chk FAIL "carga-$n" "$v vueltas bien, $f fallos; $(cat "$O/cargas/$n.motivo" 2>/dev/null)"
    elif [ "$v" -gt 0 ]; then chk PASS "carga-$n" "$v vueltas, 0 fallos"
    else chk SKIP "carga-$n" "no llegó a completar una vuelta"; fi
  done
fi
x=$(xid); w=$(ws_pid)
[ -n "$motivo" ] || { [ "${x:-0}" -le "${x0:-0}" ] || motivo="Xid nuevo (${x0:-0} -> $x)"; }
[ -n "$motivo" ] || { [ "$w" = "$w0" ] || motivo="WindowServer se reinició (PID $w0 -> ${w:-ninguno})"; }
if [ -n "$motivo" ]; then chk FAIL estabilidad "$motivo"
elif [ ${#activas[@]} = 0 ]; then chk FAIL estabilidad "ninguna carga pudo arrancar"
elif [ $retiradas -gt 0 ]; then chk FAIL estabilidad "$retiradas de ${#activas[@]} cargas se retiraron por fallos: no aguantó todo a la vez"
else chk PASS estabilidad "$(( ($(date +%s) - t0) / 60 )) min con todo a la vez: 0 Xid nuevos, WindowServer $w0"
fi

# the card filled while the probes of textures, render and tile run: wrong data there is not running out of memory
if [ -z "$motivo" ]; then
  di "== memoria llena con las sondas $(date +%H:%M:%S)"
  s=${NVG_DURA_LLENA:-300}; [ "$s" -le "$SEG" ] || s=$SEG
  bash "$PRUEBA/llena.sh" --segundos "$s" "$O/llena" > "$O/llena.txt" 2>&1; rc=$?
  grep '^CHECK ' "$O/llena.txt" | tee -a "$O/checks.txt" "$O/dura.txt"
  [ $rc != 4 ] || motivo="la GPU falló con la memoria llena"
fi

# --- after: memory given back, and every check again (not on a GPU that just failed)
sleep "$REPOSO"; r1=$(ws_mb); v1=$(vram_mb)
d="VRAM $v0 -> $v1 MB, WindowServer $r0 -> $r1 MB (tope: +1024 MB cada uno)"
if [ $((v1 - v0)) -gt 1024 ] || [ $((r1 - r0)) -gt 1024 ]; then chk FAIL memoria "no se devuelve: $d"; else chk PASS memoria "$d"; fi
if [ -z "$motivo" ]; then NVG_TANDA_LARGA=0; comprobaciones despues 3-despues; else chk SKIP comprobaciones-despues "no se lanza más GPU tras: $motivo"; fi

rm -f "$O/EN-CURSO"
NVG_AFIRMACIONES=${NVG_AFIRMACIONES:-$PRUEBA/afirmaciones.tsv} bash "$PRUEBA/tabla.sh" "$O/checks.txt" > "$O/tabla.txt" 2>&1
nf=$(grep -c '^CHECK FAIL' "$O/checks.txt")
di "== resumen: $(grep -c '^CHECK PASS' "$O/checks.txt") PASS, $nf FAIL, $(grep -c '^CHECK SKIP' "$O/checks.txt") SKIP"
grep '^CHECK FAIL' "$O/checks.txt"
tail -1 "$O/tabla.txt" | tee -a "$O/dura.txt"
sync
echo "Resultados: $O (tabla.txt: cada cosa que decimos y su resultado). Para avisar de un fallo: xnvg informe"
if [ "$nf" = 0 ] && grep -q '^CHECK PASS' "$O/checks.txt"; then di "VEREDICTO: APTO"; else di "VEREDICTO: NO APTO ($nf fallos)"; exit 1; fi
