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
  else  # NVGA 0.6.46: with the display pipe the table comes through it (seen/applied/bad), not straight from WindowServer
    gp=$(ioreg -lw0 -r -c NVGAccelerator -k nvga-present | grep -o '"gamma-pipe-[a-z]*"=[0-9a-fx]*' | tr '\n' ' ')
    check FAIL FBR "Gamma (LUT)" "gamma-commits $g0 -> $g1, fails $f0 -> $f1; pipe: ${gp:-no gamma-pipe keys (NVGA < 0.6.46)}"; fi
else check SKIP FBR "Gamma (LUT)" "gamma_probe did not build: $(head -1 "$R/gamma_probe.err")"; fi
v=$(num "$fb" vrr-on)
check SKIP FBR "VRR" "MP242L has no VRR (vrr-on=$v): not checkable here"
h=$(prop "$fb" nvg-hdr)
if [ -n "$h" ]; then check PASS FBR "HDR: leer capacidad" "nvg-hdr = $h"; else check FAIL FBR "HDR: leer capacidad" "nvg-hdr missing"; fi
t=$(printf '%s\n' "$fb" | grep -E '"IOFBTransform"|"IOFBScalerInfo"|"IOFBProbeOptions"' | cut -c1-120 | tr '\n' ' ')
check SKIP FBR "Rotación y DSR" "visual (Isaac's list: k1_auto.sh rotation); published: ${t:-none}"
# DPMS without hands: the display sleeps 5 s and a user-activity assertion wakes it (the screen goes black ~5 s)
if [ "${NVG_TANDA_NO_DPMS:-0}" = 1 ]; then   # a tanda without the user told: no black screen
  check SKIP FBR "DPMS" "NVG_TANDA_NO_DPMS=1 (pmset displaysleepnow not run)"
else
pmset displaysleepnow >/dev/null 2>&1 && sleep 5 && caffeinate -u -t 2 >/dev/null 2>&1; sleep 3
d=$(lastboot 'eventMessage CONTAINS "NVGFB" AND (eventMessage CONTAINS "DPMS" OR eventMessage CONTAINS "power state")' | tail -4 | cut -c1-200)
echo "$d" > "$R/fbr-dpms.txt"
if printf '%s' "$d" | grep -q "DPMS off: ok" && printf '%s' "$d" | grep -q "DPMS on: ok"; then check PASS FBR "DPMS" "off and on ok"
elif printf '%s' "$d" | grep -q DPMS; then check FAIL FBR "DPMS" "$(echo "$d" | grep DPMS | tail -1 | cut -c40-190)"
else check SKIP FBR "DPMS" "pmset displaysleepnow left no DPMS line"; fi
fi
# nvga-ce-state is published by NVGAControl (the CE test kext), not by NVGAccelerator; NVGAccelerator's CE work shows in
# nvga-copy-stats. The VRAM clear on free is the RM's PMA scrubber: no user-visible counter, so only its errors are looked for.
acc=$(ior NVGAccelerator); ce=$(prop "$(ior NVGAControl)" nvga-ce-state); cs=$(printf '%s\n' "$acc" | grep -o '"nvga-copy-stats" = {[^}]*}' | head -1)
echo "ce-state=${ce:-} $cs" > "$R/fbr-ce.txt"
c=$(lastboot 'eventMessage CONTAINS[c] "scrub" OR (eventMessage CONTAINS "XnuNvgRM" AND eventMessage CONTAINS[c] "clear")' | grep -ciE 'fail|error')
pf=$(printf '%s\n' "$cs" | sed -nE 's/.*"page-on-failed"=(0x[0-9a-f]+|[0-9]+).*/\1/p'); of=$(printf '%s\n' "$cs" | sed -nE 's/.*"page-off-failed"=(0x[0-9a-f]+|[0-9]+).*/\1/p')
if [ "$c" != 0 ]; then check FAIL FBR "Cola de bloques VRAM por clase y borrado por CE" "$c scrub/clear errors this boot"
elif [ -n "$cs" ] && [ "$(( ${pf:-0} + ${of:-0} ))" = 0 ]; then check SKIP FBR "Cola de bloques VRAM por clase y borrado por CE" "no direct test of the RM scrub; CE copies with 0 failures (${cs:0:120}), 0 scrub/clear errors this boot"
else check SKIP FBR "Cola de bloques VRAM por clase y borrado por CE" "no nvga-copy-stats and no CE test kext: ${ce:-no ce-state}"; fi
a=$(prop "$fb" nvg-audio); ap=$(num "$fb" nvg-audio-ports)
if [ "$ap" -gt 0 ]; then check PASS FBR "Audio HDMI/DP (publicación de puertos/ELD)" "$ap port(s): $a"; else check SKIP FBR "Audio HDMI/DP (publicación de puertos/ELD)" "no audio port published: ${a:-none}"; fi
check SKIP FBR "Multi-head" "one monitor"
