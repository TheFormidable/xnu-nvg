#!/bin/bash
# Audio HDMI (NMHDA) encendido solo, con el escritorio ya arriba: los mismos 4 pasos que tools/pruebas/audio.sh.
# NMHDA sigue inerte al arrancar (activarlo ahí dejó el equipo sin escritorio en reinicio16). Lo lanza launchd como root.
#   nvg-audio.sh                    lo que hace el LaunchDaemon
#   sudo nvg-audio.sh install|remove
# Si una activación no llega al final (cuelgue), queda la marca y no se vuelve a intentar hasta borrarla (o reinstalar).
# Apagarlo: boot-arg nvgaudio=0, o "remove".
PATH=/usr/bin:/bin:/usr/sbin:/sbin
JOB=com.theformidable.xnu-nvg.audio
PLIST=${NVGA_PLIST:-/Library/LaunchDaemons/$JOB.plist}
DIR=${NVGA_DIR:-"/Library/Application Support/xnu-nvg/audio"}
PEND=$DIR/pendiente
say() { echo "$(date '+%F %T') $*"; }

case "${1:-}" in
  install)
    mkdir -p "$DIR" && install -m 755 "$0" "$DIR/nvg-audio.sh" || exit 1
    rm -f "$PEND"
    cat > "$PLIST" <<PL || exit 1
<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">
<plist version="1.0"><dict>
<key>Label</key><string>$JOB</string>
<key>ProgramArguments</key><array><string>/bin/bash</string><string>$DIR/nvg-audio.sh</string></array>
<key>RunAtLoad</key><true/>
<key>StandardOutPath</key><string>/Library/Logs/xnvg-audio.log</string>
<key>StandardErrorPath</key><string>/Library/Logs/xnvg-audio.log</string>
</dict></plist>
PL
    chmod 644 "$PLIST"; echo "audio HDMI: se encenderá solo al iniciar sesión, desde el próximo arranque"; exit 0;;
  remove) rm -rf "$DIR"; rm -f "$PLIST"; echo "audio HDMI automático quitado"; exit 0;;
  "") ;;
  *) echo "uso: nvg-audio.sh [install|remove]"; exit 2;;
esac

case " $(sysctl -n kern.bootargs) " in *" nvgaudio=0 "*) say "apagado por nvgaudio=0"; exit 0;; esac
paso=$(sysctl -n debug.nmhda_on 2>/dev/null) || { say "NMHDA no está cargado"; exit 0; }
[ -e "$PEND" ] && { say "NO se enciende: la última vez no terminó ($(cat "$PEND")). Para reintentar: sudo rm '$PEND'"; exit 0; }
[ "$paso" -lt 4 ] || { say "ya estaba encendido"; exit 0; }
# el escritorio: alguien con sesión en la consola, y un margen
for _ in $(seq "${NVGA_TRIES:-360}"); do
  u=$(stat -f %Su /dev/console 2>/dev/null)
  [ -n "$u" ] && [ "$u" != root ] && break
  sleep "${NVGA_POLL:-10}"
done
[ -n "$u" ] && [ "$u" != root ] || { say "sin sesión iniciada: no se enciende"; exit 0; }
sleep "${NVGA_SETTLE:-30}"
mkdir -p "$DIR"
for p in $(seq $((paso + 1)) 4); do
  echo "paso $p $(date '+%F %T')" > "$PEND"; sync; sleep "${NVGA_FLUSH:-3}"
  if ! sysctl debug.nmhda_on=$p; then
    say "el paso $p lo rechazó el driver (no es un cuelgue)"; rm -f "$PEND"; exit 1
  fi
  sleep "${NVGA_STEP:-10}"
done
rm -f "$PEND"; sync
say "audio HDMI encendido"
