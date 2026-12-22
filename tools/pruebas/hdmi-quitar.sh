#!/bin/sh
# tools/pruebas/hdmi-quitar.sh: separa un cuelgue «al quitar» el HDMI de uno «al ponerlo» (cuelgue del 22-dic 22:40Z).
# Solo lectura, sin sudo ni GPU. Guarda a disco cada segundo (con sync), así un cuelgue no se lleva los datos.
D=${NVG_OUT:-$HOME/xnu-nvg-work/hdmi-quitar-$(date +%Y%m%d-%H%M%S)}
S=${NVG_SECS:-300}
mkdir -p "$D" || exit 1
cat <<TXT

*** Puede colgar el Mac. Guarda tu trabajo y cierra lo que importe. Registro: $D ***
Después de pulsar Enter:
  1. Espera 10 s y DESENCHUFA el HDMI. No lo vuelvas a poner todavía.
  2. Espera 30 s y pulsa Bloq Mayús varias veces: ¿se enciende la luz?
  3. Si responde: espera otros 30 s, enchufa el HDMI y vuelve a probar Bloq Mayús.
  4. Si no responde: apaga con el botón y arranca desde la USB.
  El registro para solo a los $((S / 60)) min. Anota cuándo dejó de responder.
Enter para empezar, Ctrl-C para salir.
TXT
read -r _ || exit 1
log stream --style compact --predicate 'process == "kernel" AND (eventMessage CONTAINS "NVG" OR eventMessage CONTAINS "NVRM" OR eventMessage CONTAINS "NMHDA" OR eventMessage CONTAINS "panic")' > "$D/kernel.log" 2>&1 &
L=$!
caffeinate -dis -t "$S" &
C=$!
trap 'kill $L $C 2>/dev/null; sync' EXIT
trap 'exit 130' INT TERM HUP
i=0
while [ "$i" -lt "$S" ]; do
    {
        date -u '+== %H:%M:%SZ'
        ioreg -rc NVGFramebuffer -d1 -w0 | grep -E '"(NVGFBEDIDValid|nvgfb-flips|nvg-audio|IOFBCurrentPixelClock)"'
    } >> "$D/latido.log" 2>&1
    sync
    i=$((i + 1))
    sleep 1
done
echo "Terminado. Registro en $D"
