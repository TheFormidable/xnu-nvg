#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-only
# Simulated failed and complete installs of tools/tanda_final.sh (stub installers, /Library moved to a temp folder):
# the way back is written even when a step fails, survives a retry, and runs newest first.
set -u
X=$(cd "$(dirname "$0")/../.." && pwd -P); T=$(mktemp -d); trap 'rm -rf "$T"' EXIT
L="$T/Library/Application Support/xnu-nvg"; D=$T/dir; mkdir -p "$L" "$D/nvga" "$D/nvgmetal/NVGMetal.bundle" "$T/x/tools" "$T/x/kernel/accel/kext" "$T/x/metal/install" "$T/bin"
printf '#!/bin/sh\n[ "$1" = -u ] && echo 0 || exec /usr/bin/id "$@"\n' > "$T/bin/id"; chmod +x "$T/bin/id"
sed "s#\([\" =(]\)/Library#\1$T/Library#g" "$X/tools/tanda_final.sh" > "$T/x/tools/tanda_final.sh"
stub() { # stub FILE NAME: an installer that leaves a restore.sh and fails when $T/fail-NAME exists
  cat > "$1" <<EOS
#!/bin/bash
b="$L/$2-\$(ls "$L" | wc -l | tr -d ' ')"; [ $2 != nvga ] || b="$L-backup-\$(ls "$L" | wc -l | tr -d ' ')"; mkdir -p "\$b"
printf '#!/bin/sh\necho $2 >> "$T/undone"\n' > "\$b/restore.sh"; chmod +x "\$b/restore.sh"
echo "undo: sudo \"\$b/restore.sh\""
[ ! -f "$T/fail-$2" ]
EOS
  chmod +x "$1"; }
mkdir -p "$T/x/tools/install"; cp "$X/tools/install/nvg-compartida.sh" "$T/x/tools/install/"; export NVG_SHARED=$T/shared NVG_CHOWN=true SUDO_USER=$(id -un)
stub "$T/x/kernel/accel/kext/install_auxkc.sh" nvga; stub "$T/x/metal/install/nvgmetal_install.sh" metal
run() { PATH=$T/bin:$PATH bash "$T/x/tools/tanda_final.sh" "$1" "$D" > "$T/out" 2>&1; }
n=0; f=0; ok() { n=$((n+1)); if eval "$2"; then echo "ok   $1"; else f=$((f+1)); echo "FAIL $1"; tail -8 "$T/out" | sed 's/^/     /'; fi; }
: > "$T/fail-metal"; run instalar; r=$?
ok "install failing at step 2 returns an error" '[ $r != 0 ]'
ok "and leaves both restores written" '[ "$(grep -c restore.sh "$D/vuelta-atras.txt")" = 2 ]'
rm "$T/fail-metal"; run instalar; r=$?
ok "retry succeeds and keeps the first restores" '[ $r = 0 ] && [ "$(grep -c restore.sh "$D/vuelta-atras.txt")" = 4 ]'
run vuelta-atras; r=$?
ok "way back: rc 0, newest first" '[ $r = 0 ] && [ "$(tr "\n" " " < "$T/undone")" = "metal nvga metal nvga " ]'
: > "$T/undone"; run vuelta-atras; r=$?
ok "a second way back does nothing" '[ $r = 0 ] && [ ! -s "$T/undone" ]'
# NVGGL has no restore of its own: tanda_final keeps what was there
G=$T/Library/GPUBundles; mkdir -p "$G/NVGGL.bundle" "$T/x/gl/gld/nvggl" "$D/nvggl/NVGGL.bundle" "$T/Library/Application Support/xnu-nvg"; echo old > "$G/NVGGL.bundle/v"
printf '#!/bin/bash\n[ "$1" = install ] || exit 0\nrm -rf "%s/NVGGL.bundle"; mkdir -p "%s/NVGGL.bundle" "%s/Library/GPUBundles"; echo new > "%s/NVGGL.bundle/v"; : > "%s/Library/GPUBundles/libnvggl_nv.dylib"\n' "$G" "$G" "$G" "$G" "$G" > "$T/x/gl/gld/nvggl/nvggl_install.sh"
chmod +x "$T/x/gl/gld/nvggl/nvggl_install.sh"; printf '#!/bin/sh\nexit 0\n' > "$T/bin/launchctl"; chmod +x "$T/bin/launchctl"
run instalar; r=$?; ok "NVGGL installed" '[ $r = 0 ] && grep -q new "$G/NVGGL.bundle/v"'
PATH=$T/bin:$PATH run vuelta-atras; r=$?
ok "NVGGL back to what it was" '[ $r = 0 ] && grep -q old "$G/NVGGL.bundle/v" && [ ! -e "$G/Library/GPUBundles/libnvggl_nv.dylib" ]'
echo "TEST_VUELTA_PAQUETE $([ $f = 0 ] && echo PASS || echo FAIL) $((n-f))/$n"; [ $f = 0 ]
