#!/bin/bash
# Prueba del audio HDMI (NMHDA), con Isaac delante. No correr con sudo: el guion pide la clave.
. "$(dirname "$0")/comun.sh"
# Uso: audio.sh [estado]   sin argumento sube UN paso (1 a 4); "estado" solo lee (úsalo tras un cuelgue).
crumb=$(nvram nmhda-crumb 2>/dev/null | cut -f2-)
paso=$(sysctl -n debug.nmhda_on 2>/dev/null) || die "NMHDA no está cargado; reinicia con la USB"
echo "paso actual: $paso · último paso anotado: ${crumb:-ninguno}"
if [ "$1" = estado ]; then carpeta audio-hdmi; echo "crumb: $crumb" > "$O/pasos.txt"; estado ahora; exit 0; fi
sig=$((paso + 1)); [ "$sig" -le 4 ] || die "ya está en el paso 4; para volver atrás reinicia con la USB"
case $sig in 1) que="probar la tarjeta sin tocar el hardware";; 2) que="arrancar el controlador de audio";;
  3) que="abrir el enlace con el monitor";; 4) que="publicar los conectores para la pantalla";; esac
cerrojo "audio HDMI"
echo "Paso $sig de 4: $que."
echo "Guarda tu trabajo: si el Mac se cuelga, apágalo con el botón, arranca la USB (F12) y ejecuta: audio.sh estado"
echo "Si no hubiera imagen: el primer bloque de ~/xnu-nvg-work/wt-diario/k1-results/reinicio17-prep/LEEME.md."
read -r -p "Enter para seguir, Ctrl+C para salir. " _ || die "cancelado"
sudo -v || die "sin sudo"
carpeta audio-hdmi-paso$sig
estado antes
/usr/bin/log stream --style compact --predicate "($PRED) AND processID == 0" > "$O/vivo.log" 2>&1 & P=$!
( while :; do sync; sleep 1; done ) & P="$P $!"
sleep 2; echo "paso $sig $(date)" >> "$O/pasos.txt"; sync
sudo sysctl debug.nmhda_on=$sig 2>&1 | tee -a "$O/pasos.txt"; sync
sleep 20
estado despues
echo "último paso anotado: $(nvram nmhda-crumb 2>/dev/null | cut -f2-)" | tee -a "$O/pasos.txt"
if [ "$sig" -lt 4 ]; then echo "Paso $sig hecho sin colgarse. Cuando quieras, vuelve a ejecutar audio.sh para el paso $((sig + 1))."; exit 0; fi
echo "Ahora: Ajustes > Sonido > Salida y elige el monitor (MSI MP242L)."
read -r -p "Enter cuando esté elegida (o si no aparece). " _
echo "Debes oír TRES campanadas y «prueba de audio por HDMI» por el MONITOR, no por el Mac."
for i in 1 2 3; do afplay /System/Library/Sounds/Glass.aiff; done; say "prueba de audio por HDMI"
read -r -p "¿Qué pasó? (se oyó / no se oyó / no aparece la salida / otra cosa): " a
echo "respuesta: $a" >> "$O/pasos.txt"
estado final
echo "Para volver atrás: elige «Altavoces internos» y reinicia con la USB."
