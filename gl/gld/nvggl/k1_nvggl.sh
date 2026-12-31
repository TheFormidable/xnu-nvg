#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-only
# NVGGL E4b-0 on a K1 (NVGA >= 0.6.31, Metal armed), the whole run in one command, from a checkout of this tree:
#   gl/gld/nvggl/k1_nvggl.sh
# 1. builds NVGGL.bundle, gld_spy_probe and nvggl_publish (no root); 2. installs the bundle in /Library/GPUBundles
# (sudo, backup kept); 3. publishes it (sudo; only OpenGL processes started afterwards load it); 4. runs gld_spy_probe
# (60 s at most); 5. saves the unified log of the run; 6. ALWAYS puts Apple's OpenGL back (sudo nvggl_publish apple),
# also on failure or Ctrl-C. Results in ~/xnu-nvg-work/nvggl-k1-<UTC time>/ (resumen.txt first).
set -uo pipefail
export NVG_STDERR=1   # the runtime's own lines too, which it keeps out of a program's output (native/nvg_stderr.h)
H=$(cd "$(dirname "$0")" && pwd)
O=$HOME/xnu-nvg-work/nvggl-k1-$(date -u +%Y%m%dT%H%M%SZ); mkdir -p "$O"
B=$H/build
say() { echo "$*" | tee -a "$O/resumen.txt"; }
back() { sudo "$B/nvggl_publish" apple > "$O/6-apple.txt" 2>&1; sudo "$H/nvggl_install.sh" apps > /dev/null 2>&1
        say "6 $(cat "$O/6-apple.txt"); NVIDIA GL list cleared"; }
start=$(date '+%Y-%m-%d %H:%M:%S')
"$H/build_nvggl_macos.sh" > "$O/1-build.txt" 2>&1 \
  && clang -arch x86_64 -mmacosx-version-min=13.0 -Wall -Werror -O1 "$H/nvggl_publish.c" -framework IOKit \
       -framework CoreFoundation -o "$B/nvggl_publish" >> "$O/1-build.txt" 2>&1
say "1 $(grep -E '^NVGGL_BUILD' "$O/1-build.txt" || echo 'NVGGL_BUILD FAIL (1-build.txt)')"
[ -x "$B/nvggl_publish" ] && grep -q '^NVGGL_BUILD PASS' "$O/1-build.txt" || {
  grep -E 'error|warning' "$O/1-build.txt" | head -5 | tee -a "$O/resumen.txt"; say "NVGGL_K1 FAIL build ($O/1-build.txt)"; exit 1; }
sudo "$H/nvggl_install.sh" install "$B/NVGGL.bundle" > "$O/2-install.txt" 2>&1
say "2 $(tail -n 1 "$O/2-install.txt")"
grep -q '^NVGGL_INSTALL PASS' "$O/2-install.txt" || { say "NVGGL_K1 FAIL install"; exit 1; }
sudo "$B/nvggl_publish" apple > "$O/3a-apple.txt" 2>&1
perl -e 'alarm 60; exec @ARGV' "$B/gld_spy_probe" > "$O/3b-probe-apple.txt" 2>&1
say "3b baseline Apple rc=$? $(grep -E '^GLD_SPY_PROBE' "$O/3b-probe-apple.txt" | grep -v ' image ' | head -8 | tr '\n' ' ')"
trap back EXIT
sudo "$H/nvggl_install.sh" apps "gld_spy_probe present" > "$O/3c-apps.txt" 2>&1
say "3c $(cat "$O/3c-apps.txt")"
sudo "$B/nvggl_publish" nvgl > "$O/3-publish.txt" 2>&1
say "3 $(cat "$O/3-publish.txt")"
grep -q '^NVGGL_PUBLISH PASS' "$O/3-publish.txt" || { say "NVGGL_K1 FAIL publish"; exit 1; }
sudo fs_usage -w -f pathname gld_spy_probe > "$O/4-fs_usage.txt" 2>&1 &
fsu=$!; sleep 2
perl -e 'alarm 60; exec @ARGV' "$B/gld_spy_probe" > "$O/4-probe.txt" 2>&1; rc=$?
sleep 1; sudo pkill -INT -x fs_usage; wait "$fsu" 2>/dev/null
grep -E 'NVGGL|GPUBundles|Renderer|/Extensions/' "$O/4-fs_usage.txt" | awk '{for (i = 1; i <= NF; i++) if ($i ~ /\//) {print $2, $i; break}}' | sort | uniq -c | sort -rn | head -15 > "$O/4-paths.txt"
say "4p paths tried: $(tr -s ' ' < "$O/4-paths.txt" | tr '\n' ';')"
say "4 rc=$rc $(grep -E '^GLD_SPY_PROBE' "$O/4-probe.txt" | grep -vE ' (image|renderer\[)' | head -12 | tr '\n' ' ')"
sleep 2
log show --start "$start" --style compact --predicate 'subsystem == "com.theformidable.xnu-nvg.gl"' > "$O/5-nvggl.log" 2>&1
log show --start "$start" --style compact --predicate 'process == "gld_spy_probe"' > "$O/5-probe-process.log" 2>&1
say "5 $(grep -c 'NVGGL mapped' "$O/5-nvggl.log") processes mapped NVGGL ($(grep -oE 'mapped in pid [0-9]+' "$O/5-nvggl.log" | head -5 | tr '\n' ' ')); $(grep -c '#1 gld' "$O/5-nvggl.log") gld entry points logged; $(grep -oE 'forwarder: [0-9]+/[0-9]+' "$O/5-nvggl.log" | sort | uniq -c | tr '\n' ' ')"
say "5n $(grep -E 'NVGGL NVIDIA' "$O/5-nvggl.log" | sed 's/^.*nvggl\] //' | head -24 | tr '\n' ';')"
say "5e probe stderr: $(grep -vE '^GLD_SPY_PROBE|deferred until|NVG_INPROC mapped' "$O/4-probe.txt" | head -12 | cut -c1-300 | tr '\n' ';')"
loaded=$(grep -c 'nvggl=1' "$O/4-probe.txt")
if [ "$loaded" -gt 0 ] && grep -q 'forwarder: 134/134' "$O/5-nvggl.log" && grep -q '^GLD_SPY_PROBE PASS' "$O/4-probe.txt"; then
  say "NVGGL_K1 PASS (GLEngine loaded NVGGL; $(grep -q 'version=\"[^\"]*NVIDIA' "$O/4-probe.txt" && grep -q 'NVIDIA took context' "$O/5-nvggl.log" && echo "NVIDIA's GL drew" || echo "Apple's GL drew") through it) $O"
else
  say "NVGGL_K1 FAIL nvggl_loaded=$loaded (see $O) $O"
fi
