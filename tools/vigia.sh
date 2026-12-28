# SPDX-License-Identifier: GPL-3.0-only
# vigia.sh: sourced by tanda_candidato.sh. Keeps tools/ventiladores.sh (one NVML reader, read only) running all along
# the tanda and stops the whole tanda when it writes «*** AVISO» (65 C with the fan stopped or unreadable) or when no
# temperature arrives for 60 s.
vigia_hijos() {   # <pid> <skip>: its descendants, leaves first, without <skip> and its own
  local c; for c in $(pgrep -P "$1" 2>/dev/null); do [ "$c" = "$2" ] || { vigia_hijos "$c" "$2"; echo "$c"; }; done
}
vigia_bucle() {   # <tanda pid> <output of ventiladores.sh> <stop file>; run it in the background
  local yo n antes=0 quieto=0 why= h
  yo=$(exec sh -c 'echo $PPID')
  while kill -0 "$1" 2>/dev/null; do
    why=$(grep -m1 '^\*\*\* AVISO' "$2" 2>/dev/null)
    n=$(grep -c ' temp=[0-9]' "$2" 2>/dev/null)
    if [ "${n:-0}" -gt $antes ]; then antes=$n; quieto=0; else quieto=$((quieto + 1)); fi
    [ $quieto -lt "${VIGIA_MUDO_N:-60}" ] || why="60 s sin lectura de temperatura"
    [ -z "$why" ] || break
    sleep "${VIGIA_CADA:-1}"
  done
  [ -n "$why" ] || return 0
  echo "$why" > "$3"
  printf '\a\n*** PARADA: %s\nCorto la tanda. Cierra las apps que queden abiertas; si sigue subiendo, apaga el Mac. ***\n' "$why" >&2
  h=$(vigia_hijos "$1" "$yo")
  kill -TERM "$1" 2>/dev/null   # queued in the tanda until its foreground child ends, so no further step starts
  [ -z "$h" ] || kill -TERM $h 2>/dev/null
  sleep 3; kill -KILL $h $(vigia_hijos "$1" "$yo") 2>/dev/null
}
vigia_empieza() {   # <checkout> <log dir>: VENT, VIGIA and NVG_LECTURAS; SINGPU holds the reason not to load the GPU
  local i; SINGPU=; VIGIA=
  export NVG_LECTURAS="$2/ventiladores.out"
  [ -n "${NVG_GPU:-}" ] || { bash "$1/tools/medicion/compilar.sh" "$2/bin" > "$2/medicion.log" 2>&1; export NVG_GPU="$2/bin/nvg-gpu"; }
  NVG_SIN_NOCHE=1 bash "$1/tools/ventiladores.sh" 5 > "$NVG_LECTURAS" 2>&1 & VENT=$!
  for i in $(seq 40); do grep -qE ' temp=[0-9]|^\*\*\* AVISO' "$NVG_LECTURAS" 2>/dev/null && break; sleep 1; done
  if grep -q '^\*\*\* AVISO' "$NVG_LECTURAS"; then SINGPU=$(grep -m1 '^\*\*\* AVISO' "$NVG_LECTURAS")
  elif ! grep -q ' temp=[0-9]' "$NVG_LECTURAS"; then SINGPU="no llega ninguna lectura de temperatura ($NVG_LECTURAS)"
  else grep -m1 ' temp=[0-9]' "$NVG_LECTURAS"; vigia_bucle $$ "$NVG_LECTURAS" "$2/PARADA" & VIGIA=$!; fi
}
vigia_fin() {   # <log dir>: at the tanda's exit; after a stop the watchdog is left to finish its work
  local h
  [ -n "${VIGIA:-}" ] && [ ! -f "$1/PARADA" ] && kill "$VIGIA" 2>/dev/null
  [ -n "${VENT:-}" ] || return 0
  h=$(vigia_hijos "$VENT" 0); kill "$VENT" $h 2>/dev/null; return 0
}
