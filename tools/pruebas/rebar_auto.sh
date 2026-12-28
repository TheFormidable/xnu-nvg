#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# Read only. After a cold boot (full power off, not from Windows) with Resizable BAR on Auto: what the driver found and
# what the card did. Writes ~/xnu-nvg-work/rebar-auto/<date>.txt, whether Metal came up or not.
set -u
O=$HOME/xnu-nvg-work/rebar-auto; mkdir -p "$O"; F=$O/$(date +%Y%m%d-%H%M%S).txt
{
    sysctl -n kern.boottime kern.osversion
    log show --last boot --style compact --predicate 'eventMessage CONTAINS "BAR1" OR eventMessage CONTAINS "BAR placement" OR eventMessage CONTAINS "probably locked" OR eventMessage CONTAINS "Xid" OR eventMessage CONTAINS "console:" OR eventMessage CONTAINS "MetalDevice"' 2>/dev/null
    ioreg -lw0 -r -n VGA | grep -E '"(IODeviceMemory|assigned-addresses|reg)"'
} > "$F"
grep -E 'BAR1 before|BAR1 placed|probably locked|Xid' "$F" | head -12
echo "REBAR: guardado en $F"
