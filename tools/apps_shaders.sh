#!/bin/bash
# tools/apps_shaders.sh OUT : the Metal shaders of the apps installed on this Mac through NVGMetal's own shader path,
# before anyone opens them (Isaac 16-dic: find the refusals ahead). Read only, offscreen, no GPU and no RM: ws_pipelines
# on the CPU with the NVIDIA compiler mapped by build/libnvg_vulkan.dylib (NVG_OFFLINE_COMPILE), the same plan
# metal/shader/ws_pipelines.py runs in the cloud over the system's metallibs. Steps:
#   1. metal/tools/juegos/metallibs.py cuts every Metal library ("MTLB") out of /Applications/*.app (Xcode left out),
#      ~/Applications, Steam's games and the user's Metal caches, once per sha256 (no user paths in its inventory)
#   2. WS_PIPELINES_ALL=1 ws_pipelines.py over them: every function to an S3 blob or its first refusal
# OUT gets metallibs.json, RESUMEN.md, functions.tsv, causes.tsv (the metallibs themselves stay in OUT/ext, not pushed).
set -u
X=$(cd "$(dirname "$0")/.." && pwd); O=${1:?carpeta de salida}; mkdir -p "$O" || exit 2
F=$X/build/libnvg_vulkan.dylib
[ -f "$F" ] || { echo "apps_shaders: no $F"; exit 2; }
[ -f "$X/build/libair2nvvm.a" ] || { echo "apps_shaders: no build/libair2nvvm.a (research/nvvm_graphics/air2nvvm/build_macos.sh)"; exit 2; }
W=$O/wsp; bash "$X/metal/shader/ws_pipelines_build.sh" "$W" > "$O/ws-build.log" 2>&1 || { echo "apps_shaders: ws_pipelines build failed"; tail -5 "$O/ws-build.log"; exit 2; }
args=()
for a in /Applications/*.app "$HOME"/Applications/*.app; do
  [ -d "$a" ] || continue
  case "$(basename "$a")" in Xcode*) continue;; esac
  n=$(basename "$a" .app | tr -c 'A-Za-z0-9\n' _); args+=("$n=$a")
done
S="$HOME/Library/Application Support/Steam/steamapps/common"; [ -d "$S" ] && args+=("steam=$S")
C=$(getconf DARWIN_USER_CACHE_DIR); [ -d "$C" ] && args+=("cache=$C")
python3 "$X/metal/tools/juegos/metallibs.py" "$O/ext" "${args[@]}" > "$O/metallibs.log" 2>&1; echo "metallibs rc=$?"
cp "$O/ext/metallibs.json" "$O/" 2>/dev/null
mkdir -p "$O/ml"; for m in "$O"/ext/metallibs/*.metallib; do [ -f "$m" ] && ln -sf "$m" "$O/ml/"; done
echo "metallibs $(ls "$O/ml" | wc -l | tr -d ' ')"
WS_PIPELINES_ALL=1 python3 "$X/metal/shader/ws_pipelines.py" "$W/ws_pipelines" "$F" "$O/ml" "$O/ws" 4 > "$O/ws.log" 2>&1; wr=$?; echo "ws_pipelines rc=$wr"
for f in RESUMEN.md functions.tsv causes.tsv; do cp "$O/ws/$f" "$O/" 2>/dev/null; done
tail -1 "$O/ws.log"
exit $wr
