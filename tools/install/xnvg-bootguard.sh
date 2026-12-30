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
# the wait for a stable WindowServer
. "$(dirname "$0")/xnvg-bootguard-ws.sh"
