#!/bin/bash
# tools/ventiladores.sh [SEGUNDOS]: registra temperatura, ventilador, P-state, relojes, consumo y quién usa la GPU.
# Solo lee (NVML de NVIDIA por tools/medicion/nvg_gpu.c; si no arranca, ioreg, sin ventilador). No toca ventiladores
# ni relojes. UN solo proceso NVML durante toda la medida: abrir NVML sube la tarjeta a P0, y abrirlo en cada muestra
# no la deja bajar. Avisa con 65 °C o más y el ventilador a 0 %. Ctrl-C termina. Registro en ~/xnu-nvg-work/ventiladores.
# Todo va dentro de main para poder ejecutarlo con «git show ...:tools/ventiladores.sh | bash».
# Lo que quedó de las últimas 48 h (solo lectura): cerrojo de GPU, pruebas, pantalla, Xid e informes de consumo.
noche() {
  local w=$HOME/xnu-nvg-work
  echo "== cerrojo de GPU"; ls -ld "$w/.gpu-lock" 2>/dev/null && cat "$w/.gpu-lock/owner" 2>/dev/null
  echo "== arranques y apagados"; { last reboot; last shutdown; } 2>/dev/null | head -8
  echo "== procesos nuestros vivos"; ps -Ao pid,lstart,etime,pcpu,command | grep -E 'xnu-nvg|xnvg|nvg[-_]' | grep -vE 'grep|ventiladores'
  echo "== ficheros tocados (nuevos primero)"
  find "$w" -type f -mtime -2 ! -path '*/ventiladores/*' -exec ls -lt {} + 2>/dev/null | head -40
  echo "== temperaturas más altas anotadas en esos ficheros (grados, fichero)"
  find "$w" -type f -mtime -2 -size -50M ! -path '*/ventiladores/*' \
    -exec grep -IHoE '"Temperature\(C\)"=[0-9]+|"temp_c":[0-9]+|temp=[0-9]+C' {} + 2>/dev/null |
    sed -E 's/^(.*):[^:]*[^0-9]([0-9]+)C?$/\2 \1/' | sort -rn | head -3
  echo "== pantalla y energía"; pmset -g log 2>/dev/null | grep -E 'Display is turned|Entering Sleep|Wake from|DarkWake' | tail -30
  echo "== informes de consumo, cuelgue o caída"
  find /Library/Logs/DiagnosticReports "$HOME/Library/Logs/DiagnosticReports" -type f -mtime -2 -exec ls -lt {} + 2>/dev/null |
    head -20
  echo "== registro del sistema (Xid, parada de presentación, térmico)"
  log show --last 48h --style compact --predicate 'eventMessage CONTAINS "Xid" OR eventMessage CONTAINS "present stall" OR eventMessage CONTAINS "Display not ready" OR eventMessage CONTAINS[c] "thermal pressure"' 2>/dev/null | tail -60
}
# nvg-gpu con la columna del ventilador, compilado aparte desde la rama recién traída.
compilar() {
  local dir=$1 d n=""
  git -C "$HOME/xnu-nvg" show FETCH_HEAD:tools/medicion/nvg_gpu.c >"$dir/nvg_gpu.c" 2>/dev/null ||
    cp "$HOME/xnu-nvg/tools/medicion/nvg_gpu.c" "$dir/nvg_gpu.c" 2>/dev/null || return 1
  for d in "$HOME/xnu-nvg/build" "$HOME/xnu-nvg-work/cuda/build" "$HOME"/xnu-nvg-work/*/build; do
    [ -r "$d/libnvidia-ml.dylib" ] && { n=$d; break; }
  done
  [ -n "$n" ] && xcrun clang -arch x86_64 -O2 -o "$dir/nvg-gpu" "$dir/nvg_gpu.c" -L"$n" -lnvidia-ml -Wl,-rpath,"$n" &&
    codesign -f -s - "$dir/nvg-gpu"
}
# Una línea por muestra: «hora temp W W_lim gr mem P gpu mem enc dec usada libre tx rx motivos ventilador» (nvg-gpu -l);
# sin NVML, la temperatura de ioreg.
muestras() {
  local g=$1 every=$2 t
  if [ -x "$g" ]; then "$g" -l "$every" </dev/null 2>/dev/null
  else
    while :; do
      t=$(ioreg -r -c NVGAccelerator -d 1 -w0 </dev/null 2>/dev/null | sed -n 's/.*"Temperature(C)"=\([0-9][0-9]*\).*/\1/p' | head -1)
      echo "$(date +%H:%M:%S) ${t:--} - - - - - - - - - - - - - sin-NVML -"; sleep "$every"
    done
  fi
}
main() {
  local every=${1:-5} g=${NVG_GPU:-} dir=$HOME/xnu-nvg-work/ventiladores f i=0 warn
  local hora temp w wl gr mem p gpu um enc dec vu vf tx rx why fan
  mkdir -p "$dir"; f=$dir/$(date +%Y%m%d-%H%M%S).log
  if [ -z "$g" ]; then
    compilar "$dir" </dev/null >"$dir/compilar.log" 2>&1
    g=$dir/nvg-gpu; [ -x "$g" ] || g=$HOME/xnu-nvg-work/medicion/bin/nvg-gpu
  fi
  out() { printf '%s\n' "$*"; printf '%s\n' "$*" >>"$f"; }
  out "# macOS $(sw_vers -productVersion 2>/dev/null) $(sw_vers -buildVersion 2>/dev/null); registro: $f"
  out "# referencia en Windows en reposo, monitor encendido (27-dic): P5, unos 12 W; picos breves P0 de 34 a 48 W"
  if [ -z "${NVG_SIN_NOCHE:-}" ]; then
    echo "Recogiendo lo de las últimas 48 h (puede tardar unos minutos)..."
    noche </dev/null >"${f%.log}-noche.txt" 2>&1; out "# últimas 48 h: ${f%.log}-noche.txt"
  fi
  [ -x "$g" ] && "$g" </dev/null 2>/dev/null | sed -n '/procesos/,$p' | tee -a "$f"   # quién usa la GPU, una vez
  muestras "$g" "$every" | while read -r hora temp w wl gr mem p gpu um enc dec vu vf tx rx why fan; do
    [ "$hora" = "#" ] && continue
    [ "$p" = -1 ] && p="-"
    out "$hora temp=${temp}C ventilador=${fan:--}% P$p gr=${gr}MHz mem=${mem}MHz ${w}W gpu=${gpu}% motivos=$why"
    warn=""
    case $temp in ''|*[!0-9]*) ;; *)
      if [ "$temp" -ge 65 ]; then
        case ${fan:--} in
          0) warn="AVISO: $temp °C con el ventilador a 0 %" ;;
          -) warn="AVISO: $temp °C y no puedo leer el ventilador: míralo" ;;
        esac
      fi ;;
    esac
    if [ -n "$warn" ]; then
      out "*** $warn. Cierra lo que use la GPU; si sigue subiendo, apaga el Mac. ***"; printf '\a'
      osascript -e "display notification \"$warn\" with title \"GPU caliente\" sound name \"Basso\"" </dev/null >/dev/null 2>&1
    fi
    if [ $((i % 12)) = 0 ]; then out "  más CPU:"; ps -Ao pid,pcpu,comm -r </dev/null 2>/dev/null | sed -n '2,7p' | tee -a "$f"; fi
    i=$((i + 1)); [ -n "${NVG_MUESTRAS:-}" ] && [ "$i" -ge "$NVG_MUESTRAS" ] && break
  done
}
main "$@"
