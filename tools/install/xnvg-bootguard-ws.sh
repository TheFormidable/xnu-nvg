# shellcheck shell=bash
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 TheFormidable
# Waits for a stable WindowServer (docs/reescritura/xnvg-bootguard-ws.md). Sourced by xnvg-bootguard.sh: uses its say,
# $DR, $STATE, $WAIT and $n, and ends the script.
booted=$(sysctl -n kern.boottime 2>/dev/null | sed -n 's/^{ sec = \([0-9]*\),.*/\1/p')

crash_reports() {  # WindowServer reports written since this boot
  local report total=0
  if [ -n "$booted" ]; then
    for report in "$DR"/WindowServer*.ips; do
      [ -e "$report" ] && [ "$(stat -f %m "$report" 2>/dev/null || echo 0)" -ge "$booted" ] && total=$((total + 1))
    done
  fi
  echo "$total"
}
window_server() { pgrep -x WindowServer 2>/dev/null | head -1; }

seen=" " distinct=0 elapsed=0
while [ "$elapsed" -lt 240 ]; do
  pid=$(window_server)
  if [ -z "$pid" ]; then
    sleep 5
    elapsed=$((elapsed + 5))
    continue
  fi
  case $seen in *" $pid "*) ;; *) seen="$seen$pid "; distinct=$((distinct + 1));; esac
  before=$(crash_reports)
  sleep "$WAIT"
  elapsed=$((elapsed + WAIT))
  now=$(crash_reports)
  if [ "$(window_server)" = "$pid" ] && [ "$now" -le "$before" ]; then
    nvram -d xnvg-starts 2>/dev/null
    nvram -d xnvg-ws-loop 2>/dev/null
    rm -f "$STATE/restored"
    say "WindowServer $pid stable for $WAIT s: a good start (xnvg-starts cleared)"
    exit 0
  fi
  if { [ "$now" -ge 3 ] || [ "$distinct" -ge 4 ]; } &&
     ioreg -r -c NVGFramebuffer -d 1 2>/dev/null | grep -q NVGFramebuffer; then
    again=0
    nvram xnvg-ws-loop >/dev/null 2>&1 && again=1
    nvram xnvg-starts=%02
    nvram xnvg-ws-loop=1
    say "WindowServer keeps dying on NVGFramebuffer ($now reports, $distinct processes): the next boot keeps the driver off"
    if [ "$again" = 0 ] && [ "$(stat -f %Su /dev/console 2>/dev/null)" = root ]; then
      say "restarting from the login window"
      shutdown -r now
    fi
    exit 0
  fi
done
say "no stable desktop in 240 s: this boot keeps its count (xnvg-starts=$n)"
exit 0
