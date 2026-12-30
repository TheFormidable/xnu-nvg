#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-only
# tools/pruebas/brave-traza.sh: Brave lento con la traza D5b (NVG_CB_TRACE=1, 8b415f67). Sin instalar ni reiniciar, unos 3 min.
# Pone NVG_CB_TRACE=1 en /Users/Shared/xnu-nvg/env.txt solo mientras dura (lo leen los procesos Metal que arrancan
# después: el Brave de la prueba), abre un Brave aislado en la página del proyecto, con GPU y con --disable-gpu,
# y mide reposo, desplazamiento y 6 pestañas nuevas: rAF de la página, líneas «nvg: slow» y «command buffer phases»
# del registro, y flips de NVGFB (registra 1 de cada 64). Al salir (también con Ctrl+C) quita la línea, cierra solo
# su Brave y suelta el cerrojo. El proceso GPU de Brave (sandbox) no lee env.txt: la traza le llega por open --env y sus
# líneas por su stderr (brave-gpu.stderr). Para al primer Xid nuevo. Nada queda en segundo plano: Brave se abre con open -na.
# Uso: tools/pruebas/brave-traza.sh   (pide la contraseña para env.txt)
. "$(dirname "$0")/comun.sh"
APP="/Applications/Brave Browser.app"; PORT=9336; UD=/private/tmp/brave-traza; E=/Users/Shared/xnu-nvg/env.txt
PY="$R/tools/pruebas/brave_fps.py"; PP="$R/tools/pestanas/pestanas.py"; URL=https://theformidable.github.io/xnu-nvg/
[ -d "$APP" ] || die "no está $APP"
sudo -v || die "env.txt se escribe con sudo"
grep -q '^NVG_CB_TRACE=' "$E" && die "$E ya lleva NVG_CB_TRACE: quítalo a mano o avisa"
carpeta brave-traza
cerrojo brave-traza
mine() { pgrep -f -- "--user-data-dir=$UD"; }
cerrar() { local p i; p=$(mine); [ -z "$p" ] && return 0; kill -TERM $p 2>/dev/null
  for i in $(seq 1 80); do [ -z "$(mine)" ] && break; sleep 0.1; done
  p=$(mine); [ -n "$p" ] && kill -9 $p 2>/dev/null; sleep 1; }
quitar() { [ -f "$E" ] && grep -q '^NVG_CB_TRACE=' "$E" && sudo sed -i '' '/^NVG_CB_TRACE=/d' "$E"; }
salir() { cerrar; rm -rf "$UD"; quitar; fin; }
trap salir EXIT; trap 'exit 130' INT TERM HUP
lim() { perl -e 'alarm shift; exec @ARGV' "$@"; }   # límite de tiempo por paso, sin hijos en segundo plano
xid() { /usr/bin/log show --last boot --predicate 'process == "kernel" AND eventMessage CONTAINS "Xid"' 2>/dev/null | grep -c "NVRM.*Xid"; }
mark() { echo "$1 $(date '+%Y-%m-%d %H:%M:%S')" >> "$O/marcas.txt"; }
X0=$(xid); echo "xid0 $X0" > "$O/marcas.txt"; T0=$(date '+%Y-%m-%d %H:%M:%S')
echo NVG_CB_TRACE=1 | sudo tee -a "$E" > /dev/null || die "no puedo escribir $E"
mark escritorio_ini; sleep 10; mark escritorio_fin
for modo in gpu sw; do
  extra=(); [ $modo = sw ] && extra=(--disable-gpu)
  rm -rf "$UD"
  lim 20 open -na "$APP" --env NVG_CB_TRACE=1 --stderr "$O/brave-$modo.stderr" --args --user-data-dir="$UD" --remote-debugging-port=$PORT --no-first-run --no-default-browser-check \
    --disable-features=BraveRewards --window-size=1280,900 "${extra[@]+"${extra[@]}"}" about:blank || die "no abre Brave"
  sleep 6
  for c in idle scroll newtab; do
    mark ${modo}_${c}_ini
    lim 45 python3 -I "$PY" $PORT $c "$O/$modo-$c.json" "$PP" > "$O/$modo-$c.out" 2>&1; echo "$modo $c rc=$? $(cut -c1-160 "$O/$modo-$c.out" | tail -1)"
    mark ${modo}_${c}_fin
  done
  if [ $modo = gpu ]; then   # muestra del proceso GPU de Brave mientras se desplaza (solo lectura, 8 s)
    G=$(ps -axo pid=,ppid=,args= | awk -v m=" $(mine | tr '\n' ' ')" '/--type=gpu-process/ && index(m, " " $2 " ") {print $1; exit}')
    lim 30 python3 -I "$PY" $PORT muestra "$O/gpu-muestra.json" "$PP" > /dev/null 2>&1
    [ -n "$G" ] && { mark muestra_ini; lim 40 sample "$G" 8 -file "$O/gpu-muestra.txt" >/dev/null 2>&1; mark muestra_fin; }
  fi
  cerrar
  X1=$(xid); [ "$X1" != "$X0" ] && { echo "PARO: Xid nuevo ($X0 -> $X1)"; mark "xid $X1"; break; }
done
quitar; mark fin; echo "xid_fin $(xid)" >> "$O/marcas.txt"
T1=$(date '+%Y-%m-%d %H:%M:%S')
lim 120 /usr/bin/log show --style compact --start "$T0" --end "$T1" --predicate 'eventMessage CONTAINS "nvg: slow" OR eventMessage CONTAINS "command buffer phases"' 2>/dev/null | grep -v '^Timestamp' > "$O/traza.log"
cat "$O"/brave-*.stderr 2>/dev/null | grep -E 'nvg: (slow|command buffer phases)' >> "$O/traza.log"   # el proceso GPU de Brave (sandbox) no lee env.txt ni llega al registro
lim 120 /usr/bin/log show --style compact --start "$T0" --end "$T1" --predicate 'process == "kernel" AND eventMessage CONTAINS "flip_ext #"' 2>/dev/null \
  | sed -n 's/^[0-9-]* \([0-9:.]*\).*flip_ext #\([0-9]*\).*/\1 \2/p' > "$O/flips.txt"
echo; echo "== rAF (fps, p50/max ms) =="
for f in "$O"/*-idle.json "$O"/*-scroll.json; do [ -f "$f" ] && python3 -I -c 'import json,sys; d=json.load(open(sys.argv[1])).get("raf",{}); print(sys.argv[1].rsplit("/",1)[1], d.get("fps"), d.get("p50"), d.get("max"))' "$f"; done
echo "== traza: $(grep -c 'nvg: slow' "$O/traza.log") «slow», $(grep -c 'phases' "$O/traza.log") «phases» =="
grep -o 'nvg: slow [a-z>-]* *[a-z ]*' "$O/traza.log" | sort | uniq -c | sort -rn | head -8
grep 'phases' "$O/traza.log" | tail -2 | cut -c1-400
echo "== flips registrados (1 de 64): $(wc -l < "$O/flips.txt" | tr -d ' ') =="
echo "Xid: $X0 -> $(xid). Listo. Guardado en $O"
