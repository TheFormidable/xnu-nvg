#!/bin/bash
# avplay.sh DIR: three runs of avplay (as QuickTime plays) against the vtref oracle, with the decoder's log.
#   DIR holds avplay, out/NVGVideoDecoder.bundle; MOVIE and REF default to the iuno test of 14-dic.
D=${1:-$HOME/xnu-nvg-work/vt-census/qt2}; M=${2:-$HOME/xnu-nvg-work/vt-census/qt/iuno.mp4}; R=${3:-$HOME/xnu-nvg-work/vt-census/qt/iuno.md5}
P=$(ls -d "$D"/out/NVGVideoDecoder.bundle/Contents/MacOS/NVGVideoDecoder 2>/dev/null | head -1)
A=$(ls "$D"/avplay "$D"/out/avplay 2>/dev/null | head -1)
[ -x "$A" ] && [ -f "$P" ] && [ -f "$M" ] && [ -f "$R" ] || { echo "AVPLAY_SH FAIL: avplay=$A plugin=$P movie=$M ref=$R"; exit 2; }
for run in a b c; do
  log stream --style compact --predicate 'subsystem == "org.xnu-nvg.nvgvideo"' > "$D/avplay-$run-log.txt" 2>&1 & L=$!
  sleep 1
  case $run in
    a) "$A" --seconds 3 "$M" "$R" ;;
    b) NVGVIDEO_PLUGIN="$P" "$A" --seconds 3 "$M" "$R" ;;
    c) NVGVIDEO_OWN_POOL=0 NVGVIDEO_PLUGIN="$P" "$A" --seconds 3 "$M" "$R" ;;
  esac > "$D/avplay-$run.txt" 2>&1
  sleep 1; kill $L 2>/dev/null
  echo "== $run: $(tail -1 "$D/avplay-$run.txt")"
  grep -m3 -E 'destination attributes|pool ' "$D/avplay-$run-log.txt" | cut -c1-600
done
echo "== b, primeras imágenes:"; grep -m10 '^frame' "$D/avplay-b.txt"
