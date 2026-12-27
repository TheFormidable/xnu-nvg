#!/bin/bash
# tools/tanda/50-mtl-sondas.sh RESULTADOS: sondas offscreen de Metal (NVGMetal instalado) y de vídeo (NVGVideoDecoder por VideoToolbox).
# Sin sudo, sin ventanas: compila tools/tanda/sondas/*.m y metal/video/gpu/vtref.m y los ejecuta con timeout.
# Salida: CHECK PASS|FAIL|SKIP MTL|VID <fila> — detalle (fila = fila M de docs/AUDITORIA-REFERENCIA.md o la función probada).
R=${1:?carpeta de resultados}; mkdir -p "$R/bin" || exit 2
X=$(cd "$(dirname "$0")/../.." && pwd); S=$X/tools/tanda/sondas
B=${NVGMETAL_BUNDLE:-/Library/GPUBundles/NVGMetal.bundle}; PL=$B/Contents/MacOS/NVGVideoDecoder
# the video probes measure the runtime under test: NVG_RUNTIME_LIB if given, else the bundle's own (k1-results/pa5-paso9)
[ -n "${NVG_RUNTIME_LIB:-}" ] || [ ! -f "$B/Contents/MacOS/libnvg_vulkan.dylib" ] || export NVG_RUNTIME_LIB="$B/Contents/MacOS/libnvg_vulkan.dylib"
AB=/Applications/AngryBirdsReloaded.app/Contents/Resources/Data/StreamingAssets/Videos   # solo se leen sus MP4, el juego no se abre
MP4=()   # the developer's clips when they are there; else two made here with our encoder (below)
if [ -n "${NVG_TANDA_MP4:-}" ]; then for m in $NVG_TANDA_MP4; do MP4+=("$m"); done
else for m in "$AB/RELOADED_Tutorial_Wingman_1920x1080_30fps_h264_2mbit.mp4" "$X/../vt-census/qt/iuno.mp4"; do [ -f "$m" ] && MP4+=("$m"); done; fi
. "$X/tools/tanda/lib-cc.sh"
FW="-framework Foundation -framework Metal -framework IOKit -framework IOSurface -framework CoreImage -framework CoreGraphics -framework MetalFX -framework MetalPerformanceShaders
    -framework AVFoundation -framework VideoToolbox -framework CoreMedia -framework CoreVideo"
to() { local s=$1; shift; perl -e 'alarm shift; exec @ARGV' "$s" "$@"; }   # timeout de macOS: rc 142 = colgado
chk() { echo "CHECK $1 $2 $3 — $4"; }
[ -d "$B" ] || { chk SKIP MTL bundle "$B no existe"; exit 0; }

# name comp fila marca-PASS segundos args...
sonda() {
  local n=$1 c=$2 f=$3 ok=$4 t=$5; shift 5
  local src=$S/$n.m; [ $n = vtref ] && src=$X/metal/video/gpu/vtref.m
  [ -x "$R/bin/$n" ] || { chk FAIL $c $f "$n no compila: $(head -1 "$R/$n.build.txt")"; return; }
  local t0=$SECONDS
  to $t "$R/bin/$n" "$@" > "$R/$n.txt" 2>&1; local rc=$?
  local last; last=$(grep -a -- "$ok" "$R/$n.txt" | tail -1); [ -n "$last" ] || last=$(grep -av '^NVG_\|^nvg:\|JIT session' "$R/$n.txt" | grep -aiE 'fail|nil|error' | head -2 | tr '\n' ';')
  [ -n "$last" ] || last=$(grep -av '^NVG_' "$R/$n.txt" | tail -1); last=$(echo "$last" | cut -c1-220)
  echo "$n $((SECONDS - t0)) s" >> "$R/tiempos.txt"
  if [ $rc = 142 ]; then chk FAIL $c $f "$n COLGADO (>${t}s)"
  elif grep -aq -- "$ok" "$R/$n.txt"; then chk PASS $c $f "$n: $last"
  else chk FAIL $c $f "$n rc=$rc: $last"; fi
}

# compile every probe first, several at once (CPU only; the probes then run one by one on the GPU). A probe whose source
# did not change since another run is taken from the cache instead
C=${NVG_TANDA_CACHE:-$HOME/Library/Caches/nvg-tanda}; mkdir -p "$C"
. "$X/tools/pjobs.sh"
cc1() { local src=$S/$1.m; case $1 in vtref|vtenc) src=$X/metal/video/gpu/$1.m;; esac; rm -f "$R/bin/$1"
  [ -z "${NVG_PRUEBA_BIN:-}" ] || { tanda_cc "$1" "$R/bin/$1" > "$R/$1.build.txt" 2>&1; return; }
  local k; k=$C/$1-$( { echo "$FW"; cat "$src" "$X"/metal/video/gpu/*.h; } | shasum | cut -c1-16)
  if [ -x "$k" ]; then cp "$k" "$R/bin/$1"; return; fi
  tanda_cc "$1" "$R/bin/$1" > "$R/$1.build.txt" 2>&1 || return
  cp "$R/bin/$1" "$k.$$" && mv "$k.$$" "$k"; }
t0=$SECONDS
for n in lanczos mpslanczos bc3 tgmem fcx buftex binst mfxrun yuv422 upasync pretrans fpslimit cigris bgra vtref vtenc; do par cc1 $n; done
par_wait || true
echo "compilar $((SECONDS - t0)) s" >> "$R/tiempos.txt"

sonda lanczos MTL M38 'LANCZOS PASS' 90 "$B"
sonda mpslanczos MTL S11 'MPSLANCZOS PASS' 60 "$B"   # MPS Lanczos (imageblocks explícitos en la referencia)
sonda bc3     MTL 'copyFromBuffer:toTexture:(BC3,mips_2x2/1x1)' 'BC3 PASS' 30 "$B"
sonda tgmem   MTL M14 'TGMEM PASS' 60 "$B"
sonda fcx     MTL M26 'FCX PASS' 30 "$B"
sonda buftex  MTL M39 'BUFTEX PASS' 30 "$B"
sonda binst   MTL '[[base_instance]]' 'BINST PASS' 30 "$B"
sonda mfxrun  MTL M35 'MFX PASS' 60 "$B"
sonda yuv422  MTL M17 'YUV422 PASS' 30 "$B"
sonda upasync MTL M28 'UPASYNC PASS' 30 "$B"
sonda pretrans MTL M27 'PRETRANS PASS' 90 "$B"
sonda fpslimit MTL M32 'FPSLIMIT PASS' 30 "$B"
grep -q "IOSurface '2vuy'.*rewritten linear.*PASS" "$R/yuv422.txt" 2>/dev/null \
  && chk PASS MTL 'M17(IOSurface)' "yuvs/2vuy sobre IOSurface, reescritas por CPU: PASS" \
  || chk FAIL MTL 'M17(IOSurface)' "$(grep -a "IOSurface" "$R/yuv422.txt" 2>/dev/null | grep -av PASS | head -1 | cut -c1-200)"

# cigris: kernel CI y Lanczos; centro esperado ~128 255 64 255 en las dos imágenes
sonda cigris  MTL M38 'centro RGBA' 60 "$B" > /dev/null
if awk '/centro RGBA/{n++; if($6<124||$6>132||$7<251||$8<60||$8>68||$9<251) bad=1} END{exit !(n==2&&!bad)}' "$R/cigris.txt" 2>/dev/null; then
  chk PASS MTL 'M38(CIColorKernel)' "$(grep -a 'centro RGBA' "$R/cigris.txt" | cut -d'(' -f1 | tr '\n' ';')"
else chk FAIL MTL 'M38(CIColorKernel)' "$(grep -av '^NVG_INPROC' "$R/cigris.txt" 2>/dev/null | tail -2 | tr '\n' ';' | cut -c1-220)"; fi

# vídeo: el decodificador del bundle instalado contra el de Apple en CPU
[ -f "$PL" ] || { chk SKIP VID NVGVideoDecoder "$PL no existe"; exit 0; }
if [ ${#MP4[@]} = 0 ]; then   # no clip on this Mac: our VideoToolbox encoder makes them (a check of its own)
  for c in avc1 hvc1; do
    NVGMETAL_VIDEO=0 NVGVIDEO_PLUGIN=$PL to 120 "$R/bin/vtenc" --codec $c --size 1280x720 --frames 90 "$R/vt-$c.mp4" > "$R/vtenc-$c.txt" 2>&1; rc=$?
    l=$(grep -a '^vtenc .*PASS$' "$R/vtenc-$c.txt" | tail -1)
    if [ -n "$l" ] && [ $rc = 0 ]; then chk PASS VID "VTCompressionSession($c)" "${l##*/}"; MP4+=("$R/vt-$c.mp4")
    else chk FAIL VID "VTCompressionSession($c)" "rc=$rc $(grep -av '^NVG' "$R/vtenc-$c.txt" | tail -2 | tr '\n' ';' | cut -c1-200)"; fi
  done
fi
for m in ${MP4[@]+"${MP4[@]}"}; do
  [ -f "$m" ] || { chk SKIP VID 'VTDecompressionSession' "falta $m"; continue; }
  k=$(basename "$m" .mp4 | cut -c1-40)
  # bgra: destino BGRA + MetalCompatibility (como Angry Birds), hw contra sw, cuenta negros y repetidos. Rápida: solo el
  # primer clip (el de Angry Birds) y 45 cuadros; el decodificado exacto de todos los clips lo comprueba vtref abajo
  if [ "${NVG_TANDA_LARGA:-0}" = 1 ] || [ "$m" = "${MP4[0]}" ]; then
  nb=45; [ "${NVG_TANDA_LARGA:-0}" = 1 ] && nb=90; t0=$SECONDS
  NVGMETAL_VIDEO=0 NVGVIDEO_PLUGIN=$PL to 120 "$R/bin/bgra" "$m" $nb > "$R/bgra-$k.txt" 2>&1; rc=$?
  l=$(grep -a 'BGRA hw vs sw' "$R/bgra-$k.txt" | cut -c1-220)
  if [ $rc = 142 ]; then chk FAIL VID 'VTDecompressionSession(BGRA)' "$k COLGADO"
  elif [[ $l == *'-> PASS' ]]; then chk PASS VID 'VTDecompressionSession(BGRA)' "$k: $l"
  else chk FAIL VID 'VTDecompressionSession(BGRA)' "$k rc=$rc: ${l:-$(tail -1 "$R/bgra-$k.txt" | cut -c1-200)}"; fi
  echo "bgra $k $((SECONDS - t0)) s" >> "$R/tiempos.txt"
  fi
  # vtref: framemd5 de 60 cuadros, --sw (oráculo) contra --hw (NVGVideoDecoder)
  t0=$SECONDS
  to 120 "$R/bin/vtref" --sw --frames 60 "$m" "$R/$k-sw.md5" > "$R/vtref-$k-sw.txt" 2>&1
  NVGMETAL_VIDEO=0 NVGVIDEO_PLUGIN=$PL to 120 "$R/bin/vtref" --hw --frames 60 "$m" "$R/$k-hw.md5" > "$R/vtref-$k-hw.txt" 2>&1; rc=$?
  r=$(md5_iguales "$R/$k-sw.md5" "$R/$k-hw.md5")
  [ $rc = 142 ] && r="FAIL hw COLGADO"
  echo "vtref $k $((SECONDS - t0)) s" >> "$R/tiempos.txt"
  chk "${r%% *}" VID 'VTDecompressionSession(hw,framemd5)' "$k: ${r#* }; $(grep -a "$k" "$R/vtref-$k-hw.txt" | tail -1 | cut -d, -f2- | sed "s/ ->.*//" | cut -c1-100)"
done
exit 0
