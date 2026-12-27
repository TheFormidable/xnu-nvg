#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-only
# tools/prueba/llena.sh [--segundos N] [--rapida] [OUT] (--rapida: only the three probes at once): the card nearly full (85 %) while the Metal probes of textures, render and
# tile run (reinicio36: wrong data in all three). Each probe alone with the fill, then the same with NVG_VRAM_GATE=0, then the
# three at once, with and without it. Every failed round is kept whole. Running out of memory is allowed; wrong data, a crash or a hang
# is not. It can make the Mac slow: save your work first. About N seconds (300) plus the time to fill the card.
set -u
. "$(dirname "$0")/comun.sh"
SEG=300; O=; RAPIDA=0
while [ $# -gt 0 ]; do
  case $1 in --segundos) SEG=${2:?}; shift ;; --rapida) RAPIDA=1 ;; -*) sed -n '3,6p' "$0"; exit 2 ;; *) O=$1 ;; esac; shift
done
CARGAS=${NVG_CARGAS_DIR:-$PRUEBA/cargas}; PASO=${NVG_DURA_PASO:-5}; ESPERA=${NVG_LLENA_ESPERA:-15}
SONDAS="metal-texturas metal-render metal-tile"
fichero() { local f; for f in "$CARGAS"/[0-9]*-"$1".sh; do [ -x "$f" ] && { echo "$f"; return 0; }; done; return 1; }
chk() { echo "CHECK $1 DURA vram-llena — $2"; }
hay_driver || { chk SKIP "XnuNvgRM no está cargado"; exit 1; }
lleno=$(fichero vram) || { chk SKIP "falta la carga que llena la memoria"; exit 0; }
hay=(); for n in $SONDAS; do ! fichero "$n" >/dev/null || hay+=("$n"); done
[ ${#hay[@]} -gt 0 ] || { chk SKIP "faltan las sondas de texturas, render y tile"; exit 0; }
O=${O:-$BASE/llena-$(date +%Y%m%d-%H%M%S)}; mkdir -p "$O" || exit 2; O=$(cd "$O" && pwd)
cerrojo || exit 3
# where the probes are: the one given, a checkout's, or the installed package's
if [ -z "${NVG_PRUEBA_BIN:-}" ] && [ ! -x "$PRUEBA/bin/nvgmetal_textures" ]; then
  l=$(readlink /usr/local/bin/xnvg 2>/dev/null) && [ -x "$(dirname "$l")/prueba/bin/nvgmetal_textures" ] && NVG_PRUEBA_BIN=$(dirname "$l")/prueba/bin
fi
PIDS=(); F=
matar() { [ -z "$1" ] || pkill -TERM -P "$1" 2>/dev/null; }
fin_fase() { : > "$O/parar"; [ ${#PIDS[@]} = 0 ] || for p in "${PIDS[@]}"; do matar "$p"; done; matar "$F"; for p in ${PIDS[@]+"${PIDS[@]}"} $F; do wait "$p" 2>/dev/null; done; PIDS=(); F=; }   # never a bare wait: caffeinate lives as long as this script
trap 'soltar' EXIT
trap 'echo interrumpida; fin_fase; exit 130' INT TERM HUP
binarios || exit 2
# from a checkout: the three probes are built again, so that they print what they read wrong; their .metallib is reused
if [ -f "$X/metal/frontal/tools/probe_diag.h" ] && command -v xcrun >/dev/null 2>&1; then
  mkdir -p "$O/bin"; cp -p "$NVG_PRUEBA_BIN"/nvgmetal_* "$NVG_PRUEBA_BIN"/carga_vk "$O/bin/" 2>/dev/null
  for n in textures render tile; do
    xcrun clang -fobjc-arc -O1 -Wall -Wno-deprecated-declarations -I"$X/include" "$X/metal/frontal/tools/nvgmetal_$n.m" -framework Foundation -framework Metal \
      -framework IOKit -framework QuartzCore -framework IOSurface -framework AppKit -o "$O/bin/nvgmetal_$n" 2>> "$O/compilar.txt" ||
      { echo "aviso: no compila nvgmetal_$n; se usa la ya compilada ($O/compilar.txt)"; cp -p "$NVG_PRUEBA_BIN/nvgmetal_$n" "$O/bin/"; }
  done
  export NVG_PRUEBA_BIN=$O/bin
fi
caffeinate -dims -w $$ >/dev/null 2>&1 &
unset NVG_DURA_VRAM_DEJAR   # the fill takes its 85 %, whatever room is left for the probes
x0=$(xid); w0=$(ws_pid); t0=$(date '+%F %T'); motivo=; maxv=0
: > "$O/resumen.txt"; : > "$O/monitor.txt"
# wrong data: a FAIL line that counts wrong bytes, texels or pixels ("0 of" and "0/N" are not)
erroneos() { grep -a FAIL "$1" | grep -qE '(^|[^0-9/])[1-9][0-9]*(/[0-9]+)? ([a-z]+ )*wrong'; }
sin_memoria() { grep -aqE 'refused|OUT_OF|status 0x51|status 5([^0-9]|$)' "$1"; }
bucle() {   # phase folder, probe, script, end time: at least one round
  local d=$1 n=$2 c=$3 fin=$4 k=0 rc r
  mkdir -p "$d/$n"
  while :; do
    ronda "$(limite "$c")" "$c" "$d/$n" > "$d/$n/ronda.txt" 2>&1; rc=$?
    [ ! -e "$O/parar" ] || break
    if [ $rc = 0 ]; then r=bien
    elif [ $rc = 2 ]; then echo nada >> "$d/$n.res"; break
    elif [ $rc = 142 ]; then r=colgada
    elif erroneos "$d/$n/ronda.txt"; then r=erroneos
    elif [ $rc -ge 128 ]; then r=caida
    elif sin_memoria "$d/$n/ronda.txt"; then r=memoria
    else r=otro; fi
    echo $r >> "$d/$n.res"
    [ $r = bien ] || [ $k -ge 20 ] || { k=$((k + 1)); cp "$d/$n/ronda.txt" "$d/$n/fallo-$k.txt"; }
    [ "$(date +%s)" -lt "$fin" ] && [ ! -e "$O/parar" ] || break
  done
}
llenar() { while [ ! -e "$O/parar" ]; do ronda "$(limite "$lleno")" "$lleno" "$O" >> "$1" 2>&1 || sleep 1; done; }
vivas() { local p; for p in "${PIDS[@]}"; do kill -0 "$p" 2>/dev/null && return 0; done; return 1; }
vigilar() {
  local x w v
  x=$(xid); w=$(ws_pid); v=$(vram_mb); [ "${v:-0}" -le $maxv ] || maxv=$v
  echo "$(date +%T) $1 xid=${x:-?} ws=${w:-?} vram_mb=$v" >> "$O/monitor.txt"
  if ! hay_driver; then motivo="el driver ha desaparecido"
  elif [ "${x:-0}" -gt "${x0:-0}" ]; then motivo="Xid nuevo (${x0:-0} -> $x) en $1"
  elif [ "$w" != "$w0" ]; then motivo="WindowServer se reinició en $1"
  fi
}
fase() {   # name, seconds, probes...
  local f=$1 s=$2 n fin; shift 2
  [ -z "$motivo" ] || return 0
  echo "== $f: $* $(date +%T)"; mkdir -p "$O/$f"; rm -f "$O/parar"
  llenar "$O/$f/llenado.txt" & F=$!
  sleep "$ESPERA"
  fin=$(( $(date +%s) + s ))
  for n in "$@"; do bucle "$O/$f" "$n" "$(fichero "$n")" "$fin" & PIDS+=($!); done
  while vivas; do sleep "$PASO"; vigilar "$f"; [ -z "$motivo" ] || break; done
  vigilar "$f"; fin_fase
}
una=$(( SEG / 5 > 0 ? SEG / 5 : 1 ))
if [ $RAPIDA = 1 ]; then fase juntas "$SEG" "${hay[@]}"; else
for n in "${hay[@]}"; do fase "sola-$n" "$una" "$n"; done
# the same without the brake, one at a time: wrong with it and right without it points at the images in system memory
export NVG_VRAM_GATE=0; for n in "${hay[@]}"; do fase "sola-sin-freno-$n" "$una" "$n"; done; unset NVG_VRAM_GATE
fase juntas $(( 2 * una )) "${hay[@]}"
export NVG_VRAM_GATE=0; fase juntas-sin-freno "$una" "${hay[@]}"; unset NVG_VRAM_GATE
fi
# NVGMetal's own lines (what was SPILLED or refused)
if command -v log >/dev/null 2>&1; then perl -e 'alarm 120; exec @ARGV' log show --start "$t0" --style compact --predicate 'eventMessage CONTAINS "NVGMetal:"' > "$O/nvgmetal.log" 2>/dev/null; fi

cuenta() { grep -c "^$2\$" "$1" 2>/dev/null; }
total=0; mem=0; mal=
for d in "$O"/sola-* "$O"/juntas "$O"/juntas-sin-freno; do
  for r in "$d"/*.res; do
    [ -f "$r" ] || continue
    n=$(basename "$r" .res); f=$(basename "$d")
    b=$(cuenta "$r" bien); e=$(cuenta "$r" erroneos); c=$(cuenta "$r" caida); g=$(cuenta "$r" colgada); m=$(cuenta "$r" memoria); o=$(cuenta "$r" otro)
    total=$((total + b + e + c + g + m + o)); mem=$((mem + m))
    echo "$f $n: $b bien, $e con datos erróneos, $c caídas, $g colgadas, $m sin memoria o rechazadas, $o otros fallos" >> "$O/resumen.txt"
    [ "$e" = 0 ] || mal="$mal datos erróneos $n ($f $e);"
    [ "$c" = 0 ] || mal="$mal caída $n ($f $c);"
    [ "$g" = 0 ] || mal="$mal colgada $n ($f $g);"
    [ "$o" = 0 ] || mal="$mal otro fallo $n ($f $o);"
  done
done
cat "$O/resumen.txt"
if [ -n "$motivo" ]; then l=$(chk FAIL "$motivo;$mal")
elif [ -n "$mal" ]; then l=$(chk FAIL "${mal# }")
elif [ $total = 0 ]; then l=$(chk SKIP "ninguna sonda completó una vuelta")
else l=$(chk PASS "$total vueltas sin datos erróneos ($mem sin memoria o rechazadas), VRAM máx $maxv MB"); fi
echo "$l" | tee -a "$O/resumen.txt"
echo "Resultados: $O (resumen.txt, y fallo-N.txt de cada vuelta mala)"
[ -z "$motivo" ] || exit 4
case $l in "CHECK FAIL"*) exit 1 ;; esac
