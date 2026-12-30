#!/bin/bash
# tools/tanda/70-cuda.sh OUT : CUDA (libcuda 620.70.06 in-process over NVGRM + its UVM), cuc10 of the CUDA thread.
# No sudo, no windows: phase c of rt_probe offscreen (cuInit, primary context, cuMemAlloc, sm_120 cubin launched with
# AUTO and BLOCKING_SYNC, 1024 words checked by CPU), via tools/cuinit/cuinit.sh with cudaboost,cubin,curep=4.
# CUDA is not a row of tools/paridad_pct.py (the reference offers none): the row field is "-".
set -u
X=$(cd "$(dirname "$0")/../.." && pwd); O=${1:?out}; mkdir -p "$O" || exit 2
. "$X/tools/cuinit/avisos.sh"
c() { echo "CHECK $1 CUDA $2 - $3"; }
timeout() { local s=$1; shift; perl -e 'alarm shift; exec @ARGV' "$s" "$@"; local r=$?; [ $r = 142 ] && r=124; return $r; }   # macOS has no coreutils timeout
# A result is read wherever it sits in its line. A test's stdout and the runtime's trace (stderr) share one file, and
# the runtime writes a trace line in several pieces (native/io_trace.h), so what another thread prints meanwhile lands
# in the middle of it: on 25-dic cuDNN's "CUDA_LIBS cudnn PASS" came out after half a NVG_IO line, was not found at the
# start of a line and gave a FAIL. first/last FILE ERE [WIDTH]: the first/last match of ERE in FILE, from the match on.
first() { LC_ALL=C grep -a -o -E "($2).*" "$1" 2>/dev/null | head -1 | cut -c1-"${3:-200}"; }
last() { LC_ALL=C grep -a -o -E "($2).*" "$1" 2>/dev/null | tail -1 | cut -c1-"${3:-200}"; }
# res [MARK]: the probe's last RES line (of that mark), whole; live MARK: its rm_live, the RM connections open then
res() { last "$O/probe.log" "RES ${1:-[A-Za-z0-9_]+} fds=[0-9]+ sockets=[0-9]+ rm_live=-?[0-9]+ threads=[0-9]+ rss_mb=[0-9.]+" 300; }
live() { res "$1" | sed 's/.*rm_live=\(-\{0,1\}[0-9]*\).*/\1/'; }
uvm=$(ioreg -r -c XnuNvgRM -d 1 -w0 2>/dev/null | sed -n 's/.*"xnvg-uvm" = "\(.*\)"/\1/p' | head -1)
[ "$uvm" = ready ] || { c SKIP uvm "xnvg-uvm=${uvm:-absent}: NVGRM sin --uvm en este arranque"; exit 0; }
c PASS uvm "xnvg-uvm=ready"
# Pánico cuc9/cuc11 (uvm_api_free -> mem_unmap_gpu -> ce_semaphore_release, push fuera de página): ningún proceso CUDA en GPU
# hasta que Isaac valide un NVGRM con el arreglo. El OK es el UUID del NVGRM cargado escrito en /Users/Shared/xnu-nvg/cuda-gpu-ok.
u=$(kextstat -l 2>/dev/null | sed -n 's/.*com\.theformidable\.xnu-nvg\.NVGRM ([^)]*) \([0-9A-F-]*\).*/\1/p' | head -1)
ok=$(cat /Users/Shared/xnu-nvg/cuda-gpu-ok 2>/dev/null)
[ -n "$u" ] && [ "$u" = "$ok" ] || { c SKIP gpu "CUDA en GPU solo con el OK de Isaac (pánico de UVM FREE arreglado en dc9055a; NVGRM ${u:-?}; OK de Isaac en /Users/Shared/xnu-nvg/cuda-gpu-ok)"; exit 0; }
# build/ of this checkout, rebuilt only when HEAD changed (stamp build/.inproc-commit)
h=$(git -C "$X" rev-parse HEAD)
if [ ! -x "$X/build/test_rt_probe" ] || [ "$(cat "$X/build/.inproc-commit" 2>/dev/null)" != "$h" ]; then
  if timeout 400 bash "$X/native/build_inproc.sh" > "$O/build.txt" 2>&1; then echo "$h" > "$X/build/.inproc-commit"
  else c FAIL build "build_inproc (ver build.txt)"; exit 0; fi
fi
T=tanda-$(date +%Y%m%d-%H%M%S)
# Second argument "optix": phase o as well (OptiX on libcuda's context: one triangle traced, every pixel checked by CPU).
# Phase m always: the CUDA memory API (info, memset, pinned + async copies). "managed" in the second argument (a comma
# list, e.g. optix,managed) adds its unified-memory subtest (cuMemAllocManaged: CPU and GPU page faults through UVM).
PH=cm; LIM=600; OPT=cudaboost,cubin,curep=4  # cuinit.sh reads the whole boot's log first: a minute or two late in a boot
# "api" adds phase a: the rest of the driver API (attributes, PTX JIT, linker, contexts, streams, threads, graphs, 1 GiB, errors).
case ",${2:-}," in *,api,*) PH=${PH}a; LIM=720;; esac
# "vk" adds phase v: CUDA <-> Vulkan interop (external memory and semaphores by opaque fd).
case ",${2:-}," in *,vk,*) PH=${PH}v; LIM=$((LIM + 60));; esac
case ",${2:-}," in *,optix,*) PH=${PH}o; LIM=$((LIM + 120));; esac
case ",${2:-}," in *,managed,*) OPT=$OPT,cumanaged;; esac
# "img" adds phase i (CUDA as NVIDIA's Smooth Motion layer uses it), in a probe process of its own: at the end of this script.
timeout $LIM "$X/tools/cuinit/cuinit.sh" "$T" $PH $OPT > "$O/cuinit.txt" 2>&1; rc=$?
D=$X/tools/cuinit/runs/$T; P=$X/tools/cuinit/runs/s148-$T/probe.log
cp "$D"/*.txt "$D"/*.log "$O/" 2>/dev/null; cp "$P" "$O/probe.log" 2>/dev/null
[ "$rc" = 3 ] && { c SKIP rm "XnuNvgRM no ready"; exit 0; }
[ "$rc" = 124 ] && c FAIL tiempo "cuinit.sh pasó de $LIM s"
g() { first "$O/probe.log" "$1" "${2:-200}"; }
# Probes from 25-dic-2026 on use OptiX twice in the process: the first use traces on a CUDA context and releases it, the
# second traces on a new one and then runs the denoiser, and its lines are "RT_PROBE OPTIX2_...". An older probe uses
# OptiX once, denoiser included. od: the name of the use that has the denoiser.
od=OPTIX; grep -q 'RT_PROBE OPTIX2_' "$O/probe.log" 2>/dev/null && od=OPTIX2
l=$(g 'cuInit\(0\) in'); [ -n "$l" ] && c PASS cuInit "$l" || c FAIL cuInit "$(g 'RT_PROBE CUDA_(REFUSED|FAIL)')"
l=$(g 'RT_PROBE CUDA_(REFUSED|FAIL)'); [ -z "$l" ] && grep -q 'module+function (cubin' "$O/probe.log" 2>/dev/null && c PASS contexto "primary ctx + cuMemAlloc + cubin sm_120" || c FAIL contexto "${l:-sin module+function}"
for m in auto blocking; do
  l=$(g "RT_PROBE CUDA_LATENCY [a-z_-]*$m")
  case "$l" in *" PASS words 1024/1024"*) c PASS "kernel-$m" "${l#RT_PROBE CUDA_LATENCY }";; "") c FAIL "kernel-$m" "sin CUDA_LATENCY";; *) c FAIL "kernel-$m" "${l#RT_PROBE CUDA_LATENCY }";; esac
done
for m in info memset pinned managed; do
  case "$m,$OPT" in managed,*cumanaged*) ;; managed,*) continue;; esac
  l=$(g "RT_PROBE CUDA_MEM $m ")
  # managed: one page of right words is a failure too when it comes late. It is 1-25 ms; 442 on macOS 26.7.5
  # (28-dic-2026), the time macOS takes to look for the 2 MiB in a row that nvidia-uvm asked for (ukc_page.c).
  case "$l" in *"CUDA_MEM managed PASS"*" in "*) t=${l##* in }; [ "${t%%.*}" -le 100 ] || l="RT_PROBE CUDA_MEM ${l#*managed PASS }: más de 100 ms para una página";; esac
  case "$l" in *"CUDA_MEM $m PASS"*) c PASS "mem-$m" "${l#RT_PROBE CUDA_MEM $m PASS }";; "") c FAIL "mem-$m" "sin línea CUDA_MEM $m";; *) c FAIL "mem-$m" "${l#RT_PROBE CUDA_MEM }";; esac
done
case $PH in *a*)
  for m in attrs ptx link ctx streams threads hostreg async graph big errors ipc; do
    l=$(g "RT_PROBE CUDA_API $m " 220)
    case "$l" in *"CUDA_API $m PASS"*) c PASS "api-$m" "${l#RT_PROBE CUDA_API $m PASS }";; *"CUDA_API $m SKIP"*) c SKIP "api-$m" "${l#RT_PROBE CUDA_API $m SKIP }";;
      "") c FAIL "api-$m" "sin línea CUDA_API $m (último paso: $(last "$O/probe.log" 'cuda api: '))";; *) c FAIL "api-$m" "${l#RT_PROBE CUDA_API }";; esac
  done;;
esac
case $PH in *v*)
  for m in memory semaphore; do
    l=$(g "RT_PROBE CUDA_VK $m " 220)
    case "$l" in *"CUDA_VK $m PASS"*) c PASS "vk-$m" "${l#RT_PROBE CUDA_VK $m PASS }";;
      "") c FAIL "vk-$m" "sin línea CUDA_VK $m ($(last "$O/probe.log" 'RT_PROBE CUDA_VK' 160))";; *) c FAIL "vk-$m" "${l#RT_PROBE CUDA_VK }";; esac
  done
  # The whole phase a second time in the same process (probes from 25-dic-2026 on; an older probe prints no line):
  # the RM connections it leaves must be the ones the first time left ("recursos" below uses it).
  l=$(g 'RT_PROBE CUDA_VK again ' 220)
  case "$l" in *"CUDA_VK again PASS"*) c PASS vk-again "${l#RT_PROBE CUDA_VK again PASS }";; *"CUDA_VK again SKIP"*) c SKIP vk-again "${l#RT_PROBE CUDA_VK again SKIP }";;
    "") ;; *) c FAIL vk-again "${l#RT_PROBE CUDA_VK }";; esac;;
esac
if case $PH in *o*) true;; *) false;; esac; then
  l=$(g 'RT_PROBE OPTIX_(TRACE|REFUSED|FAIL|SKIP)')
  case "$l" in *"OPTIX_TRACE PASS"*) c PASS optix "${l#RT_PROBE OPTIX_TRACE }";; *OPTIX_SKIP*) c SKIP optix "${l#RT_PROBE }";; "") c FAIL optix "sin línea OPTIX";; *) c FAIL optix "${l#RT_PROBE }";; esac
  # A probe built without the OptiX headers ran nothing of OptiX: its denoiser and its disk cache have no result.
  case "$l" in *OPTIX_SKIP*) ;; *)
    # The second use of OptiX in the same process (an older probe prints no line): with its tracing context destroyed
    # it must have the RM connections the first use had there ("recursos" below uses it). A step that failed goes with it.
    l=$(g 'RT_PROBE OPTIX again ' 220); x=$(g 'RT_PROBE OPTIX2_(REFUSED|FAIL)' 200)
    case "$l" in *"OPTIX again PASS"*) c PASS optix-again "${l#RT_PROBE OPTIX again PASS }";; *"OPTIX again SKIP"*) c SKIP optix-again "${l#RT_PROBE OPTIX again SKIP }";;
      "") ;; *) c FAIL optix-again "${l#RT_PROBE OPTIX }${x:+: ${x#RT_PROBE }}";; esac
    # A refusal goes with OptiX's own reason, the error its log callback got: on reinicio28 (25-dic) optixDenoiserCreate
    # gave 7990 because the driver directory had no nvoptix.bin, the denoiser's weights (/usr/share/nvidia on Linux).
    l=$(g "RT_PROBE ${od}_DENOISE"); ol=$(g 'OPTIX_LOG [12] DENOISER: ' 260); ol=${ol#OPTIX_LOG [12] DENOISER: }
    case "$l" in *"${od}_DENOISE PASS"*) c PASS optix-denoiser "${l#RT_PROBE ${od}_DENOISE }";; "") c FAIL optix-denoiser "sin línea ${od}_DENOISE";; *) c FAIL optix-denoiser "${l#RT_PROBE ${od}_DENOISE }${ol:+; OptiX: $ol}";; esac
    l=$(grep -c 'OPTIX_LOG.*DISKCACHE' "$O/probe.log" 2>/dev/null); [ "${l:-0}" = 0 ] && c PASS optix-cache "sin errores de la caché en disco" || c FAIL optix-cache "$(first "$O/probe.log" 'OPTIX_LOG.*DISKCACHE' 160)";;
  esac
fi
# "dylib": libcuda.dylib from a native program that only links it (native/cuda): three passes in one process, then
# three processes at once with eight passes each. Xid by the RM's own count (xnvg-xid) before and after.
case ",${2:-}," in *,dylib,*)
  xid() { ioreg -r -c XnuNvgRM -d 1 -w0 2>/dev/null | grep '"xnvg-xid"' | sed 's/.*"count"=\([0-9]*\).*/\1/' | head -1; }
  if bash "$X/native/cuda/build_cuda_dylib.sh" "$X/build" > "$O/dylib-build.txt" 2>&1; then
    d0=$(xid); export NVG_CUDA_RUNTIME="$X/build/libnvg_vulkan.dylib"
    timeout 120 "$X/build/cuda_dylib_gpu" 3 > "$O/dylib.txt" 2>&1
    l=$(first "$O/dylib.txt" 'CUDA_DYLIB_GPU'); case "$l" in *"CUDA_DYLIB_GPU PASS"*) c PASS dylib "${l#CUDA_DYLIB_GPU PASS }";; *) c FAIL dylib "${l:-sin línea CUDA_DYLIB_GPU}";; esac
    for i in 1 2 3; do timeout 180 "$X/build/cuda_dylib_gpu" 8 > "$O/dylib-multi$i.txt" 2>&1 & done; wait
    np=$(cat "$O"/dylib-multi[123].txt 2>/dev/null | grep -c 'CUDA_DYLIB_GPU PASS words 1024/1024, 8 pass')
    [ "$np" = 3 ] && c PASS dylib-procesos "3 procesos a la vez, 8 pasadas cada uno, 1024/1024" || c FAIL dylib-procesos "$np de 3 procesos: $(cat "$O"/dylib-multi[123].txt 2>/dev/null | grep -m1 -E 'REFUSED|FAIL' | cut -c1-160)"
    NVG_OPTIONAL_TRACE=1 timeout 180 "$X/build/cuda_dylib_ipc" > "$O/dylib-ipc.txt" 2>&1   # two processes: export, then open in the other
    l=$(last "$O/dylib-ipc.txt" 'CUDA_DYLIB_IPC (PASS|FAIL)')
    case "$l" in "CUDA_DYLIB_IPC PASS"*) c PASS dylib-ipc "$(first "$O/dylib-ipc.txt" 'CUDA_DYLIB_IPC importer PASS' 160)";; *) c FAIL dylib-ipc "$(first "$O/dylib-ipc.txt" 'CUDA_DYLIB_IPC .*(REFUSED|FAIL)')";; esac
    if [ -x "$X/build/cudart_dylib_gpu" ]; then   # NVIDIA's CUDA runtime (toolkit), when its file is in the driver directory
      NVG_OPTIONAL_TRACE=1 timeout 120 "$X/build/cudart_dylib_gpu" > "$O/dylib-cudart.txt" 2>&1
      l=$(first "$O/dylib-cudart.txt" 'CUDART_DYLIB_GPU' 200); case "$l" in "CUDART_DYLIB_GPU PASS"*) c PASS dylib-cudart "${l#CUDART_DYLIB_GPU PASS }";; *) c FAIL dylib-cudart "${l:-sin línea CUDART_DYLIB_GPU: $(tail -1 "$O/dylib-cudart.txt" | cut -c1-120)}";; esac
    else c SKIP dylib-cudart "libcudart.so.12 (toolkit de CUDA) no está en el directorio del driver"; fi
    if [ -x "$X/build/nvrtc_dylib_gpu" ]; then    # NVRTC: CUDA C++ compiled at run time, loaded by the driver and run
      NVG_OPTIONAL_TRACE=1 timeout 180 "$X/build/nvrtc_dylib_gpu" > "$O/dylib-nvrtc.txt" 2>&1
      l=$(first "$O/dylib-nvrtc.txt" 'NVRTC_DYLIB_GPU' 200); case "$l" in "NVRTC_DYLIB_GPU PASS"*) c PASS dylib-nvrtc "${l#NVRTC_DYLIB_GPU PASS }";; *) c FAIL dylib-nvrtc "${l:-sin línea NVRTC_DYLIB_GPU: $(tail -1 "$O/dylib-nvrtc.txt" | cut -c1-120)}";; esac
    else c SKIP dylib-nvrtc "libnvrtc.so.12 (toolkit de CUDA) no está en el directorio del driver"; fi
    if [ -x "$X/build/cublas_dylib_gpu" ]; then   # cuBLAS (libcublas + libcublasLt, built with the stack protector: guard served by the runtime)
      NVG_OPTIONAL_TRACE=1 timeout 300 "$X/build/cublas_dylib_gpu" > "$O/dylib-cublas.txt" 2>&1
      l=$(first "$O/dylib-cublas.txt" 'CUBLAS_DYLIB_GPU' 240); case "$l" in "CUBLAS_DYLIB_GPU PASS"*) c PASS dylib-cublas "${l#CUBLAS_DYLIB_GPU PASS }";; *) c FAIL dylib-cublas "${l:-sin línea CUBLAS_DYLIB_GPU: $(tail -1 "$O/dylib-cublas.txt" | cut -c1-160)}";; esac
    else c SKIP dylib-cublas "libcublas.so.12 (toolkit de CUDA) no está en el directorio del driver"; fi
    if [ -x "$X/build/cuda_libs_gpu" ]; then       # the rest of the toolkit, one library per process
      for n in curand cufft cusparse cusolver npp nvjpeg cudnn cupti; do
        NVG_OPTIONAL_TRACE=1 timeout 600 "$X/build/cuda_libs_gpu" $n > "$O/dylib-$n.txt" 2>&1
        l=$(first "$O/dylib-$n.txt" "CUDA_LIBS $n "); case "$l" in "CUDA_LIBS $n PASS"*) c PASS "dylib-$n" "en GPU, verificado por CPU";; *) c FAIL "dylib-$n" "${l:-sin línea CUDA_LIBS: $(tail -1 "$O/dylib-$n.txt" | cut -c1-160)}";; esac
      done
    else c SKIP dylib-libs "cuda_libs_gpu sin compilar (tools/cuda-toolkit.sh DIR sdk y native/cuda/build_cuda_dylib.sh)"; fi
    # The two tests of tools/pruebas/cuda-fallos.sh that provoke nothing (first passed 30-dic-2026); the ones that kill a
    # process or fault the card stay there. paridad needs the SDK's cuda.h: without it dylib-libs above already says SKIP.
    if [ -x "$X/build/cuda_dylib_paridad" ]; then
      NVG_OPTIONAL_TRACE=1 timeout 600 "$X/build/cuda_dylib_paridad" > "$O/dylib-paridad.txt" 2>&1
      l=$(first "$O/dylib-paridad.txt" 'CUDA_PARIDAD total ' 160); case "$l" in "CUDA_PARIDAD total PASS"*) c PASS dylib-paridad "${l#CUDA_PARIDAD total PASS }";; *) l=$(first "$O/dylib-paridad.txt" 'CUDA_PARIDAD [a-z0-9-]+ FAIL' 200); c FAIL dylib-paridad "${l:-sin línea CUDA_PARIDAD: $(tail -1 "$O/dylib-paridad.txt" | cut -c1-160)}";; esac
    fi
    if [ -x "$X/build/cuda_dylib_fault" ]; then
      NVG_OPTIONAL_TRACE=1 timeout 300 "$X/build/cuda_dylib_fault" paginas > "$O/dylib-paginas.txt" 2>&1
      l=$(first "$O/dylib-paginas.txt" 'CHILD PAGES ' 200); case "$(first "$O/dylib-paginas.txt" 'CUDA_FAULT paginas ' 80)" in "CUDA_FAULT paginas PASS"*) c PASS dylib-paginas "${l#CHILD PAGES PASS }";; *) c FAIL dylib-paginas "${l:-sin línea CHILD PAGES: $(tail -1 "$O/dylib-paginas.txt" | cut -c1-160)}";; esac
    fi
    if [ -x "$X/build/nvml_dylib_gpu" ]; then     # NVIDIA's NVML from a native program
      NVG_OPTIONAL_TRACE=1 timeout 120 "$X/build/nvml_dylib_gpu" > "$O/dylib-nvml.txt" 2>&1
      l=$(first "$O/dylib-nvml.txt" 'NVML_DYLIB_GPU' 240); case "$l" in "NVML_DYLIB_GPU PASS"*) c PASS dylib-nvml "${l#NVML_DYLIB_GPU PASS }";; *) c FAIL dylib-nvml "${l:-sin línea NVML_DYLIB_GPU: $(tail -1 "$O/dylib-nvml.txt" | cut -c1-160)}";; esac
    else c SKIP dylib-nvml "libnvidia-ml no está en el directorio del driver"; fi
    if [ -x "$X/build/sdk_axpy_gpu" ]; then       # a CUDA program compiled on this Mac by clang with NVIDIA's ptx compiler and fatbin library
      NVG_OPTIONAL_TRACE=1 timeout 120 "$X/build/sdk_axpy_gpu" > "$O/dylib-sdk.txt" 2>&1
      l=$(first "$O/dylib-sdk.txt" 'CUDA_SDK_GPU' 240); case "$l" in "CUDA_SDK_GPU PASS"*) c PASS dylib-sdk "${l#CUDA_SDK_GPU PASS }";; *) c FAIL dylib-sdk "${l:-sin línea CUDA_SDK_GPU: $(tail -1 "$O/dylib-sdk.txt" | cut -c1-160)}";; esac
    else c SKIP dylib-sdk "sin cadena de compilación CUDA (tools/cuda-toolkit.sh DIR sdk + clang con NVPTX)"; fi
    unset NVG_CUDA_RUNTIME; d1=$(xid); [ "${d0:-x}" = "${d1:-y}" ] && c PASS dylib-xid "xnvg-xid count $d0 antes y después" || c FAIL dylib-xid "xnvg-xid count ${d0:-?} -> ${d1:-?}"
  else c FAIL dylib "build_cuda_dylib.sh (ver dylib-build.txt)"; fi;;
esac
# kernel guard: Xid and RM asserts that this run added, apart from the known channel-creation one (kchannelIsSchedulable)
# Also apart (Isaac 18-dic, cuc20): nvidia-uvm asking RM for sysmem in big pages and falling back to the default page
# size when RM has none (uvm_rm_mem.c "alloc failed with big page size, retry with default page size"; RM's assert at
# nv_gpu_ops.c:5152). Shown as INFO with its count, never hidden.
# And apart, those of a kind that was in the log before the run (tools/cuinit/avisos.sh): on macOS 26 the desktop makes
# the RM write asserts all the time. INFO as well. An Xid or an assert of a new kind is a FAIL, with its text.
b() { grep -c 'NV_ERR_NO_MEMORY.*nv_gpu_ops.c:5152' "$1" 2>/dev/null; }
# nucleo NAME PREFIX: that check, from PREFIXkernel-before.log and PREFIXkernel-after.log; XA: what it said of a FAIL
nucleo() {
  local a=$O/$2kernel-before.log d=$O/$2kernel-after.log k k0; XA=
  k=$(grep -ic 'kchannelIsSchedulable' "$d" 2>/dev/null); k0=$(grep -ic 'kchannelIsSchedulable' "$a" 2>/dev/null); k="kchannelIsSchedulable conocidos +$(( ${k:-0} - ${k0:-0} ))"
  avisos "$a" "$d" 'NV_ERR_NO_MEMORY.*nv_gpu_ops.c:5152|kchannelIsSchedulable'
  if [ "$AV_MAS" = 0 ]; then c PASS "$1" "sin Xid/assert nuevos ($k)"; return; fi
  if [ "$AV_NUEVOS" = 0 ]; then c PASS "$1" "sin Xid ni assert de un tipo nuevo ($k)"
  else XA="Xid/assert $AV_ANTES -> $((AV_ANTES + AV_MAS))"; c FAIL "$1" "$XA: $AV_NUEVO"; fi
  [ "$AV_MAS" = "$AV_NUEVOS" ] || c INFO "$1-previos" "$((AV_MAS - AV_NUEVOS)) assert más de los que el driver ya escribía antes de la corrida ($AV_ANTES en este arranque): $AV_SABIDO"
}
nucleo kernel ""; xa=$XA
bp=$(( $(b "$O/kernel-after.log") - $(b "$O/kernel-before.log") )); [ "$bp" -gt 0 ] && c INFO uvm-bigpage "UVM pidió sysmem en páginas grandes $bp vez/veces sin haberlas y siguió con páginas normales (camino propio de nvidia-uvm)"
grep -q 'pages freed with' "$O/kernel-after.log" 2>/dev/null && c FAIL kmap "NVRM-xnu: páginas liberadas con mapeo de kernel vivo (firma cuc9)"
# Isaac 18-dic 04:30Z: with CUDA the end count is compared with the one right after cuInit (libcuda has no cuDeinit
# and keeps what cuInit opened until exit); without that line the rule is still rm_live=0.
l=$(res); ri=$(live after_cuInit); rd=$(printf '%s' "$l" | sed 's/.*rm_live=\(-\{0,1\}[0-9]*\).*/\1/')
if [ -z "$ri" ]; then case "$l" in *rm_live=0*) c PASS recursos "$l";; *) c FAIL recursos "${l:-sin línea RES}";; esac
elif [ "$rd" = "$ri" ]; then c PASS recursos "$l (igual que tras cuInit: $ri)"
else
  # A difference is told phase by phase, from the mark at the end of each one, and each part needs its own proof to
  # be the library's own state (INFO) instead of a leak (FAIL):
  #   API    the first cuMemAllocAsync makes libcuda create one 2 MiB system-memory object for its stream-ordered
  #          allocator that it keeps after the pool is trimmed to nothing and the context is released (ox15/ox16: no
  #          free of it ever asked, nothing refused). Proof: +1 exactly, and the +1 appears in the async subtest.
  #   Vulkan NVIDIA's Vulkan library keeps for the process memory that it allocates for the first VkDevice and at the
  #          first submit: on 25-dic, 2 MiB + 512 KiB + 512 KiB that it maps on the CPU and never asks to free, not in
  #          vkDestroyDevice and not in vkDestroyInstance; each mapping holds its own connection until it ends, as its
  #          file would on Linux (native/inproc/rt_probe_cuda_vk.h). Proof: the whole phase a second time (a new
  #          VkDevice, a new CUDA context, the same exchanges) ends with the count the first time left, by the probe's
  #          verdict and by the two marks. One more per use is a leak ("repetición").
  #   OptiX  its first use leaves connections that outlive its own contexts and the CUDA context (4 on reinicio28,
  #          25-dic: 83 = 49 + 30 + 4 with the context alive, 53 = 49 + 4 with it released; no memory that the phase asks
  #          the RM for stays unfreed). Proof: the second use, on a new CUDA context, has with its tracing context
  #          destroyed the count the first had there, by the probe's verdict and by the two marks. 4 more per use is
  #          a leak.
  #   final  OptiX's denoiser keeps a retain of the CUDA primary context after it is destroyed. Proof: the context is
  #          inactive before the use with the denoiser retains it and still active after its only release, and what is
  #          left is what a live context cost in the first use (its mark with the tracing context destroyed less its
  #          mark after the release).
  # A probe that uses OptiX once cannot tell the two apart, and nothing of what OptiX leaves is explained. Until 25-dic
  # the denoiser's proof covered any difference: with OptiX in the run, what the Vulkan phase leaves (3 since 18-dic,
  # with 620.70.06 and with 620.85.02) was never shown, and neither were OptiX's 4.
  ra=$(live before_api_async); rg=$(live before_api_graph)
  pa=$(grep -c "RT_PROBE ${od}_PRIMARY_CTX before_retain active=0" "$O/probe.log" 2>/dev/null); pb=$(grep -c "RT_PROBE ${od}_PRIMARY_CTX after_release active=1" "$O/probe.log" 2>/dev/null)
  rv=$(live after_cuda_vk); r2=$(live after_cuda_vk_2); va=$(g 'RT_PROBE CUDA_VK again PASS ')
  ot=$(live after_optix_trace_ctx_destroy); ot2=$(live after_optix_trace_ctx_destroy_2); oe=$(live after_optix); oa=$(g 'RT_PROBE OPTIX again PASS ')
  t=; ex=0; p=$ri
  for f in contextos:after_cuda memoria:after_cuda_mem API:after_cuda_api Vulkan:after_cuda_vk repetición:after_cuda_vk_2 OptiX:after_optix final:; do
    k=${f%%:*}; v=${f#*:}; [ -n "$v" ] && v=$(live "$v") || v=$rd
    [ -n "$v" ] || continue
    d=$((v - p)); w=; n=
    case "$k,$d" in
      API,1) [ -n "$ra" ] && [ "$rg" = $((ra + 1)) ] && grep -q 'default pool trim: get 0 trim 0' "$O/probe.log" 2>/dev/null && w="objeto del asignador por stream de libcuda, que la librería conserva";;
      Vulkan,[1-9]*) [ -n "$va" ] && [ -n "$r2" ] && [ "$r2" = "$rv" ] && w="estado que la librería de Vulkan de NVIDIA crea una vez y conserva (repetir la fase entera no añade nada)";;
      OptiX,[1-9]*) if [ -n "$oa" ] && [ -n "$ot2" ] && [ "$ot2" = "$ot" ]; then w="estado que la librería de OptiX de NVIDIA crea una vez y conserva (usarla otra vez, con un contexto de CUDA nuevo, no añade nada)"
        elif [ "$od" = OPTIX ] && [ "${pa:-0}" -ge 1 ] && [ "${pb:-0}" -ge 1 ]; then n=" (dentro va el contexto primario de CUDA, que la librería retiene tras el denoiser)"; fi;;
      final,[1-9]*) [ "${pa:-0}" -ge 1 ] && [ "${pb:-0}" -ge 1 ] && [ -n "$ot" ] && [ -n "$oe" ] && [ "$d" = $((ot - oe)) ] && { k="denoiser de OptiX"; w="la librería retiene el contexto primario de CUDA tras el denoiser"; };;
    esac
    if [ -n "$w" ]; then ex=$((ex + d)); t="$t; $k +$d: $w"
    elif [ "$d" -gt 0 ]; then t="$t; $k +$d ($p -> $v): sin explicar$n"
    elif [ "$d" -lt 0 ]; then t="$t; $k $d ($p -> $v)"; fi
    p=$v
  done
  [ $((rd - ri)) -le "$ex" ] && c INFO recursos "$l (tras cuInit: $ri$t)" || c FAIL recursos "$l (tras cuInit: $ri$t)"
fi
# libcuda has no cuDeinit: what cuInit opened stays until exit. A context leak shows as after_cuda > after_cuInit.
r0=$ri; r1=$(live after_cuda)
if [ -n "$r0" ] && [ -n "$r1" ]; then [ "$r0" = "$r1" ] && c PASS contextos-liberados "rm_live $r0 tras cuInit y $r1 tras soltar los dos contextos" || c FAIL contextos-liberados "rm_live $r0 tras cuInit, $r1 tras soltar los contextos"; fi
# "img": phase i of the probe, CUDA the way NVIDIA's Smooth Motion layer (libnvidia-present.so) uses it inside a
# Vulkan application: the 51 functions it imports from libcuda (testdata/70-cuda/present-cuda.txt), on the primary
# context ("img-...") and on a context of its own made by cuCtxCreate_v4, as the layer makes its own ("own-..."), each
# kind twice in the process: the second time must leave the RM connections the first left
# (native/inproc/rt_probe_cuda_img.h). "cig" says whether that context shares a queue of the VkDevice (CUDA in
# Graphics): where the Vulkan driver does not offer VK_NV_external_compute_queue (NVIDIA's 620.85.02 does not) it is
# SKIP, not available in that driver, and the context is made without a queue. It runs in a probe process of its own
# and last, so that nothing above depends on it, and not at all after a run that left a new Xid or assert, tripped a
# guard, ran out of time or whose probe did not reach its end. Phase i alone needs neither phase c's approval, checked
# above, nor its one run per boot.
case ",${2:-}," in *,img,*) ;; *) exit 0;; esac
GUARDA='GUARD FAIL: (WINDOWSERVER CHANGED|[a-z_0-9]+ rose )'   # tools/cuinit/rt-probe-run.sh: WindowServer and the fault counters
mal=$xa
[ "${d0:-}" = "${d1:-}" ] || mal="${mal:+$mal; }xnvg-xid ${d0:-?} -> ${d1:-?}"
[ "$rc" = 124 ] && mal="${mal:+$mal; }cuinit.sh fuera de tiempo"
[ "$rc" = 124 ] || [ -n "$(g 'RT_PROBE DONE rc=[0-9]+' 40)" ] || mal="${mal:+$mal; }el probe sin acabar (cuinit.sh salió con $rc)"
l=$(first "$O/cuinit.txt" "$GUARDA" 120); [ -n "$l" ] && mal="${mal:+$mal; }$l"
[ -z "$mal" ] || { c SKIP img "no se lanza tras una corrida que dejó: $mal"; exit 0; }
LI=720; timeout $LI "$X/tools/cuinit/cuinit.sh" "$T-img" i cudaboost,cubin > "$O/img-cuinit.txt" 2>&1; ri=$?
for f in boot.txt run.txt summary.txt kernel-before.log kernel-after.log; do cp "$X/tools/cuinit/runs/$T-img/$f" "$O/img-$f" 2>/dev/null; done
I=$O/img-probe.log; cp "$X/tools/cuinit/runs/s148-$T-img/probe.log" "$I" 2>/dev/null
[ "$ri" = 124 ] && c FAIL img-tiempo "cuinit.sh pasó de $LI s"
gi() { first "$I" "$1" "${2:-260}"; }
for p in img:CUDA_IMG own:CUDA_OWN; do
  k=${p%%:*}; t=${p#*:}
  # why a subtest has no line: the pass ended before it (its own REFUSED or FAIL, without a subtest's name), CUDA gave
  # no context of its own (then nothing could run on it: not run, not failed), or the process stopped there
  if [ ! -s "$I" ]; then y="sin registro del probe"
  else y=$(gi "RT_PROBE $t (REFUSED|FAIL) " 200); y=${y#RT_PROBE }; [ -n "$y" ] || y="último paso: $(last "$I" "cuda $k: " 120)"; fi
  nc=0; [ "$k" = own ] && [ -n "$(gi 'RT_PROBE CUDA_OWN (cig|context) ')" ] && ! grep -aq 'RES own_before_events fds=' "$I" 2>/dev/null && nc=1
  if [ "$k" = own ]; then   # its context on a queue of the VkDevice: what a driver without the extension does not have
    l=$(gi 'RT_PROBE CUDA_OWN cig ')
    case "$l" in *"CUDA_OWN cig PASS "*) c PASS cig "${l#RT_PROBE CUDA_OWN cig PASS }";;
      *"CUDA_OWN cig SKIP "*) c SKIP cig "no disponible en este driver: ${l#RT_PROBE CUDA_OWN cig SKIP }";;
      "") c FAIL cig "sin línea CUDA_OWN cig ($y)";; *) c FAIL cig "${l#RT_PROBE CUDA_OWN }";; esac
  fi
  for m in misc context events capture array image target semaphore; do
    case "$k,$m" in img,context|own,misc) continue;; esac
    l=$(gi "RT_PROBE $t $m ")
    case "$l" in *"$t $m PASS "*) c PASS "$k-$m" "${l#RT_PROBE $t $m PASS }";;
      "") [ $nc = 1 ] && c SKIP "$k-$m" "sin contexto propio" || c FAIL "$k-$m" "sin línea $t $m ($y)";;
      *) c FAIL "$k-$m" "${l#RT_PROBE $t }";; esac
  done
  # the second time in the process: a step of it that failed goes with its verdict
  l=$(gi "RT_PROBE $t again "); x=$(gi "RT_PROBE ${t}2 ([a-z]+ )?(REFUSED|FAIL) " 200)
  case "$l" in *"$t again PASS "*) c PASS "$k-again" "${l#RT_PROBE $t again PASS }";; *"$t again SKIP "*) c SKIP "$k-again" "${l#RT_PROBE $t again SKIP }";;
    "") c FAIL "$k-again" "sin línea $t again ($y)";; *) c FAIL "$k-again" "${l#RT_PROBE $t }${x:+: ${x#RT_PROBE }}";; esac
done
l=$(gi 'RT_PROBE DONE rc=[0-9]+' 40)
if [ -n "$l" ]; then c PASS img-proceso "llegó al final (${l#RT_PROBE })"
elif [ -s "$I" ]; then c FAIL img-proceso "no llegó al final (cuinit.sh salió con $ri; último paso: $(last "$I" 'cuda (img|own): ' 120))"
else c FAIL img-proceso "no llegó al final (cuinit.sh salió con $ri; sin registro del probe)"; fi
# WindowServer and the fault counters before and after, by tools/cuinit/rt-probe-run.sh; then the kernel's log, as above
l=$(first "$O/img-cuinit.txt" "$GUARDA" 160)
if [ -n "$l" ]; then c FAIL img-guardas "$l"
elif grep -aq 'WindowServer after:' "$O/img-cuinit.txt" 2>/dev/null; then c PASS img-guardas "WindowServer el mismo y contadores de fallo sin cambios"
else c FAIL img-guardas "sin resultado de las guardas (cuinit.sh salió con $ri)"; fi
if [ -s "$O/img-kernel-after.log" ]; then nucleo img-kernel img-; else c FAIL img-kernel "sin registro del kernel tras la fase"; fi
exit 0
