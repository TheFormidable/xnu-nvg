#!/bin/bash
S=$(dirname "$0"); R=$1; L=~/xnu-nvg-work/.gpu-lock
until mkdir "$L" 2>/dev/null; do sleep 15; done
echo "Claude reinicio26 gl-pc3 Ajedrez $(date +%T)" > $L/owner; trap 'rm -rf "$L"' EXIT
pgrep -x Chess >/dev/null && { echo "Ajedrez ya abierto: no lo toco"; exit 3; }
for m in normal capa; do
  E=; [ $m = capa ] && E="NVGGL_LAYER=1"
  T=$(date "+%Y-%m-%d %H:%M:%S"); echo "== $m $T"
  env $E /System/Applications/Chess.app/Contents/MacOS/Chess > $R/chess-$m.out 2>&1 & P=$!
  sleep 20
  w=$(swift -e 'import CoreGraphics; let l = CGWindowListCopyWindowInfo([.optionOnScreenOnly], kCGNullWindowID) as! [[String: Any]]; for d in l where (d["kCGWindowOwnerPID"] as? Int) == Int(CommandLine.arguments[1])! && (d["kCGWindowLayer"] as? Int) == 0 { print(d["kCGWindowNumber"]!); break }' $P 2>/dev/null)
  echo "pid $P ventana ${w:-ninguna}"
  [ -n "$w" ] && screencapture -x -o -l "$w" $R/chess-$m.png && $S/pix $R/chess-$m.png
  sleep 5; kill $P; sleep 2; kill -0 $P 2>/dev/null && kill -9 $P; wait $P 2>/dev/null
  /usr/bin/log show --start "$T" --info --style compact --predicate 'subsystem == "com.theformidable.xnu-nvg.gl"' 2>/dev/null | grep -a "Chess\[$P" > $R/nvggl-chess-$m.log
  echo "NVGGL: on $(grep -ac 'NVIDIA on for' $R/nvggl-chess-$m.log) took $(grep -ac 'NVIDIA took' $R/nvggl-chess-$m.log) capa $(grep -ac 'presenting through a CALayer' $R/nvggl-chess-$m.log) capa-off $(grep -ac 'layer present off' $R/nvggl-chess-$m.log) FAIL $(grep -ac FAIL $R/nvggl-chess-$m.log)"
  grep -aE 'took|CALayer|layer present off|ms per frame' $R/nvggl-chess-$m.log | cut -c95-330 | head -4
  echo "Xid/hash: $(/usr/bin/log show --start "$T" --style compact --predicate 'process == "kernel" AND (eventMessage CONTAINS "NVRM: Xid" OR eventMessage CONTAINS "hash_mismatch")' 2>/dev/null | grep -cE 'Xid|hash_mismatch')  caídas: $(ls ~/Library/Logs/DiagnosticReports | grep -c "Chess-$(date +%Y-%m-%d)")"
done
