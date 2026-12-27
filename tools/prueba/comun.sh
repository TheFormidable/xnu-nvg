# shellcheck shell=bash
# SPDX-License-Identifier: GPL-3.0-only
# tools/prueba/comun.sh: shared by corta.sh and dura.sh (sourced). Works from the repository and from the package.
PRUEBA=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd); X=$(cd "$PRUEBA/../.." && pwd)
TANDA=${NVG_TANDA_DIR:-$X/tools/tanda}
BASE=$HOME/xnvg-prueba
CERROJO=
ioreg_de() { ioreg -r -c "$1" -d 1 -w 0 2>/dev/null; }
xid()     { ioreg_de XnuNvgRM | sed -n 's/.*"xnvg-xid" = {.*"count"=\([0-9]*\).*/\1/p' | head -1; }
ws_pid()  { pgrep -x WindowServer | head -1; }
ws_mb()   { local k; k=$(ps -o rss= -p "$(ws_pid)" 2>/dev/null | tr -d ' '); echo $(( ${k:-0} / 1024 )); }
vram_mb() { local b; b=$(ioreg_de NVGAccelerator | sed -n 's/.*"vramUsedBytes"=\([0-9]*\).*/\1/p' | head -1); echo $(( ${b:-0} / 1048576 )); }
hay_driver() { [ -n "$(ioreg_de XnuNvgRM)" ]; }
# one GPU user at a time (~/xnu-nvg-work/.gpu-lock on the developer's Mac); a lock of ours from before this boot is stale
cerrojo() {
  [ -z "${NVG_PRUEBA_CERROJO:-}" ] || return 0   # corta.sh inside dura.sh
  local l=${TMPDIR:-/tmp}/xnvg-gpu.lock t
  [ ! -d "$HOME/xnu-nvg-work" ] || l=$HOME/xnu-nvg-work/.gpu-lock
  t=$(sysctl -n kern.boottime 2>/dev/null | sed 's/^{ sec = \([0-9]*\).*/\1/')
  case "$(cat "$l/owner" 2>/dev/null)" in "prueba del release"*) [ "$(stat -f %m "$l/owner" 2>/dev/null || echo "$t")" -ge "${t:-0}" ] || rm -rf "$l" ;; esac
  mkdir "$l" 2>/dev/null || { echo "GPU en uso: $(cat "$l/owner" 2>/dev/null || echo 'sin dueño anotado') ($l)"; return 1; }
  echo "prueba del release $$" > "$l/owner"; CERROJO=$l; export NVG_PRUEBA_CERROJO=1
}
soltar() { [ -z "$CERROJO" ] || rm -rf "$CERROJO"; CERROJO=; }
# the probes: the package brings them built (tools/prueba/bin); in a checkout they are built once
binarios() {
  if [ -z "${NVG_PRUEBA_BIN:-}" ]; then
    # a checkout without its own build uses the installed package's programs
    local l; NVG_PRUEBA_BIN=$PRUEBA/bin
    if [ ! -x "$PRUEBA/bin/carga_vk" ] && ! bash "$PRUEBA/compilar.sh"; then
      l=$(readlink /usr/local/bin/xnvg 2>/dev/null) && [ -x "$(dirname "$l")/prueba/bin/carga_vk" ] || return 1
      NVG_PRUEBA_BIN=$(dirname "$l")/prueba/bin
    fi
  fi
  export NVG_PRUEBA_BIN NVG_TANDA_PROBES=${NVG_TANDA_PROBES:-$NVG_PRUEBA_BIN}
}
# the whole tree of a round dies with its limit, or when the loads are stopped
ronda() { perl -e '$t=shift; $p=fork; if (!$p) { setpgrp(0,0); exec @ARGV; exit 127 }
  $SIG{ALRM}=sub { kill "KILL", -$p; exit 142 }; $SIG{TERM}=$SIG{INT}=sub { kill "KILL", -$p; exit 143 };
  alarm $t; waitpid $p, 0; exit($? & 127 ? 128 + ($? & 127) : $? >> 8)' "$@"; }
limite() { local l; l=$(sed -n 's/^# limite: \([0-9]*\).*/\1/p' "$1" | head -1); echo "${l:-600}"; }
# why a round failed, in one line, from its output
motivo_de() { { grep -aE '(^|_[A-Z]+ )FAIL' "$1" | head -2; grep -av '^NVG_' "$1" | tail -1; } | head -2 | tr '\n' ';' | cut -c1-200; }
