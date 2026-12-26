#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-only
# NVGGL E4b-1 dev mode, once per boot (sudo): builds, installs the NVGGL bundle, names gld_spy_probe in NVGGL.apps with
# THIS checkout's build/libnvggl_nv.dylib, publishes nvgl (only OpenGL processes started afterwards load NVGGL; every
# other one only gets the forwarders to Apple's renderer), then runs one round. Later rounds need no root:
#   gl/gld/nvggl/round_nvggl.sh
# Back to Apple's OpenGL: sudo gl/gld/nvggl/build/nvggl_publish apple (a reboot does it too).
set -uo pipefail
H=$(cd "$(dirname "$0")" && pwd)
B=$H/build
"$H/build_nvggl_macos.sh" > /tmp/nvggl-dev-build.txt 2>&1
tail -n 1 /tmp/nvggl-dev-build.txt
grep -q '^NVGGL_BUILD PASS' /tmp/nvggl-dev-build.txt || { grep -E 'error|FAIL' /tmp/nvggl-dev-build.txt | head -5; exit 1; }
sudo "$H/nvggl_install.sh" install "$B/NVGGL.bundle" | tail -n 1
sudo "$H/nvggl_install.sh" apps "gld_spy_probe present $B/libnvggl_nv.dylib"
sudo "$B/nvggl_publish" nvgl || exit 1
echo "NVGGL_DEV_SETUP PASS: rounds with $H/round_nvggl.sh (no root); back: sudo $B/nvggl_publish apple"
"$H/round_nvggl.sh"
