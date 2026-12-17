#!/bin/bash
# tools/tanda/36-acc-import.sh OUT: (1) WindowServer's IMPORT_OBJECT_FROM_FD (NV0000 0x3d06) refusals this boot, with 3 lines
# around each (seen once at boot, errno 22/16, not reproduced in a saved log yet); (2) NVGA 0.6.42's raw dumps of display-pipe
# transactions (txn-dump), to find where the gamma table hangs. Read only: no sudo, no windows, < 2 min.
set -u
O=${1:?carpeta de resultados}; mkdir -p "$O" || exit 2
lim() { perl -e 'alarm shift; exec @ARGV' "$@"; }
lim 90 /usr/bin/log show --last boot --style compact --predicate 'process == "WindowServer"' 2>/dev/null | grep -B3 -A3 'cmd=0x3d06' | cut -c1-300 > "$O/ws-3d06.txt"
n=$(grep -c 'REFUSED.*cmd=0x3d06' "$O/ws-3d06.txt")
if [ "$n" = 0 ]; then echo "CHECK PASS ACC IOSurface: import/export, page-on/off — no IMPORT_OBJECT_FROM_FD (0x3d06) refusal in WindowServer this boot"
else echo "CHECK FAIL ACC IOSurface: import/export, page-on/off — $n IMPORT_OBJECT_FROM_FD (0x3d06) refusals in WindowServer: $(grep -m1 'REFUSED.*cmd=0x3d06' "$O/ws-3d06.txt" | cut -c1-160) (ws-3d06.txt)"; fi
lim 60 /usr/bin/log show --last boot --style compact --predicate 'eventMessage CONTAINS "NVGA: txn-dump"' 2>/dev/null | grep 'txn-dump' | cut -c1-200 > "$O/txn-dump.txt"
echo "txn-dump: $(wc -l < "$O/txn-dump.txt") lines in $O/txn-dump.txt (NVGA 0.6.42+; for the gamma format)"
