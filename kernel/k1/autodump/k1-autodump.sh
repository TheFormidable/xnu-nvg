#!/bin/bash
# K1 (D-K29): read-only snapshots of a K1 boot taken by launchd, so a boot whose screen went black still leaves its
# live state behind (the XnuNvgRM crumbs, NVGDisplay's nvg-log ring, the framebuffers, the kernel log). Installed by
# install.sh as a LaunchDaemon; on any boot without xnvg=1 in boot-args it exits at once and writes nothing.
# It never opens the GPU, loads anything, writes to NVRAM or touches the stick.
set -u
PATH=/usr/bin:/bin:/usr/sbin:/sbin
args=$(sysctl -n kern.bootargs 2>/dev/null)
case " $args " in *" xnvg=1 "*) ;; *) exit 0;; esac
boot=$(sysctl -n kern.boottime | sed -n 's/^{ *sec = \([0-9]*\),.*/\1/p')  # not usec: a greedy .*sec matched it (D-K29 fix)
O=/Users/Shared/xnvg-k1dump/$(date -u -r "${boot:-0}" +%Y%m%dT%H%M%SZ)
mkdir -p "$O" && chmod 755 /Users/Shared/xnvg-k1dump "$O"
echo "$args" > "$O/bootargs.txt"
snap() {  # snap TAG
  local d="$O/$1"; mkdir -p "$d"
  date -u +%FT%TZ > "$d/when.txt"
  ioreg -l -w0 -r -c XnuNvgRM > "$d/ioreg-xnvgrm.txt" 2>&1
  ioreg -l -w0 -r -c NVGDisplayDevice > "$d/ioreg-nvgd.txt" 2>&1
  ioreg -r -a -c NVGDisplayDevice > "$d/nvgd.plist" 2>/dev/null
  plutil -extract 0.nvg-log raw -o - "$d/nvgd.plist" > "$d/nvg-log.txt" 2>/dev/null
  for k in nvg-console nvg-rm-calls nvg-bar1-live; do
    printf '%s=' "$k"; plutil -extract "0.$k" raw -o - "$d/nvgd.plist" 2>/dev/null; echo
  done > "$d/nvgd-state.txt"
  ioreg -l -w0 -r -c NVGAControl > "$d/ioreg-nvga.txt" 2>&1
  ioreg -l -w0 -r -c NVGAccelerator > "$d/ioreg-nvgaccelerator.txt" 2>&1
  ioreg -l -w0 -r -c IOFramebuffer > "$d/ioreg-framebuffers.txt" 2>&1
  ioreg -l -w0 -r -c IODisplayConnect > "$d/ioreg-displays.txt" 2>&1
  nvram -p 2>/dev/null | grep -i xnvg > "$d/nvram-xnvg.txt"
  log show --last boot --style compact --predicate \
    'eventMessage CONTAINS[c] "NVRM" OR eventMessage CONTAINS[c] "XnuNvg" OR eventMessage CONTAINS[c] "nvkms" OR eventMessage CONTAINS[c] "nvgd" OR eventMessage CONTAINS[c] "NVGA" OR eventMessage CONTAINS[c] "NVGDisplay" OR eventMessage CONTAINS "10de" OR eventMessage CONTAINS "kConfigOp" OR eventMessage CONTAINS "saveDeviceState" OR eventMessage CONTAINS[c] "panic"' \
    > "$d/log.txt" 2>&1
  log show --last boot --style compact --predicate '(process == "WindowServer" OR process == "SecurityAgent" OR process == "DockHelper") AND (eventMessage CONTAINS[c] "NVG" OR eventMessage CONTAINS[c] "IOSurface" OR eventMessage CONTAINS[c] "display pipe" OR eventMessage CONTAINS[c] "fixed_vert" OR eventMessage CONTAINS[c] "VTMTS")' > "$d/log-presentation.txt" 2>&1
  chmod -R a+rX "$d"
}
up() { echo $(( $(date +%s) - ${boot:-0} )); }
# Fast early snapshots only: avoid waiting on the unified-log store during login.
for t in 15 30; do
  n=$(up); [ "$n" -lt "$t" ] && sleep $(( t - n ))
  d="$O/t$t"; mkdir -p "$d"
  date -u +%FT%TZ > "$d/when.txt"
  ioreg -l -w0 -r -c NVGAccelerator > "$d/ioreg-nvgaccelerator.txt" 2>&1
  ioreg -l -w0 -r -c IOFramebuffer > "$d/ioreg-framebuffers.txt" 2>&1
  chmod -R a+rX "$d"
done
for t in 45 120 300; do
  n=$(up); [ "$n" -lt "$t" ] && sleep $(( t - n ))
  snap "t$t"
done
exit 0
