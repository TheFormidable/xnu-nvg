#!/bin/bash
# tools/tanda/20-fbr.sh RESULTS: NVG-FBR rows of tools/paridad_pct.py with GPU < 1 (no sudo, nothing visible on screen)
set -u
. "$(dirname "$0")/lib-ioreg.sh"
H=$(cd "$(dirname "$0")" && pwd)
fb=$(ior NVGFramebuffer); echo "$fb" > "$R/fbr-ioreg.txt"; ba=$(sysctl -n kern.bootargs)
[ -n "$fb" ] || { check FAIL FBR "Modos, EDID y modeset (NVKMS)" "no NVGFramebuffer in ioreg"; exit 0; }
# gamma: WindowServer's own table sent again (identity formula, then ColorSync): gamma-commits must move
g0=$(num "$fb" gamma-commits); f0=$(num "$fb" gamma-fails)
if clang -O1 -framework ApplicationServices "$H/gamma_probe.c" -o "$R/gamma_probe" 2>"$R/gamma_probe.err"; then
  tmo 20 "$R/gamma_probe" > "$R/gamma_probe.out" 2>&1; sleep 1
  fb2=$(ior NVGFramebuffer); g1=$(num "$fb2" gamma-commits); f1=$(num "$fb2" gamma-fails)
  if [ "$g1" -gt "$g0" ] && [ "$f1" = "$f0" ]; then check PASS FBR "Gamma (LUT)" "gamma-commits $g0 -> $g1, fails $f1"
  elif printf '%s' "$ba" | grep -q 'nvgfbgamma=0'; then check SKIP FBR "Gamma (LUT)" "nvgfbgamma=0"
  else check FAIL FBR "Gamma (LUT)" "gamma-commits $g0 -> $g1, fails $f0 -> $f1"; fi
else check SKIP FBR "Gamma (LUT)" "gamma_probe did not build: $(head -1 "$R/gamma_probe.err")"; fi
v=$(num "$fb" vrr-on)
check SKIP FBR "VRR" "MP242L has no VRR (vrr-on=$v): not checkable here"
h=$(prop "$fb" nvg-hdr)
if [ -n "$h" ]; then check PASS FBR "HDR: leer capacidad" "nvg-hdr = $h"; else check FAIL FBR "HDR: leer capacidad" "nvg-hdr missing"; fi
t=$(printf '%s\n' "$fb" | grep -E '"IOFBTransform"|"IOFBScalerInfo"|"IOFBProbeOptions"' | cut -c1-120 | tr '\n' ' ')
check SKIP FBR "Rotación y DSR" "visual (Isaac's list: k1_auto.sh rotation); published: ${t:-none}"
# DPMS without hands: the display sleeps 5 s and a user-activity assertion wakes it (the screen goes black ~5 s)
pmset displaysleepnow >/dev/null 2>&1 && sleep 5 && caffeinate -u -t 2 >/dev/null 2>&1; sleep 3
d=$(lastboot 'eventMessage CONTAINS "NVGFB" AND (eventMessage CONTAINS "DPMS" OR eventMessage CONTAINS "power state")' | tail -4 | cut -c1-200)
echo "$d" > "$R/fbr-dpms.txt"
if printf '%s' "$d" | grep -q "DPMS off: ok" && printf '%s' "$d" | grep -q "DPMS on: ok"; then check PASS FBR "DPMS" "off and on ok"
elif printf '%s' "$d" | grep -q DPMS; then check FAIL FBR "DPMS" "$(echo "$d" | grep DPMS | tail -1 | cut -c40-190)"
else check SKIP FBR "DPMS" "pmset displaysleepnow left no DPMS line"; fi
acc=$(ior NVGAccelerator); ce=$(prop "$acc" nvga-ce-state); cs=$(printf '%s\n' "$acc" | grep '"nvga-copy-stats"' | cut -c1-200)
echo "$ce $cs" > "$R/fbr-ce.txt"
c=$(lastboot 'eventMessage CONTAINS[c] "scrub" OR (eventMessage CONTAINS "XnuNvgRM" AND eventMessage CONTAINS[c] "clear")' | grep -ciE 'fail|error')
if [ -n "$ce" ] && [ "$c" = 0 ]; then check PASS FBR "Cola de bloques VRAM por clase y borrado por CE" "nvga-ce-state $ce, 0 scrub/clear errors this boot"
else check FAIL FBR "Cola de bloques VRAM por clase y borrado por CE" "ce-state '${ce:-missing}', $c scrub/clear errors"; fi
a=$(prop "$fb" nvg-audio); ap=$(num "$fb" nvg-audio-ports)
if [ "$ap" -gt 0 ]; then check PASS FBR "Audio HDMI/DP (publicación de puertos/ELD)" "$ap port(s): $a"; else check SKIP FBR "Audio HDMI/DP (publicación de puertos/ELD)" "no audio port published: ${a:-none}"; fi
check SKIP FBR "Multi-head" "one monitor"
