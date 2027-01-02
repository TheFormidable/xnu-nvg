#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# auto.sh: every start collects its own logs, so a start without a picture still tells what happened.
#   sh auto.sh           installs /Library/LaunchDaemons/com.theformidable.xnvg.registros.plist: 4 minutes after each
#                        start registros.sh runs as root (read only) and leaves /Users/Shared/xnvg-registros/*.tgz
#                        (the 8 newest are kept). Then it arms ONE start with xnvg=1 (probar-xnvg.sh).
#   sh auto.sh quitar    takes the daemon out again.
set -u
die() { echo "ALTO: $*" >&2; exit 1; }
B=https://raw.githubusercontent.com/TheFormidable/xnu-nvg/claude/nvga-24H241/tools/macos27
D="/Library/Application Support/xnu-nvg/macos27"; L=/Library/LaunchDaemons/com.theformidable.xnvg.registros.plist
if [ "${1:-}" = quitar ]; then
  sudo launchctl bootout system "$L" 2>/dev/null; sudo rm -f "$L"; echo "recogida automática quitada"; exit 0
fi
here=$(cd "$(dirname "$0")" && pwd)
for f in registros.sh probar-xnvg.sh; do
  [ -f "$here/$f" ] || curl -fsSL "$B/$f" -o "$here/$f" || die "no pude bajar $f"
done
u=$(stat -f %Su /dev/console); [ "$u" != root ] || u=$(id -un)
echo "instalando la recogida automática (pide tu contraseña)"
sudo mkdir -p "$D" /Users/Shared/xnvg-registros && sudo cp "$here/registros.sh" "$D/registros.sh" || die "no pude copiar registros.sh"
sudo tee "$D/al-arrancar.sh" >/dev/null <<EOS
#!/bin/sh
sleep 240
XNVG_USER=$u sh "$D/registros.sh" > /Users/Shared/xnvg-registros/ultima-recogida.txt 2>&1
ls -t /Users/Shared/xnvg-registros/*.tgz 2>/dev/null | tail -n +9 | while IFS= read -r f; do rm -f "\$f"; done
EOS
sudo tee "$L" >/dev/null <<EOS
<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">
<plist version="1.0"><dict>
<key>Label</key><string>com.theformidable.xnvg.registros</string>
<key>ProgramArguments</key><array><string>/bin/sh</string><string>$D/al-arrancar.sh</string></array>
<key>RunAtLoad</key><true/>
</dict></plist>
EOS
sudo chown root:wheel "$L" && sudo chmod 644 "$L" || die "plist"
echo "recogida automática lista: cada arranque deja su .tgz en /Users/Shared/xnvg-registros a los 4 minutos"
sh "$here/probar-xnvg.sh"
echo "Si no hay imagen: espera 5 minutos y apaga con el botón. Al volver: open /Users/Shared/xnvg-registros y arrastra al chat los .tgz nuevos."
