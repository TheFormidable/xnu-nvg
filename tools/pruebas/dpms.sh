#!/bin/bash
# DPMS con Isaac delante: apaga la pantalla unos 8 s y la despierta sola. No instala ni reinicia. Sin sudo.
#   dpms.sh       : espera el cerrojo de la GPU, apaga, despierta, mira el registro y pregunta
#   dpms.sh seco  : comprobación sin tocar la pantalla ni el cerrojo
. "$(dirname "$0")/comun.sh"
SECO=; [ "${1:-}" = seco ] && SECO=1
PRED_DPMS='processID == 0 AND eventMessage CONTAINS "NVGFB: DPMS"'
command -v pmset >/dev/null && command -v caffeinate >/dev/null || die "faltan pmset/caffeinate"
if [ -z "$SECO" ]; then
  L=$HOME/xnu-nvg-work/.gpu-lock
  until mkdir "$L" 2>/dev/null; do echo "GPU ocupada por: $(cat "$L/owner" 2>/dev/null || echo '?'). Espero..."; sleep 15; done
  echo "prueba dpms con Isaac" > "$L/owner"; trap fin EXIT; trap 'exit 130' INT TERM HUP
fi
carpeta dpms
estado antes
if [ -n "$SECO" ]; then
  /usr/bin/log show --last 1m --style compact --predicate "$PRED_DPMS" >/dev/null || die "log show falla"
  echo "SECO OK (no se apagó la pantalla)"; exit 0
fi
echo; echo "En 5 s la pantalla se apaga unos 8 s y vuelve sola. No toques nada."
sleep 5
pmset displaysleepnow; sleep 8
caffeinate -u -t 5; sleep 5
/usr/bin/log show --last 2m --style compact --predicate "$PRED_DPMS" > "$O/dpms.txt" 2>&1; sync
if grep -q "DPMS off: ok" "$O/dpms.txt" && grep -q "DPMS on: ok" "$O/dpms.txt"; then r="DPMS PASS (registro: apagó y encendió)"
else r="DPMS FAIL (el registro no muestra apagado y encendido)"; fi
echo "$r" | tee "$O/resultado.txt"
read -r -p "¿Se apagó del todo y volvió la imagen normal? Escribe lo que viste: " a; echo "respuesta: $a" >> "$O/resultado.txt"
estado despues; sync
echo "Listo. Guardado en $O"
