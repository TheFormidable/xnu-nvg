#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-only
# B4: the boot guard's job, installed by tools/install/xnvg_interno.sh as a launchd daemon (RunAtLoad, root).
# The kernel (XnuNvgRM, xnvgguard=1) adds one to NVRAM xnvg-starts at every start and stays inert once it reads 2. This job
# says when a start was good: the same WindowServer for 45 s with no new WindowServer report since boot clears the count.
# A WindowServer that keeps dying while NVGFramebuffer drives the display sets the count to 2, so the next boot comes up on
# the firmware's framebuffer, and restarts once from the login window. When the guard closed the gate on this boot and
# the install left a previous driver (BACKUP/restore.sh), that driver is put back and the Mac restarts once.
# XNVG_GUARD_ROOT (tests only) prefixes every path; the tools are found in PATH (the test puts shims first).
R=${XNVG_GUARD_ROOT:-}
LOG=$R/Library/Logs/xnvg-bootguard.log
STATE=$R/Library/Application\ Support/xnu-nvg/bootguard
DR=$R/Library/Logs/DiagnosticReports
WAIT=${XNVG_GUARD_WAIT:-45}
say() { echo "$(date '+%F %T') $*" >> "$LOG"; }
starts() { nvram xnvg-starts 2>/dev/null | awk '{print $2}' | tr -d '%' | sed 's/^0*//'; }
case " $(nvram boot-args 2>/dev/null | cut -f2-) " in *" xnvgguard=1 "*) ;; *) exit 0;; esac
mkdir -p "$STATE" "$(dirname "$LOG")"
n=$(starts); n=${n:-0}
# the gate stayed closed this boot: XnuNvgRM is in the collection but published nothing
if [ "$n" -ge 2 ] && ! ioreg -r -c XnuNvgRM -d 1 2>/dev/null | grep -q XnuNvgRM; then
  if [ -x "$STATE/restore.sh" ] && [ ! -e "$STATE/restored" ]; then
    say "the driver did not reach a stable desktop twice; restoring the previous one ($STATE/restore.sh) and restarting"
    "$STATE/restore.sh" >> "$LOG" 2>&1 && touch "$STATE/restored" && nvram -d xnvg-starts && shutdown -r now
    exit 0
  fi
  say "the boot guard kept the driver off (xnvg-starts=$n); sudo nvram -d xnvg-starts turns it on at the next boot"
  exit 0
fi
# ws_reports and the loop below are adapted from the driver of reference (package/install.sh).
# Copyright (C) 2026 NullMoth Systems and contributors. SPDX-License-Identifier: GPL-3.0-only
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
