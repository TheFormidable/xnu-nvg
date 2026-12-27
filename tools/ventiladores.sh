#!/bin/bash
# tools/ventiladores.sh [SEGUNDOS]: registra temperatura, ventilador, P-state, relojes, consumo y quién usa la GPU.
# Solo lee (NVML de NVIDIA por tools/medicion/nvg_gpu.c; si no arranca, ioreg, sin ventilador). No toca ventiladores
# ni relojes. Avisa con 65 °C o más y el ventilador a 0 %. Ctrl-C termina. Registro en ~/xnu-nvg-work/ventiladores.
# Todo va dentro de main para poder ejecutarlo con «git show ...:tools/ventiladores.sh | bash».
main() {
  local every=${1:-5} g=${NVG_GPU:-$HOME/xnu-nvg-work/medicion/bin/nvg-gpu} dir=$HOME/xnu-nvg-work/ventiladores
  local f j temp fan p gr mem mw use why line i=0 warn
  mkdir -p "$dir"; f=$dir/$(date +%Y%m%d-%H%M%S).log
  if [ ! -x "$g" ] && [ -r "$HOME/xnu-nvg/tools/medicion/compilar.sh" ]; then
    bash "$HOME/xnu-nvg/tools/medicion/compilar.sh" </dev/null >/dev/null 2>&1
  fi
  out() { printf '%s\n' "$*"; printf '%s\n' "$*" >>"$f"; }
  num() { printf '%s' "$j" | sed -n "s/.*\"$1\":\(-*[0-9][0-9]*\).*/\1/p"; }
  out "# macOS $(sw_vers -productVersion 2>/dev/null) $(sw_vers -buildVersion 2>/dev/null); registro: $f"
  while :; do
    j=""; [ -x "$g" ] && j=$("$g" -j </dev/null 2>/dev/null)
    if [ -n "$j" ]; then
      temp=$(num temp_c); fan=$(num fan_pct); p=$(num pstate); gr=$(num clock_gr_mhz); mem=$(num clock_mem_mhz)
      mw=$(num power_mw); use=$(num util_gpu); why=$(printf '%s' "$j" | sed -n 's/.*"reasons":"\([^"]*\)".*/\1/p')
      [ "${mw:--1}" -ge 0 ] && mw=$((mw / 1000))
    else
      temp=$(ioreg -r -c NVGAccelerator -d 1 -w0 </dev/null 2>/dev/null | sed -n 's/.*"Temperature(C)"=\([0-9][0-9]*\).*/\1/p' | head -1)
      fan=-1 p=-1 gr=-1 mem=-1 mw=-1 use=-1 why="sin NVML"
    fi
    line="$(date +%H:%M:%S) temp=${temp:--}C ventilador=${fan:--1}% P${p:--1} gr=${gr:--1}MHz mem=${mem:--1}MHz ${mw:--1}W gpu=${use:--1}% motivos=$why"
    out "$line"                                     # -1 = NVML no lo da
    warn=""
    if [ "${temp:-0}" -ge 65 ]; then
      [ "${fan:--1}" = 0 ] && warn="AVISO: ${temp} °C con el ventilador a 0 %"
      [ "${fan:--1}" = -1 ] && warn="AVISO: ${temp} °C y no puedo leer el ventilador: míralo"
    fi
    if [ -n "$warn" ]; then
      out "*** $warn. Cierra lo que use la GPU; si sigue subiendo, apaga el Mac. ***"; printf '\a'
      osascript -e "display notification \"$warn\" with title \"GPU caliente\" sound name \"Basso\"" </dev/null >/dev/null 2>&1
    fi
    if [ $((i % 6)) = 0 ]; then                      # quién usa la GPU y la CPU, cada 6 muestras
      [ -x "$g" ] && "$g" </dev/null 2>/dev/null | sed -n '/procesos/,$p' | tee -a "$f"
      out "  más CPU:"; ps -Ao pid,pcpu,comm -r </dev/null | sed -n '2,7p' | tee -a "$f"
    fi
    i=$((i + 1)); [ -n "${NVG_MUESTRAS:-}" ] && [ "$i" -ge "$NVG_MUESTRAS" ] && break
    sleep "$every"
  done
}
main "$@"
