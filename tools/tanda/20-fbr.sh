#!/bin/bash
# tools/tanda/20-fbr.sh OUT: NVG-FBR rows with no GPU note yet (tools/paridad_pct.py). Reads ioreg and this boot's log; the one
# action is DPMS: the display sleeps 5 s and is woken again (pmset displaysleepnow + caffeinate -u). TANDA_DPMS=0 skips it.
# No sudo, no windows, < 1 min.
set -u
O=${1:?carpeta de resultados}; mkdir -p "$O" || exit 2
lim() { perl -e 'alarm shift; exec @ARGV' "$@"; }
ck() { echo "CHECK $1 FBR $2 — $3"; }
fblog() { lim 60 log show --style compact "$@" --predicate 'eventMessage CONTAINS "NVGFB:"' 2>/dev/null | grep -v '^Timestamp'; }
BA=$(sysctl -n kern.bootargs)
FB=$(lim 20 ioreg -rxw0 -c NVGFramebuffer -d1 2>/dev/null); echo "$FB" > "$O/fbr-ioreg.txt"
LOG=$(fblog --last boot); echo "$LOG" | tail -400 > "$O/fbr-log.txt"
n() { printf '%s\n' "$LOG" | grep -c "$1"; }

# Gamma: opt-in (nvgfbgamma=1); WindowServer loads the display's ColorSync table at login
case "$BA" in
  *nvgfbgamma=1*) a=$(n 'gamma: .*table applied'); r=$(n 'gamma: refused\|gamma: .*previous LUT kept')
     if [ "$a" -gt 0 ] && [ "$r" = 0 ]; then ck PASS "Gamma (LUT)" "$a tablas aplicadas, 0 rechazadas"
     else ck FAIL "Gamma (LUT)" "$a aplicadas, $r rechazadas o fallidas"; fi;;
  *) ck SKIP "Gamma (LUT)" "apagado en este arranque (nvgfbgamma=1 lo enciende)";;
esac

ck SKIP "VRR" "el MSI MP242L no tiene VRR: no se puede validar en este equipo"

hdr=$(printf '%s\n' "$FB" | sed -n 's/.*"nvg-hdr" = \(.*\)/\1/p' | head -1 | cut -c1-160)
if [ -n "$hdr" ]; then ck PASS "HDR: leer capacidad" "nvg-hdr = $hdr"; else ck FAIL "HDR: leer capacidad" "nvg-hdr ausente en NVGFramebuffer"; fi

# DPMS: head off and on again through the framebuffer's power state
if [ "${TANDA_DPMS:-1}" = 0 ]; then ck SKIP "DPMS" "TANDA_DPMS=0"
else
  t0=$(date '+%Y-%m-%d %H:%M:%S'); echo "(la pantalla se apaga 5 s y vuelve sola)" >&2
  pmset displaysleepnow >/dev/null 2>&1; sleep 5; caffeinate -u -t 2 >/dev/null 2>&1; sleep 4
  d=$(fblog --start "$t0"); echo "$d" > "$O/fbr-dpms.txt"
  off=$(printf '%s\n' "$d" | grep -c 'DPMS off: ok'); on=$(printf '%s\n' "$d" | grep -c 'DPMS on: ok'); bad=$(printf '%s\n' "$d" | grep 'DPMS' | grep -vc ': ok')
  if [ "$off" -gt 0 ] && [ "$on" -gt 0 ] && [ "$bad" = 0 ]; then ck PASS "DPMS" "cabezal apagado y encendido (off $off, on $on)"
  elif [ "$off$on$bad" = 000 ]; then ck FAIL "DPMS" "pmset displaysleepnow no llegó al framebuffer (sin líneas DPMS)"
  else ck FAIL "DPMS" "off $off, on $on, fallos $bad: $(printf '%s\n' "$d" | grep DPMS | tail -2 | tr '\n' ' ' | cut -c1-160)"; fi
fi

# Rotation: tools/k1_auto.sh (k1_diario step 6) turns 90 and back in this boot; DSR is refused by NVKMS (no row change)
ok=$(n 'rotation 0x[0-9a-f]*: sizes in place'); bad=$(n 'never came back')
if [ "$ok" -gt 0 ] && [ "$bad" = 0 ]; then ck PASS "Rotación y DSR" "rotación: $ok giros con tamaños correctos; DSR sigue sin escalado de cabezal"
elif [ "$bad" -gt 0 ]; then ck FAIL "Rotación y DSR" "$bad giros sin volver la pantalla en 10 s"
else ck SKIP "Rotación y DSR" "no hubo giro en este arranque (k1_auto.sh lo hace)"; fi

ck SKIP "Cola de bloques VRAM por clase y borrado por CE" "lo hace el PMA del RM; sin lectura directa desde el usuario"
