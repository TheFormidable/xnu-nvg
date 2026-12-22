#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# tools/tanda/60-gl.sh RESULTS_DIR: NVIDIA's GL (NVGGL) in the single-reboot batch. No sudo, no window, under 5 min.
# CHECK lines (tools/tanda/README.md): published, glff (Firefox-like offscreen: MSAA + IOSurface texture), gl_legacy
# (Chess's 2.1 fixed function, offscreen, at Chess's size), and read-only: Chess crash reports and NVGGL FAILs this boot,
# Firefox GPU Helper's mapping. zsh's builtin `log` shadows /usr/bin/log: full path.
set -uo pipefail
O=${1:?carpeta de resultados}; mkdir -p "$O/gl"; O=$O/gl
X=$(cd "$(dirname "$0")/../.." && pwd)
L=/usr/bin/log
G=/Library/GPUBundles/Library/GPUBundles
check() { echo "CHECK $1 GL $2 — $3"; }
runfor() { local t=$1; shift; "$@" & local p=$!; (sleep "$t"; kill -9 $p) >/dev/null 2>&1 & local k=$!; wait $p; local rc=$?; kill $k 2>/dev/null; wait $k 2>/dev/null; return $rc; }

b=$(ioreg -rxw0 -c NVGAccelerator -d1 2>/dev/null | grep -o '"IOGLBundleName" = "[^"]*"' | head -1)
if echo "$b" | grep -qi nvggl && [ -f "$G/NVGGL" ] && [ -f "$G/libnvggl_nv.dylib" ]; then
  check PASS "Publicación NVGGL" "$b, libnvggl_nv $(shasum "$G/libnvggl_nv.dylib" | cut -c1-8)$([ -f "$G/NVGGL.apps" ] && echo ", AVISO NVGGL.apps: $(tr '\n' '|' < "$G/NVGGL.apps")")"
else
  check FAIL "Publicación NVGGL" "${b:-sin IOGLBundleName}; NVGGL $([ -f "$G/NVGGL" ] && echo sí || echo no), libnvggl_nv $([ -f "$G/libnvggl_nv.dylib" ] && echo sí || echo no)"
fi

if clang -O1 -w -framework OpenGL -framework IOSurface -framework CoreFoundation "$X/research/webgl/gl/glff.c" -o "$O/glff" 2> "$O/glff-build.txt"; then
  runfor 60 "$O/glff" 4 > "$O/glff.txt" 2>&1; rc=$?
  if [ $rc = 0 ] && grep -q 'renderer NVIDIA' "$O/glff.txt" && grep -q 'iosurface pixel BGRA 0 0 255 255 glError 0' "$O/glff.txt"; then
    check PASS "Contexto offscreen + MSAA + textura IOSurface (glff)" "NVIDIA dibuja en la IOSurface"
  else
    check FAIL "Contexto offscreen + MSAA + textura IOSurface (glff)" "rc=$rc $(grep -E 'renderer|iosurface pixel' "$O/glff.txt" | tr '\n' '|' | cut -c1-160)"
  fi
else check FAIL "Contexto offscreen + MSAA + textura IOSurface (glff)" "no compila: $(head -1 "$O/glff-build.txt")"; fi

if clang -O1 -w -framework OpenGL "$X/tools/tanda/gl_legacy.c" -o "$O/gl_legacy" 2> "$O/gl_legacy-build.txt"; then
  runfor 60 "$O/gl_legacy" > "$O/gl_legacy.txt" 2>&1; rc=$?
  grep -q '^GL_LEGACY PASS$' "$O/gl_legacy.txt" && [ $rc = 0 ] \
    && check PASS "Perfil compatibility, funciones fijas (tipo Ajedrez)" "$(grep version= "$O/gl_legacy.txt" | cut -c11-120)" \
    || check FAIL "Perfil compatibility, funciones fijas (tipo Ajedrez)" "rc=$rc $(grep -E 'version=|centre|FAIL' "$O/gl_legacy.txt" | tr '\n' '|' | cut -c1-200)"
else check FAIL "Perfil compatibility, funciones fijas (tipo Ajedrez)" "no compila: $(head -1 "$O/gl_legacy-build.txt")"; fi

boot=$(sysctl -n kern.boottime | sed -E 's/.*[{] sec = ([0-9]+).*/\1/')
# by mtime in seconds against the boot (find -newermt with a formatted date counted reports from days before)
nc=0; for f in ~/Library/Logs/DiagnosticReports/Chess-*.ips; do [ -f "$f" ] && [ "$(stat -f %m "$f")" -ge "$boot" ] && nc=$((nc + 1)); done
[ "${nc:-0}" = 0 ] && check PASS "Ajedrez sin caídas este arranque" "0 informes Chess-*.ips" \
  || check FAIL "Ajedrez sin caídas este arranque" "$nc informes Chess-*.ips desde el arranque (Isaac abre Ajedrez en k1_diario paso 5)"

$L show --last boot --info --style compact --predicate 'subsystem == "com.theformidable.xnu-nvg.gl"' > "$O/nvggl-boot.log" 2>/dev/null
# only what the installed libnvggl_nv logged: an NVGGL installed without a reboot leaves the old one's lines in this boot
since=$(stat -f '%Sm' -t '%Y-%m-%d %H:%M:%S' "$G/libnvggl_nv.dylib" 2>/dev/null)
awk -v s="$since" 'substr($0, 1, 19) >= s' "$O/nvggl-boot.log" > "$O/nvggl-since-install.log"
nf=$(grep -c 'FAIL' "$O/nvggl-since-install.log"); n5=$(grep -c 'error 0x506' "$O/nvggl-since-install.log"); nt=$(grep -c 'NVIDIA took' "$O/nvggl-since-install.log")
[ "$nf" = 0 ] && [ "$n5" = 0 ] && check PASS "Toma y present sin errores este arranque" "$nt tomas desde la instalación ($since)" \
  || check FAIL "Toma y present sin errores este arranque" "$nt tomas, $nf FAIL, $n5 presents 0x506: $(grep -E 'FAIL|0x506' "$O/nvggl-since-install.log" | head -2 | cut -c1-160 | tr '\n' '|')"

fp=$(pgrep -f 'Firefox GPU Helper' | head -1)
if [ -n "$fp" ]; then
  m=$(vmmap "$fp" 2>/dev/null | grep -oE '/Library/GPUBundles/[^ ]*(NVGGL|libnvggl_nv[^ ]*)' | sort -u | tr '\n' ' ')
  echo "$m" | grep -q libnvggl_nv && check PASS "Firefox GPU Helper carga el GL de NVIDIA" "$m (WebGL: about:support a ojo)" \
    || check FAIL "Firefox GPU Helper carga el GL de NVIDIA" "pid $fp mapea: ${m:-nada}"
else check SKIP "Firefox GPU Helper carga el GL de NVIDIA" "Firefox no está abierto"; fi
exit 0
