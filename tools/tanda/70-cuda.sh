#!/bin/bash
# tools/tanda/70-cuda.sh OUT : CUDA (libcuda 620.70.06 in-process over NVGRM + its UVM), cuc10 of the CUDA thread.
# No sudo, no windows: phase c of rt_probe offscreen (cuInit, primary context, cuMemAlloc, sm_120 cubin launched with
# AUTO and BLOCKING_SYNC, 1024 words checked by CPU), via tools/cuinit/cuinit.sh with cudaboost,cubin,curep=4.
# CUDA is not a row of tools/paridad_pct.py (the reference offers none): the row field is "-".
set -u
X=$(cd "$(dirname "$0")/../.." && pwd); O=${1:?out}; mkdir -p "$O" || exit 2
c() { echo "CHECK $1 CUDA $2 - $3"; }
timeout() { local s=$1; shift; perl -e 'alarm shift; exec @ARGV' "$s" "$@"; local r=$?; [ $r = 142 ] && r=124; return $r; }   # macOS has no coreutils timeout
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
PH=cm; LIM=600; OPT=cudaboost,cubin,curep=4  # the two `log show --last boot` passes alone take minutes late in a boot
# "api" adds phase a: the rest of the driver API (attributes, PTX JIT, linker, contexts, streams, threads, graphs, 1 GiB, errors).
case ",${2:-}," in *,api,*) PH=${PH}a; LIM=720;; esac
# "vk" adds phase v: CUDA <-> Vulkan interop (external memory and semaphores by opaque fd).
case ",${2:-}," in *,vk,*) PH=${PH}v; LIM=$((LIM + 60));; esac
case ",${2:-}," in *,optix,*) PH=${PH}o; LIM=$((LIM + 120));; esac
case ",${2:-}," in *,managed,*) OPT=$OPT,cumanaged;; esac
timeout $LIM "$X/tools/cuinit/cuinit.sh" "$T" $PH $OPT > "$O/cuinit.txt" 2>&1; rc=$?
D=$X/tools/cuinit/runs/$T; P=$X/tools/cuinit/runs/s148-$T/probe.log
cp "$D"/*.txt "$D"/*.log "$O/" 2>/dev/null; cp "$P" "$O/probe.log" 2>/dev/null
[ "$rc" = 3 ] && { c SKIP rm "XnuNvgRM no ready"; exit 0; }
[ "$rc" = 124 ] && c FAIL tiempo "cuinit.sh pasó de $LIM s"
g() { grep -E "$1" "$O/probe.log" 2>/dev/null | head -1 | cut -c1-200; }
l=$(g 'cuInit\(0\) in'); [ -n "$l" ] && c PASS cuInit "$l" || c FAIL cuInit "$(g 'CUDA_(REFUSED|FAIL)')"
l=$(g 'CUDA_(REFUSED|FAIL)'); [ -z "$l" ] && grep -q 'module+function (cubin' "$O/probe.log" 2>/dev/null && c PASS contexto "primary ctx + cuMemAlloc + cubin sm_120" || c FAIL contexto "${l:-sin module+function}"
for m in auto blocking; do
  l=$(grep -E "RT_PROBE CUDA_LATENCY [a-z_-]*$m" "$O/probe.log" 2>/dev/null | head -1 | cut -c1-200)
  case "$l" in *" PASS words 1024/1024"*) c PASS "kernel-$m" "${l#RT_PROBE CUDA_LATENCY }";; "") c FAIL "kernel-$m" "sin CUDA_LATENCY";; *) c FAIL "kernel-$m" "${l#RT_PROBE CUDA_LATENCY }";; esac
done
for m in info memset pinned managed; do
  case "$m,$OPT" in managed,*cumanaged*) ;; managed,*) continue;; esac
  l=$(grep -E "RT_PROBE CUDA_MEM $m " "$O/probe.log" 2>/dev/null | head -1 | cut -c1-200)
  case "$l" in *"CUDA_MEM $m PASS"*) c PASS "mem-$m" "${l#RT_PROBE CUDA_MEM $m PASS }";; "") c FAIL "mem-$m" "sin línea CUDA_MEM $m";; *) c FAIL "mem-$m" "${l#RT_PROBE CUDA_MEM }";; esac
done
case $PH in *a*)
  for m in attrs ptx link ctx streams threads hostreg async graph big errors ipc; do
    l=$(grep -E "RT_PROBE CUDA_API $m " "$O/probe.log" 2>/dev/null | head -1 | cut -c1-220)
    case "$l" in *"CUDA_API $m PASS"*) c PASS "api-$m" "${l#RT_PROBE CUDA_API $m PASS }";; *"CUDA_API $m SKIP"*) c SKIP "api-$m" "${l#RT_PROBE CUDA_API $m SKIP }";;
      "") c FAIL "api-$m" "sin línea CUDA_API $m (último paso: $(grep -E '^(\[[0-9]\] )?cuda api: ' "$O/probe.log" 2>/dev/null | tail -1))";; *) c FAIL "api-$m" "${l#RT_PROBE CUDA_API }";; esac
  done;;
esac
case $PH in *v*)
  for m in memory semaphore; do
    l=$(grep -E "RT_PROBE CUDA_VK $m " "$O/probe.log" 2>/dev/null | head -1 | cut -c1-220)
    case "$l" in *"CUDA_VK $m PASS"*) c PASS "vk-$m" "${l#RT_PROBE CUDA_VK $m PASS }";;
      "") c FAIL "vk-$m" "sin línea CUDA_VK $m ($(grep -E 'RT_PROBE CUDA_VK' "$O/probe.log" 2>/dev/null | tail -1 | cut -c1-160))";; *) c FAIL "vk-$m" "${l#RT_PROBE CUDA_VK }";; esac
  done;;
esac
if case $PH in *o*) true;; *) false;; esac; then
  l=$(g 'RT_PROBE OPTIX_(TRACE|REFUSED|FAIL|SKIP)')
  case "$l" in *"OPTIX_TRACE PASS"*) c PASS optix "${l#RT_PROBE OPTIX_TRACE }";; *OPTIX_SKIP*) c SKIP optix "${l#RT_PROBE }";; "") c FAIL optix "sin línea OPTIX";; *) c FAIL optix "${l#RT_PROBE }";; esac
  l=$(g 'RT_PROBE OPTIX_DENOISE'); case "$l" in *"OPTIX_DENOISE PASS"*) c PASS optix-denoiser "${l#RT_PROBE OPTIX_DENOISE }";; "") c FAIL optix-denoiser "sin línea OPTIX_DENOISE";; *) c FAIL optix-denoiser "${l#RT_PROBE OPTIX_DENOISE }";; esac
  l=$(grep -c 'OPTIX_LOG.*DISKCACHE' "$O/probe.log" 2>/dev/null); [ "${l:-0}" = 0 ] && c PASS optix-cache "sin errores de la caché en disco" || c FAIL optix-cache "$(grep -m1 'OPTIX_LOG.*DISKCACHE' "$O/probe.log" | cut -c1-160)"
fi
# "dylib": libcuda.dylib from a native program that only links it (native/cuda): three passes in one process, then
# three processes at once with eight passes each. Xid by the RM's own count (xnvg-xid) before and after.
case ",${2:-}," in *,dylib,*)
  xid() { ioreg -r -c XnuNvgRM -d 1 -w0 2>/dev/null | grep '"xnvg-xid"' | sed 's/.*"count"=\([0-9]*\).*/\1/' | head -1; }
  if bash "$X/native/cuda/build_cuda_dylib.sh" "$X/build" > "$O/dylib-build.txt" 2>&1; then
    d0=$(xid); export NVG_CUDA_RUNTIME="$X/build/libnvg_vulkan.dylib"
    timeout 120 "$X/build/cuda_dylib_gpu" 3 > "$O/dylib.txt" 2>&1
    l=$(grep -m1 'CUDA_DYLIB_GPU' "$O/dylib.txt" | cut -c1-200); case "$l" in *"CUDA_DYLIB_GPU PASS"*) c PASS dylib "${l#CUDA_DYLIB_GPU PASS }";; *) c FAIL dylib "${l:-sin línea CUDA_DYLIB_GPU}";; esac
    for i in 1 2 3; do timeout 180 "$X/build/cuda_dylib_gpu" 8 > "$O/dylib-multi$i.txt" 2>&1 & done; wait
    np=$(cat "$O"/dylib-multi[123].txt 2>/dev/null | grep -c 'CUDA_DYLIB_GPU PASS words 1024/1024, 8 pass')
    [ "$np" = 3 ] && c PASS dylib-procesos "3 procesos a la vez, 8 pasadas cada uno, 1024/1024" || c FAIL dylib-procesos "$np de 3 procesos: $(cat "$O"/dylib-multi[123].txt 2>/dev/null | grep -m1 -E 'REFUSED|FAIL' | cut -c1-160)"
    NVG_OPTIONAL_TRACE=1 timeout 180 "$X/build/cuda_dylib_ipc" > "$O/dylib-ipc.txt" 2>&1   # two processes: export, then open in the other
    l=$(grep -E '^CUDA_DYLIB_IPC (PASS|FAIL)' "$O/dylib-ipc.txt" | tail -1 | cut -c1-200)
    case "$l" in "CUDA_DYLIB_IPC PASS"*) c PASS dylib-ipc "$(grep -m1 'importer PASS' "$O/dylib-ipc.txt" | cut -c1-160)";; *) c FAIL dylib-ipc "$(grep -m1 -E 'CUDA_DYLIB_IPC .*(REFUSED|FAIL)' "$O/dylib-ipc.txt" | cut -c1-200)";; esac
    if [ -x "$X/build/cudart_dylib_gpu" ]; then   # NVIDIA's CUDA runtime (toolkit), when its file is in the driver directory
      NVG_OPTIONAL_TRACE=1 timeout 120 "$X/build/cudart_dylib_gpu" > "$O/dylib-cudart.txt" 2>&1
      l=$(grep -m1 '^CUDART_DYLIB_GPU' "$O/dylib-cudart.txt" | cut -c1-200); case "$l" in "CUDART_DYLIB_GPU PASS"*) c PASS dylib-cudart "${l#CUDART_DYLIB_GPU PASS }";; *) c FAIL dylib-cudart "${l:-sin línea CUDART_DYLIB_GPU: $(tail -1 "$O/dylib-cudart.txt" | cut -c1-120)}";; esac
    else c SKIP dylib-cudart "libcudart.so.12 (toolkit de CUDA) no está en el directorio del driver"; fi
    if [ -x "$X/build/nvrtc_dylib_gpu" ]; then    # NVRTC: CUDA C++ compiled at run time, loaded by the driver and run
      NVG_OPTIONAL_TRACE=1 timeout 180 "$X/build/nvrtc_dylib_gpu" > "$O/dylib-nvrtc.txt" 2>&1
      l=$(grep -m1 '^NVRTC_DYLIB_GPU' "$O/dylib-nvrtc.txt" | cut -c1-200); case "$l" in "NVRTC_DYLIB_GPU PASS"*) c PASS dylib-nvrtc "${l#NVRTC_DYLIB_GPU PASS }";; *) c FAIL dylib-nvrtc "${l:-sin línea NVRTC_DYLIB_GPU: $(tail -1 "$O/dylib-nvrtc.txt" | cut -c1-120)}";; esac
    else c SKIP dylib-nvrtc "libnvrtc.so.12 (toolkit de CUDA) no está en el directorio del driver"; fi
    if [ -x "$X/build/cublas_dylib_gpu" ]; then   # cuBLAS (libcublas + libcublasLt, built with the stack protector: guard served by the runtime)
      NVG_OPTIONAL_TRACE=1 timeout 300 "$X/build/cublas_dylib_gpu" > "$O/dylib-cublas.txt" 2>&1
      l=$(grep -m1 '^CUBLAS_DYLIB_GPU' "$O/dylib-cublas.txt" | cut -c1-240); case "$l" in "CUBLAS_DYLIB_GPU PASS"*) c PASS dylib-cublas "${l#CUBLAS_DYLIB_GPU PASS }";; *) c FAIL dylib-cublas "${l:-sin línea CUBLAS_DYLIB_GPU: $(tail -1 "$O/dylib-cublas.txt" | cut -c1-160)}";; esac
    else c SKIP dylib-cublas "libcublas.so.12 (toolkit de CUDA) no está en el directorio del driver"; fi
    if [ -x "$X/build/cuda_libs_gpu" ]; then       # the rest of the toolkit, one library per process
      for n in curand cufft cusparse cusolver npp nvjpeg cudnn cupti; do
        NVG_OPTIONAL_TRACE=1 timeout 600 "$X/build/cuda_libs_gpu" $n > "$O/dylib-$n.txt" 2>&1
        l=$(grep -m1 "^CUDA_LIBS $n " "$O/dylib-$n.txt" | cut -c1-200); case "$l" in "CUDA_LIBS $n PASS"*) c PASS "dylib-$n" "en GPU, verificado por CPU";; *) c FAIL "dylib-$n" "${l:-sin línea CUDA_LIBS: $(tail -1 "$O/dylib-$n.txt" | cut -c1-160)}";; esac
      done
    else c SKIP dylib-libs "cuda_libs_gpu sin compilar (tools/cuda-toolkit.sh DIR sdk y native/cuda/build_cuda_dylib.sh)"; fi
    if [ -x "$X/build/nvml_dylib_gpu" ]; then     # NVIDIA's NVML from a native program
      NVG_OPTIONAL_TRACE=1 timeout 120 "$X/build/nvml_dylib_gpu" > "$O/dylib-nvml.txt" 2>&1
      l=$(grep -m1 '^NVML_DYLIB_GPU' "$O/dylib-nvml.txt" | cut -c1-240); case "$l" in "NVML_DYLIB_GPU PASS"*) c PASS dylib-nvml "${l#NVML_DYLIB_GPU PASS }";; *) c FAIL dylib-nvml "${l:-sin línea NVML_DYLIB_GPU: $(tail -1 "$O/dylib-nvml.txt" | cut -c1-160)}";; esac
    else c SKIP dylib-nvml "libnvidia-ml no está en el directorio del driver"; fi
    if [ -x "$X/build/sdk_axpy_gpu" ]; then       # a CUDA program compiled on this Mac by clang with NVIDIA's ptx compiler and fatbin library
      NVG_OPTIONAL_TRACE=1 timeout 120 "$X/build/sdk_axpy_gpu" > "$O/dylib-sdk.txt" 2>&1
      l=$(grep -m1 '^CUDA_SDK_GPU' "$O/dylib-sdk.txt" | cut -c1-240); case "$l" in "CUDA_SDK_GPU PASS"*) c PASS dylib-sdk "${l#CUDA_SDK_GPU PASS }";; *) c FAIL dylib-sdk "${l:-sin línea CUDA_SDK_GPU: $(tail -1 "$O/dylib-sdk.txt" | cut -c1-160)}";; esac
    else c SKIP dylib-sdk "sin cadena de compilación CUDA (tools/cuda-toolkit.sh DIR sdk + clang con NVPTX)"; fi
    unset NVG_CUDA_RUNTIME; d1=$(xid); [ "${d0:-x}" = "${d1:-y}" ] && c PASS dylib-xid "xnvg-xid count $d0 antes y después" || c FAIL dylib-xid "xnvg-xid count ${d0:-?} -> ${d1:-?}"
  else c FAIL dylib "build_cuda_dylib.sh (ver dylib-build.txt)"; fi;;
esac
# kernel guard: Xid and RM asserts that this run added, apart from the known channel-creation one (kchannelIsSchedulable)
# Also apart (Isaac 18-dic, cuc20): nvidia-uvm asking RM for sysmem in big pages and falling back to the default page
# size when RM has none (uvm_rm_mem.c "alloc failed with big page size, retry with default page size"; RM's assert at
# nv_gpu_ops.c:5152). Shown as INFO with its count, never hidden.
n() { grep -iE 'Xid|assert' "$1" 2>/dev/null | grep -v 'log run noninteractively' | grep -v 'NV_ERR_NO_MEMORY.*nv_gpu_ops.c:5152' | grep -vc 'kchannelIsSchedulable' ; }
b() { grep -c 'NV_ERR_NO_MEMORY.*nv_gpu_ops.c:5152' "$1" 2>/dev/null; }
x0=$(n "$O/kernel-before.log"); x1=$(n "$O/kernel-after.log")
k=$(grep -ic 'kchannelIsSchedulable' "$O/kernel-after.log" 2>/dev/null); k0=$(grep -ic 'kchannelIsSchedulable' "$O/kernel-before.log" 2>/dev/null)
[ "$x0" = "$x1" ] && c PASS kernel "sin Xid/assert nuevos (kchannelIsSchedulable conocidos +$(( ${k:-0} - ${k0:-0} )))" || c FAIL kernel "Xid/assert $x0 -> $x1"
bp=$(( $(b "$O/kernel-after.log") - $(b "$O/kernel-before.log") )); [ "$bp" -gt 0 ] && c INFO uvm-bigpage "UVM pidió sysmem en páginas grandes $bp vez/veces sin haberlas y siguió con páginas normales (camino propio de nvidia-uvm)"
grep -q 'pages freed with' "$O/kernel-after.log" 2>/dev/null && c FAIL kmap "NVRM-xnu: páginas liberadas con mapeo de kernel vivo (firma cuc9)"
l=$(grep -E '^(\[[0-9]\] )?RES ' "$O/probe.log" 2>/dev/null | tail -1 | cut -c1-200)
# Isaac 18-dic 04:30Z: with CUDA the end count is compared with the one right after cuInit (libcuda has no cuDeinit
# and keeps what cuInit opened until exit); without that line the rule is still rm_live=0.
ri=$(grep -E '^(\[[0-9]\] )?RES after_cuInit ' "$O/probe.log" 2>/dev/null | tail -1 | sed 's/.*rm_live=\([0-9-]*\).*/\1/')
rd=$(printf '%s' "$l" | sed 's/.*rm_live=\([0-9-]*\).*/\1/')
# The OptiX denoiser keeps a retain of the CUDA primary context after it is destroyed: the probe proves it (the context
# is inactive before the probe retains it and still active after its only release). That is the library's own state,
# not a leak, so it is shown as INFO; without that proof a difference is a FAIL.
pa=$(grep -c 'RT_PROBE OPTIX_PRIMARY_CTX before_retain active=0' "$O/probe.log" 2>/dev/null); pb=$(grep -c 'RT_PROBE OPTIX_PRIMARY_CTX after_release active=1' "$O/probe.log" 2>/dev/null)
# Phase a: the first cuMemAllocAsync makes libcuda create one 2 MiB system-memory object for its stream-ordered
# allocator that it keeps after the pool is trimmed to nothing and the context is released (ox15/ox16: no free of it
# ever asked, nothing refused). Shown as INFO only with that proof: +1 exactly, and the +1 appears in the async subtest.
ra=$(grep -E '^(\[[0-9]\] )?RES before_api_async ' "$O/probe.log" 2>/dev/null | tail -1 | sed 's/.*rm_live=\([0-9-]*\).*/\1/'); rg=$(grep -E '^(\[[0-9]\] )?RES before_api_graph ' "$O/probe.log" 2>/dev/null | tail -1 | sed 's/.*rm_live=\([0-9-]*\).*/\1/')
if [ -n "$ri" ] && [ -n "$ra" ] && [ -n "$rg" ] && [ "$rd" = $((ri + 1)) ] && [ "$rg" = $((ra + 1)) ] && grep -q 'default pool trim: get 0 trim 0' "$O/probe.log" 2>/dev/null; then
  c INFO recursos "$l (tras cuInit: $ri; +1 es el objeto del asignador por stream de libcuda, que la librería conserva)"
elif [ -n "$ri" ] && [ "$rd" != "$ri" ] && [ "${pa:-0}" -ge 1 ] && [ "${pb:-0}" -ge 1 ]; then c INFO recursos "$l (tras cuInit: $ri; la librería retiene el contexto primario de CUDA tras el denoiser)"
elif [ -n "$ri" ]; then [ "$rd" = "$ri" ] && c PASS recursos "$l (igual que tras cuInit: $ri)" || c FAIL recursos "${l:-sin línea RES} (tras cuInit: $ri)"
else case "$l" in *rm_live=0*) c PASS recursos "$l";; *) c FAIL recursos "${l:-sin línea RES}";; esac; fi
# libcuda has no cuDeinit: what cuInit opened stays until exit. A context leak shows as after_cuda > after_cuInit.
r0=$(grep -E '^(\[[0-9]\] )?RES after_cuInit ' "$O/probe.log" 2>/dev/null | tail -1 | sed 's/.*rm_live=\([0-9-]*\).*/\1/')
r1=$(grep -E '^(\[[0-9]\] )?RES after_cuda ' "$O/probe.log" 2>/dev/null | tail -1 | sed 's/.*rm_live=\([0-9-]*\).*/\1/')
if [ -n "$r0" ] && [ -n "$r1" ]; then [ "$r0" = "$r1" ] && c PASS contextos-liberados "rm_live $r0 tras cuInit y $r1 tras soltar los dos contextos" || c FAIL contextos-liberados "rm_live $r0 tras cuInit, $r1 tras soltar los contextos"; fi
exit 0
