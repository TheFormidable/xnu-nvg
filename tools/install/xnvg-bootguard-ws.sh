# SPDX-License-Identifier: GPL-3.0-only
# Waits for a stable WindowServer (docs/reescritura/xnvg-bootguard-ws.md). Sourced by xnvg-bootguard.sh.
# Derived from nullmoth/nvidia-macos-driver package/install.sh; moved here unchanged to be rewritten whole.
# Copyright (C) 2026 NullMoth Systems and contributors.
BOOT=$(sysctl -n kern.boottime 2>/dev/null | sed -n 's/^{ sec = \([0-9][0-9]*\),.*/\1/p')
ws_reports() {
  local c=0 f m
  [ -n "$BOOT" ] || { echo 0; return; }
  for f in "$DR"/WindowServer*.ips; do
    [ -f "$f" ] || continue
    m=$(stat -f %m "$f" 2>/dev/null) || continue
    [ "$m" -ge "$BOOT" ] && c=$((c + 1))
  done
  echo $c
}
pids=" "; t=0
while [ $t -lt 240 ]; do
  p=$(pgrep -x WindowServer 2>/dev/null | head -1)
  if [ -z "$p" ]; then sleep 5; t=$((t + 5)); continue; fi
  case "$pids" in *" $p "*) ;; *) pids="$pids$p ";; esac
  r0=$(ws_reports); sleep "$WAIT"; t=$((t + WAIT))
  p2=$(pgrep -x WindowServer 2>/dev/null | head -1); r1=$(ws_reports)
  if [ "$p2" = "$p" ] && [ "$r1" = "$r0" ]; then
    nvram -d xnvg-starts 2>/dev/null; nvram -d xnvg-ws-loop 2>/dev/null
    rm -f "$STATE/restored"
    say "WindowServer $p stayed up ${WAIT} s: a good start (xnvg-starts cleared)"
    exit 0
  fi
  [ -n "$p2" ] && case "$pids" in *" $p2 "*) ;; *) pids="$pids$p2 ";; esac
  set -- $pids
  if { [ "$r1" -ge 3 ] || [ $# -ge 4 ]; } && ioreg -r -c NVGFramebuffer -d 1 2>/dev/null | grep -q NVGFramebuffer; then
    prev=$(nvram xnvg-ws-loop 2>/dev/null | awk '{print $2}')
    nvram xnvg-starts=%02; nvram xnvg-ws-loop=1
    say "WindowServer keeps dying ($r1 reports, $# processes) on NVGFramebuffer: the driver is off from the next boot"
    if [ -z "$prev" ] && [ "$(stat -f %Su /dev/console 2>/dev/null)" = root ]; then say "restarting from the login window"; shutdown -r now; fi
    exit 0
  fi
done
say "no stable desktop within 4 minutes: the start keeps its count ($n)"
