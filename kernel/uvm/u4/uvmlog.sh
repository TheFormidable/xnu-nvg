#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-only
# K-UVM §10: what XnuNvgRM, ukc and nvidia-uvm have printed in this boot, read from the GPU service's own log ring
# (the xnvg-log property, the newest 64 KiB) instead of the unified log, which showed none of these lines in the U4
# boot. Read-only: one ioreg read, as the user. Writes OUT_DIR/xnvg-log.txt and prints the UVM lines of it.
#
#   kernel/uvm/u4/uvmlog.sh OUT_DIR
set -u
PATH=/usr/bin:/bin:/usr/sbin:/sbin
O=${1:?OUT_DIR}; mkdir -p "$O"
ioreg -r -a -c XnuNvgRM > "$O/xnvgrm.plist" 2>/dev/null
if ! plutil -extract 0.xnvg-log raw -o "$O/xnvg-log.txt" "$O/xnvgrm.plist" 2>/dev/null; then
  echo "UVMLOG no xnvg-log: XnuNvgRM is not running, or the kext predates the log ring"; exit 1
fi
echo "UVMLOG $(wc -l < "$O/xnvg-log.txt" | tr -d ' ') lines, $(wc -c < "$O/xnvg-log.txt" | tr -d ' ') bytes -> $O/xnvg-log.txt"
grep -iE 'uvm|ukc' "$O/xnvg-log.txt" | tail -40
exit 0
