#!/bin/bash
# Prueba del audio HDMI (NMHDA), con Isaac delante. No correr con sudo: el guion pide la clave.
. "$(dirname "$0")/comun.sh"
[ "$(sysctl -n debug.nmhda_on 2>/dev/null)" = 0 ] || die "NMHDA no está cargado y apagado (debug.nmhda_on no es 0); reinicia con la USB"
echo "Guarda tu trabajo: si el Mac se cuelga, apágalo con el botón y arranca otra vez con la USB (F12);"
echo "NMHDA vuelve apagado solo. Si no hubiera imagen: el primer bloque de ~/xnu-nvg-work/wt-diario/k1-results/reinicio17-prep/LEEME.md."
read -r -p "Enter para activar, Ctrl+C para salir. " _
sudo -v || die "sin sudo"
carpeta audio-hdmi
estado antes
P=""; fin() { [ -n "$P" ] && kill $P 2>/dev/null; sync; }; trap fin EXIT
/usr/bin/log stream --style compact --predicate "($PRED) AND processID == 0" > "$O/vivo.log" 2>&1 & P=$!
( while :; do sync; sleep 1; done ) & P="$P $!"
sleep 2; echo "activando $(date)" >> "$O/pasos.txt"; sync
sudo sysctl debug.nmhda_on=1 2>&1 | tee -a "$O/pasos.txt"; sync
sleep 20
estado despues
echo
echo "Ahora: Ajustes > Sonido > Salida y elige la pantalla NVIDIA (MSI MP242L, HDMI)."
read -r -p "Enter cuando esté elegida (o si no aparece). " _
echo "Debes oír TRES campanadas (Glass) y la frase «prueba de audio por HDMI» por los altavoces o auriculares del MONITOR, no por el Mac."
for i in 1 2 3; do afplay /System/Library/Sounds/Glass.aiff; done; say "prueba de audio por HDMI"
read -r -p "¿Qué pasó? (se oyó / no se oyó / no aparece la salida / otra cosa): " a
echo "respuesta: $a" >> "$O/pasos.txt"
estado final
echo "Para volver atrás: elige «Altavoces internos» en Ajustes > Sonido y reinicia con la USB (NMHDA no admite 0)."
