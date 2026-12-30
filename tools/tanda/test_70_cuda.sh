#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-only
# Host test of tools/tanda/70-cuda.sh: the script itself, in a made-up checkout whose probe and CUDA test programs are
# stand-ins that print what the real ones printed on the RTX 5050. No GPU and no CUDA process. In the copy under test
# only the folder where Isaac's approval is looked for is another one.
# testdata/70-cuda: NAME.probe.log (the lines of probe.log that the script reads), NAME.programas.txt ("program[.arg]|line"
# for each test program) and NAME.checks.txt (the CHECK lines the script must print for them).
#   25dic  the run of 25-dic-2026 (620.85.02), lines as they came out. That day the script printed four lines that are
#          others here: cuDNN FAIL (its PASS sits in the middle of a trace line), optix-denoiser FAIL and optix-cache
#          PASS (OptiX had not been built), and a "recursos" FAIL that did not say which phase had left what.
#   21dic  the run of 21-dic-2026 (620.85.02, with OptiX), rebuilt from its CHECK lines and its RES values (the two
#          module+function times are not that run's). That day "recursos" was INFO: what OptiX's denoiser explains hid
#          what the Vulkan phase leaves.
#   25dic-r28  the whole run of 25-dic-2026 on reinicio28 (620.85.02, with OptiX and the Vulkan phase's second time),
#          lines as they came out, with the one line of OptiX's log that the script reads now. That day the denoiser's
#          FAIL did not say why: the checkout's driver directory had no nvoptix.bin, and OptiX's reason goes with it here.
# The first two had no second time of the Vulkan phase (probes from 25-dic-2026 on): its lines are added to them here.
# None of the three used OptiX twice (probes from 25-dic-2026 on). optix-dos.txt is what such a probe prints for its
# OptiX phase: the lines of the "same" scenario of native/tests/test_rt_probe_optix.sh, printed by the phase's own code
# over stand-ins that count what reinicio28 counted. (On the card, on reinicio32: the same count both times, 83.)
# img-dos.txt is the whole output of a probe that runs phase i alone (what NVIDIA's Smooth Motion layer uses of CUDA),
# from the "same" scenario of native/tests/test_rt_probe_cuda_img.sh, and img-dos.checks.txt the CHECK lines the script
# must print for it; img-solo.txt and img-solo.checks.txt, the same for its "nocig" scenario, a driver without queues
# to share. img-r32.txt is that phase as it ran on the card (RTX 5050, NVIDIA's 620.85.02, reinicio32): the lines of
# its probe's log that the phase prints (results, steps and marks), as they came out; img-r32.checks.txt, what the
# script must print for them.
set -u
X=$(cd "$(dirname "$0")" && pwd); F=$X/testdata/70-cuda; T=$(mktemp -d); trap 'rm -rf "$T"' EXIT
die() { echo "TANDA_70_CUDA FAIL: $*"; exit 1; }
U=11111111-2222-3333-4444-555555555555
mkdir -p "$T/x/tools/tanda" "$T/x/tools/cuinit" "$T/x/native/cuda" "$T/x/build" "$T/bin" "$T/shared" "$T/c"
sed "s#/Users/Shared/xnu-nvg#$T/shared#g" "$X/70-cuda.sh" > "$T/x/tools/tanda/70-cuda.sh"; chmod +x "$T/x/tools/tanda/70-cuda.sh"
cp "$X/../cuinit/avisos.sh" "$T/x/tools/cuinit/" || die "tools/cuinit/avisos.sh is missing"
grep -q "$T/shared/cuda-gpu-ok" "$T/x/tools/tanda/70-cuda.sh" || die "the approval file is not where this test expects it"
cat > "$T/bin/ioreg" <<'EOF'
#!/bin/bash
echo '    | "xnvg-uvm" = "ready"'
echo "    | \"xnvg-xid\" = {\"count\"=$(cat "$T70/c/xid"),\"last\"=0}"
EOF
cat > "$T/bin/kextstat" <<'EOF'
#!/bin/bash
echo "  142    0 0xffffff7f9a000000 0x2f7000   0x2f7000   com.theformidable.xnu-nvg.NVGRM (620.85.02) $(cat "$T70/c/uuid") <8 6 5 3 1>"
EOF
cat > "$T/bin/git" <<'EOF'
#!/bin/bash
echo 0123456789abcdef0123456789abcdef01234567
EOF
# cuinit.sh's stand-in. K: the batch's own run ("tanda") or the run of phase i alone ("img"). Each has its probe log,
# and a test may give it lines that the kernel log had before the run (antes-K) and lines that it gained (kernel-K), what
# cuinit.sh itself printed (salida-K: by default no guard tripped) and its exit status (rc-K)
cat > "$T/x/tools/cuinit/cuinit.sh" <<'EOF'
#!/bin/bash
X=$(cd "$(dirname "$0")/../.." && pwd); D=$X/tools/cuinit/runs/$1
shift; echo "cuinit.sh $*" >> "$T70/c/llamadas"
K=tanda; L=$T70/c/probe.log; [ "$1" = i ] && { K=img; L=$T70/c/probe-img.log; }
mkdir -p "$D" "$X/tools/cuinit/runs/s148-${D##*/}"
rm -f "$X/tools/cuinit/runs/s148-${D##*/}/probe.log"   # the tag has the second in it: not the log of the case before
[ -f "$L" ] && cp "$L" "$X/tools/cuinit/runs/s148-${D##*/}/probe.log"
echo "kernel line" > "$D/kernel-before.log"; cat "$T70/c/antes-$K" >> "$D/kernel-before.log" 2>/dev/null
cp "$D/kernel-before.log" "$D/kernel-after.log"; echo "rc 0" > "$D/summary.txt"
cat "$T70/c/kernel-$K" >> "$D/kernel-after.log" 2>/dev/null
cat "$T70/c/salida-$K" 2>/dev/null || printf 'rc=0\nWindowServer before: 150 Fri Dec 25 17:03:30 2026\nWindowServer after:  150 Fri Dec 25 17:03:30 2026\n'
exit "$(cat "$T70/c/rc-$K" 2>/dev/null || echo 0)"
EOF
cat > "$T/programa" <<'EOF'
#!/bin/bash
k=$(basename "$0")${1:+.$1}; echo "$k" >> "$T70/c/llamadas"
grep "^$k|" "$T70/c/programas.txt" | cut -d'|' -f2-
[ -f "$T70/c/xid-sube" ] && echo 7 > "$T70/c/xid"   # the RM counts an Xid while the native programs run
exit 0
EOF
printf '#!/bin/bash\necho build_inproc.sh >> "$T70/c/llamadas"\n' > "$T/x/native/build_inproc.sh"
printf '#!/bin/bash\nexit 0\n' > "$T/x/native/cuda/build_cuda_dylib.sh"
printf '#!/bin/bash\nexit 0\n' > "$T/x/build/test_rt_probe"
chmod +x "$T"/bin/* "$T/x/tools/cuinit/cuinit.sh" "$T/programa" "$T/x/native/build_inproc.sh" "$T/x/native/cuda/build_cuda_dylib.sh" "$T/x/build/test_rt_probe"
echo 0123456789abcdef0123456789abcdef01234567 > "$T/x/build/.inproc-commit"
# caso NAME XID: the made-up checkout as that run left it; the approval is the loaded NVGRM's
caso() {
  cp "$F/$1.probe.log" "$T/c/probe.log"; cp "$F/$1.programas.txt" "$T/c/programas.txt"; echo "$2" > "$T/c/xid"
  echo $U > "$T/c/uuid"; echo $U > "$T/shared/cuda-gpu-ok"; : > "$T/c/llamadas"
  rm -f "$T/c/probe-img.log" "$T/c"/kernel-* "$T/c"/antes-* "$T/c"/salida-* "$T/c"/rc-* "$T/c/xid-sube"
  for p in cuda_dylib_gpu cuda_dylib_ipc cudart_dylib_gpu nvrtc_dylib_gpu cublas_dylib_gpu cuda_libs_gpu nvml_dylib_gpu sdk_axpy_gpu cuda_dylib_paridad cuda_dylib_fault; do
    rm -f "$T/x/build/$p"; grep -q "^${p}[.|]" "$T/c/programas.txt" && cp "$T/programa" "$T/x/build/$p"
  done
}
N=0
# launched as tools/tanda/run.sh launches it: by its own first line, which on the Mac is the system's bash 3.2
PARTES=api,dylib,vk,optix,managed
run() { N=$((N + 1)); ( cd "$T" && PATH="$T/bin:$PATH" T70="$T" "$T/x/tools/tanda/70-cuda.sh" "$T/o$N" "$PARTES" ) > "$T/out" 2> "$T/err"; }
igual() { diff -u "$1" "$T/out" > "$T/diff" || { cat "$T/diff"; die "$2"; }; }   # the whole output, line by line
linea() { grep -qxF -- "$1" "$T/out" || { echo "want: $1"; echo "got:  $(grep -E "^CHECK [A-Z]+ CUDA $(echo "$1" | cut -d' ' -f4) " "$T/out")"; die "$2"; }; }
ed() { sed -E "$1" "$T/c/$2" > "$T/c/tmp" && mv "$T/c/tmp" "$T/c/$2"; }
MEDIA='NVG_IO op=xstat rc=0 guest_errno=0 detail=0x1 text="/Users/u/.nv/ComputeCache/26/a9bc'   # a trace line cut short

# the two real runs
caso 25dic 1; run; igual "$F/25dic.checks.txt" "the run of 25-dic"
grep -qx 'cuinit.sh cmavo cudaboost,cubin,curep=4,cumanaged' "$T/c/llamadas" || die "phases and options given to cuinit.sh: $(grep cuinit "$T/c/llamadas")"
! grep -q build_inproc "$T/c/llamadas" || die "a build with this HEAD's stamp must not be rebuilt"
[ ! -s "$T/err" ] || die "the script wrote to stderr: $(head -3 "$T/err")"
caso 21dic 0; run; igual "$F/21dic.checks.txt" "the run of 21-dic"
caso 25dic-r28 0; run; igual "$F/25dic-r28.checks.txt" "the run of 25-dic on reinicio28"

# a result is read wherever it sits in its line: every result of every program after a trace line cut short
caso 25dic 1; ed "s#\\|(CUDA|CUDART|NVRTC|CUBLAS|NVML)_#|$MEDIA\\1_#" programas.txt
grep -c "a9bcCUDA_LIBS curand PASS" "$T/c/programas.txt" | grep -qx 1 || die "the test did not cut the lines"
run; igual "$F/25dic.checks.txt" "results in the middle of a trace line"
# and the same for every line of the probe that the script reads
caso 21dic 0; ed "s#^(RES |RT_PROBE |cuInit|cuda-auto |cuda api: default)#$MEDIA\\1#" probe.log
run; igual "$F/21dic.checks.txt" "probe lines in the middle of a trace line"

# a failure stays a failure, with its own words
caso 25dic 1; ed 's#CUDA_LIBS cudnn PASS#CUDA_LIBS cudnn FAIL cudnnConvolutionForward = 3#' programas.txt; run
linea 'CHECK FAIL CUDA dylib-cudnn - CUDA_LIBS cudnn FAIL cudnnConvolutionForward = 3' "a FAIL in the middle of a trace line"
caso 25dic 1; ed 's#CUDA_LIBS cudnn PASS##' programas.txt; run
linea 'CHECK FAIL CUDA dylib-cudnn - sin línea CUDA_LIBS: NVG_LOCK_HOLD lock=vfd fn=nvg_vfd_generic_alloc holds_over_1ms=1 total_us=2491 max_us=2491' "a library that printed no result"
caso 25dic 1; ed 's#(RT_PROBE CUDA_VK memory) PASS.*#\1 REFUSED cuImportExternalMemory = 999 (CUDA_ERROR_UNKNOWN)#' probe.log; run
linea 'CHECK FAIL CUDA vk-memory - memory REFUSED cuImportExternalMemory = 999 (CUDA_ERROR_UNKNOWN)' "a refused step of the probe"
caso 25dic 1; ed 's#(\|CUDA_DYLIB_IPC) PASS .*#\1 FAIL importer status 1#; s#(CUDA_DYLIB_IPC importer) PASS.*#\1 REFUSED cuIpcOpenMemHandle = 1#' programas.txt; run
linea 'CHECK FAIL CUDA dylib-ipc - CUDA_DYLIB_IPC importer REFUSED cuIpcOpenMemHandle = 1' "an import refused in the other process"

# The two programs of tools/pruebas/cuda-fallos.sh that provoke nothing: run when built, and a failure keeps its words
fallos() { caso 25dic 1; printf '%s\n' "cuda_dylib_paridad|$1" "cuda_dylib_paridad|$2" "cuda_dylib_fault.paginas|$3" "cuda_dylib_fault.paginas|$4" >> "$T/c/programas.txt"
  cp "$T/programa" "$T/x/build/cuda_dylib_paridad"; cp "$T/programa" "$T/x/build/cuda_dylib_fault"; run; }
fallos 'CUDA_PARIDAD vmm PASS two mappings 12289/12289' 'CUDA_PARIDAD total PASS 11 sections, 0 failed, 0 not offered by the driver' '  CHILD PAGES PASS 16384 pages, 3 rounds, wrong words 0, slowest kernel 0.07 s' 'CUDA_FAULT paginas PASS (status 0)'
linea 'CHECK PASS CUDA dylib-paridad - 11 sections, 0 failed, 0 not offered by the driver' "the API areas"
linea 'CHECK PASS CUDA dylib-paginas - 16384 pages, 3 rounds, wrong words 0, slowest kernel 0.07 s' "the page storm"
fallos 'CUDA_PARIDAD vmm FAIL cuMemMap = 1 (CUDA_ERROR_INVALID_VALUE)' 'CUDA_PARIDAD total FAIL 11 sections, 1 failed, 0 not offered by the driver' '  CHILD PAGES FAIL 16384 pages, 3 rounds, wrong words 1, slowest kernel 0.07 s' 'CUDA_FAULT paginas FAIL (status 1)'
linea 'CHECK FAIL CUDA dylib-paridad - CUDA_PARIDAD vmm FAIL cuMemMap = 1 (CUDA_ERROR_INVALID_VALUE)' "a section that failed"
linea 'CHECK FAIL CUDA dylib-paginas - CHILD PAGES FAIL 16384 pages, 3 rounds, wrong words 1, slowest kernel 0.07 s' "a wrong word"

# Managed memory whose words are right but came late. On macOS 26.7.5 (28-dic-2026) the first write to a new page of it
# waited 0.4 s while macOS looked for 2 MiB in a row, and the batch said PASS.
caso 25dic-r28 0; ed 's#(CUDA_MEM managed PASS words 1024/1024) in .*#\1 in 442.4 ms#' probe.log; run
linea 'CHECK FAIL CUDA mem-managed - words 1024/1024 in 442.4 ms: más de 100 ms para una página' "managed memory that took long"

# OptiX's denoiser refused: OptiX's own reason, from its log callback, goes with the probe's line. On reinicio28 the
# checkout that ran the batch had no nvoptix.bin (the denoiser's weights) in its driver directory.
PESOS='Unable to load denoiser weights: Could not open optix denoiser weights file /usr/share/nvidia/nvoptix.bin'
NODEN='CHECK FAIL CUDA optix-denoiser - REFUSED optixDenoiserCreate = 7990 (OPTIX_ERROR_INTERNAL_ERROR)'
caso 25dic-r28 0; run; linea "$NODEN; OptiX: $PESOS" "the denoiser's refusal with OptiX's reason"
caso 25dic-r28 0; ed "s#^(OPTIX_LOG )#$MEDIA\\1#" probe.log; run; linea "$NODEN; OptiX: $PESOS" "OptiX's reason in the middle of a trace line"
caso 25dic-r28 0; ed '/^OPTIX_LOG /d' probe.log; run; linea "$NODEN" "a refusal that OptiX gave no reason for"
caso 25dic-r28 0; ed 's#^OPTIX_LOG 2 DENOISER: .*#OPTIX_LOG 3 DENOISER: a warning is not the reason#' probe.log; run; linea "$NODEN" "a warning is not taken for the reason"
caso 21dic 0; echo "OPTIX_LOG 2 DENOISER: $PESOS" >> "$T/c/probe.log"; run
linea 'CHECK PASS CUDA optix-denoiser - PASS mean 0.4988 variance 0.013300 -> 0.000065 (state 11721056, scratch 11721056 bytes) in 29.9 ms' "a denoiser that passed says nothing else"

# "recursos": what each phase leaves, each with its own proof
r() { ed "s#^(RES $1 .*rm_live=)[0-9]+#\\1$2#" probe.log; }
D25='RES done fds=23 sockets=5 rm_live=46 threads=3 rss_mb=483.3'; ASYNC='API +1: objeto del asignador por stream de libcuda, que la librería conserva'
caso 25dic 1; r after_cuda_vk 46; r 'done' 46; run
linea "CHECK INFO CUDA recursos - $D25 (tras cuInit: 45; $ASYNC)" "only what the stream-ordered allocator keeps"
caso 25dic 1; r after_cuda_vk 46; r 'done' 46; ed '/default pool trim/d' probe.log; run
linea "CHECK FAIL CUDA recursos - $D25 (tras cuInit: 45; API +1 (45 -> 46): sin explicar)" "+1 without the proof of the allocator"
caso 25dic 1; r after_cuda_api 47; r after_cuda_vk 47; r 'done' 47; run
linea "CHECK FAIL CUDA recursos - ${D25/=46/=47} (tras cuInit: 45; API +2 (45 -> 47): sin explicar)" "the allocator explains one object, not two"
caso 25dic 1; r after_cuda_api 45; r after_cuda_vk 45; r 'done' 45; run
linea "CHECK PASS CUDA recursos - ${D25/=46/=45} (igual que tras cuInit: 45)" "nothing left"
caso 25dic 1; r after_cuda_vk 46; r 'done' 50; run
linea "CHECK FAIL CUDA recursos - ${D25/=46/=50} (tras cuInit: 45; $ASYNC; final +4 (46 -> 50): sin explicar)" "left after the last phase"
# A probe that uses OptiX once (until 25-dic-2026) cannot tell what OptiX leaves from the CUDA context that its denoiser
# retains: the retained context explains none of it (until then it explained all of it, and hid 4 connections)
D21='RES done fds=40 sockets=16 rm_live=80 threads=6 rss_mb=736.0'; RETIENE='la librería retiene el contexto primario de CUDA tras el denoiser'
NOTA='dentro va el contexto primario de CUDA, que la librería retiene tras el denoiser'
caso 21dic 0; r after_cuda_vk 46; r 'after_optix[a-z_]*' 80; r 'done' 80; run
linea "CHECK FAIL CUDA recursos - $D21 (tras cuInit: 45; $ASYNC; OptiX +34 (46 -> 80): sin explicar ($NOTA))" "one use of OptiX: the retained context is in it, and it is not all of it"
caso 21dic 0; r after_cuda_vk 46; r 'after_optix[a-z_]*' 80; r 'done' 80; ed '/OPTIX_PRIMARY_CTX after_release/d' probe.log; run
linea "CHECK FAIL CUDA recursos - $D21 (tras cuInit: 45; $ASYNC; OptiX +34 (46 -> 80): sin explicar)" "one use of OptiX without the proof of the retained context"
caso 25dic 1; r after_cuda 46; r after_cuda_mem 46; r after_cuda_api 47; run
linea "CHECK FAIL CUDA recursos - ${D25/=46/=49} (tras cuInit: 45; contextos +1 (45 -> 46): sin explicar; $ASYNC; Vulkan +2 (47 -> 49): sin explicar)" "a context that was not released"
linea 'CHECK FAIL CUDA contextos-liberados - rm_live 45 tras cuInit, 46 tras soltar los contextos' "the context check itself"
caso 25dic 1; ed '/^RES /d' probe.log; echo 'RES done fds=9 sockets=0 rm_live=0 threads=1 rss_mb=80.0' >> "$T/c/probe.log"; run
linea 'CHECK PASS CUDA recursos - RES done fds=9 sockets=0 rm_live=0 threads=1 rss_mb=80.0' "without cuInit the rule is rm_live=0"
caso 25dic 1; ed '/^RES /d' probe.log; echo 'RES done fds=9 sockets=0 rm_live=2 threads=1 rss_mb=80.0' >> "$T/c/probe.log"; run
linea 'CHECK FAIL CUDA recursos - RES done fds=9 sockets=0 rm_live=2 threads=1 rss_mb=80.0' "without cuInit, something left"

# The Vulkan phase a second time in the same process (probes from 25-dic-2026 on). What the first time leaves is the
# state that NVIDIA's Vulkan library keeps for the process only if the second time adds nothing to it.
# otra LIVE VERDICT: the second time's last mark and the probe's verdict, where the probe prints them
otra() { awk -v n="$1" -v v="$2" '{print} /^RES after_cuda_vk fds=/{ if (n != "") print "RES after_cuda_vk_2 fds=29 sockets=5 rm_live=" n " threads=4 rss_mb=483.3"; if (v != "") print "RT_PROBE CUDA_VK again " v }' "$T/c/probe.log" > "$T/c/tmp" && mv "$T/c/tmp" "$T/c/probe.log"; }
VK='Vulkan +3: estado que la librería de Vulkan de NVIDIA crea una vez y conserva (repetir la fase entera no añade nada)'
NOVK='Vulkan +3 (46 -> 49): sin explicar'; SAME='rm_live 49 -> 49, fds 29 -> 29, threads 4 -> 4'
caso 25dic 1; otra 49 "PASS $SAME"; run
linea "CHECK PASS CUDA vk-again - $SAME" "the second time, the same count"
linea "CHECK INFO CUDA recursos - ${D25/=46/=49} (tras cuInit: 45; $ASYNC; $VK)" "what the first Vulkan device leaves, proven by the second"
caso 21dic 0; otra 49 "PASS $SAME"; run
linea "CHECK FAIL CUDA recursos - ${D21/=80/=83} (tras cuInit: 45; $ASYNC; $VK; OptiX +34 (49 -> 83): sin explicar ($NOTA))" "the same with one use of OptiX after it"
caso 25dic 1; otra 50 "LEAK rm_live 49 -> 50, fds 29 -> 29, threads 4 -> 4"; r 'done' 50; run
linea 'CHECK FAIL CUDA vk-again - again LEAK rm_live 49 -> 50, fds 29 -> 29, threads 4 -> 4' "the second time leaves one more"
linea "CHECK FAIL CUDA recursos - ${D25/=46/=50} (tras cuInit: 45; $ASYNC; $NOVK; repetición +1 (49 -> 50): sin explicar)" "one more per use is a leak, not one-time state"
caso 25dic 1; otra 50 "PASS $SAME"; r 'done' 50; run
linea "CHECK FAIL CUDA recursos - ${D25/=46/=50} (tras cuInit: 45; $ASYNC; $NOVK; repetición +1 (49 -> 50): sin explicar)" "the marks decide, not the probe's word alone"
caso 25dic 1; otra 49 ""; run
linea "CHECK FAIL CUDA recursos - ${D25/=46/=49} (tras cuInit: 45; $ASYNC; $NOVK)" "a second time without its verdict proves nothing"
! grep -q 'CUDA vk-again' "$T/out" || die "a check of the second time without its line: $(grep 'CUDA vk-again' "$T/out")"
caso 25dic 1; otra 49 "FAIL the second time ended with 4"; run
linea 'CHECK FAIL CUDA vk-again - again FAIL the second time ended with 4' "the second time failed a step"
linea "CHECK FAIL CUDA recursos - ${D25/=46/=49} (tras cuInit: 45; $ASYNC; $NOVK)" "a second time that failed proves nothing"
caso 25dic 1; otra "" "SKIP the first time ended with 4"; run
linea 'CHECK SKIP CUDA vk-again - the first time ended with 4' "no second time after a first that failed"

# OptiX twice in the same process (probes from 25-dic-2026 on): the first use traces on a CUDA context and releases it,
# the second traces on a new one and runs the denoiser (its lines are "RT_PROBE OPTIX2_..."). What the first use leaves
# is the state that NVIDIA's OptiX library keeps for the process only if the second use, with its tracing context
# destroyed, has the count the first had there. What is left at the end is the context that the denoiser retains only
# if it is what a live context cost in the first use.
# dos: reinicio28's log with, in place of its OptiX phase and its end, what a probe that uses OptiX twice prints
dos() { { grep -vE 'OPTIX|^RES (after_optix|done)' "$T/c/probe.log"; cat "$F/optix-dos.txt"; } > "$T/c/tmp" && mv "$T/c/tmp" "$T/c/probe.log"; }
DOS='RES done fds=46 sockets=16 rm_live=83 threads=7 rss_mb=700.0'; OSAME='rm_live 83 -> 83, fds 46 -> 46, sockets 16 -> 16, threads 7 -> 7'
OX='OptiX +4: estado que la librería de OptiX de NVIDIA crea una vez y conserva (usarla otra vez, con un contexto de CUDA nuevo, no añade nada)'
NOOX='OptiX +4 (49 -> 53): sin explicar'; RET="denoiser de OptiX +30: $RETIENE"; ANTES="tras cuInit: 45; $ASYNC; $VK"
DEN='PASS mean 0.5000 variance 0.013300 -> 0.000000 (state 11721056, scratch 11721056 bytes) in 0.1 ms'
NOCTX='REFUSED t.optixDeviceContextCreate((CUcontext)ctx, &dco, &oc) = 7001 (OPTIX_ERROR_INVALID_VALUE) log: '
caso 25dic-r28 0; dos; run
linea 'CHECK PASS CUDA optix - PASS pixels 1024/1024 (hits 209, misses 815) launch 0.125 ms, first 0x1 centre 0x100' "the first use's trace"
linea "CHECK PASS CUDA optix-again - $OSAME" "the second use, the same count"
linea "CHECK PASS CUDA optix-denoiser - $DEN" "the denoiser, which runs in the second use"
linea "CHECK INFO CUDA recursos - $DOS ($ANTES; $OX; $RET)" "what OptiX leaves, proven by its second use, and the context its denoiser retains"
[ "$(grep -oE '^CHECK [A-Z]+ CUDA optix[a-z-]*' "$T/out" | tr '\n' ' ')" = 'CHECK PASS CUDA optix CHECK PASS CUDA optix-again CHECK PASS CUDA optix-denoiser CHECK PASS CUDA optix-cache ' ] || die "the checks of OptiX and their order: $(grep -oE '^CHECK [A-Z]+ CUDA optix[a-z-]*' "$T/out" | tr '\n' ' ')"
! grep -q '^CHECK FAIL' "$T/out" || die "a whole run with everything explained has a FAIL: $(grep '^CHECK FAIL' "$T/out" | head -2)"
caso 25dic-r28 0; dos; ed "s#^(RES |RT_PROBE )#$MEDIA\\1#" probe.log; run
linea "CHECK PASS CUDA optix-again - $OSAME" "the second use's verdict in the middle of a trace line"
linea "CHECK PASS CUDA optix-denoiser - $DEN" "the second use's denoiser in the middle of a trace line"
linea "CHECK INFO CUDA recursos - $DOS ($ANTES; $OX; $RET)" "the two uses' marks in the middle of a trace line"
caso 25dic-r28 0; dos; r 'after_optix[a-z_]*_2' 87; r 'done' 87; ed 's#^(RT_PROBE OPTIX again) .*#\1 LEAK rm_live 83 -> 87, fds 46 -> 46, sockets 16 -> 16, threads 7 -> 7#' probe.log; run
linea 'CHECK FAIL CUDA optix-again - again LEAK rm_live 83 -> 87, fds 46 -> 46, sockets 16 -> 16, threads 7 -> 7' "the second use has 4 more"
linea "CHECK FAIL CUDA recursos - ${DOS/=83/=87} ($ANTES; $NOOX; final +34 (53 -> 87): sin explicar)" "4 more per use is a leak, not one-time state"
caso 25dic-r28 0; dos; r 'after_optix[a-z_]*_2' 87; r 'done' 87; run
linea "CHECK FAIL CUDA recursos - ${DOS/=83/=87} ($ANTES; $NOOX; final +34 (53 -> 87): sin explicar)" "OptiX: the marks decide, not the probe's word alone"
caso 25dic-r28 0; dos; ed '/^RT_PROBE OPTIX again /d' probe.log; run
linea "CHECK FAIL CUDA recursos - $DOS ($ANTES; $NOOX; $RET)" "a second use without its verdict proves nothing"
! grep -q 'CUDA optix-again' "$T/out" || die "a check of the second use without its line: $(grep 'CUDA optix-again' "$T/out")"
caso 25dic-r28 0; dos; r 'done' 85; run
linea "CHECK FAIL CUDA recursos - ${DOS/=83/=85} ($ANTES; $OX; final +32 (53 -> 85): sin explicar)" "the retained context explains what a context costs, not more"
caso 25dic-r28 0; dos; ed '/OPTIX2_PRIMARY_CTX after_release/d' probe.log; run
linea "CHECK FAIL CUDA recursos - $DOS ($ANTES; $OX; final +30 (53 -> 83): sin explicar)" "a context left without the proof that the library retains it"
caso 25dic-r28 0; dos; ed 's#(OPTIX2_PRIMARY_CTX before_retain active=)0#\11#' probe.log; run
linea "CHECK FAIL CUDA recursos - $DOS ($ANTES; $OX; final +30 (53 -> 83): sin explicar)" "a context already active before the use with the denoiser retained it"
# the denoiser's weights missing, as on reinicio28: refused in the second use with OptiX's reason; nobody retains the
# context, and what OptiX leaves is still proven by the second use
caso 25dic-r28 0; dos; r 'after_optix_2' 53; r 'after_optix_settle_2' 53; r 'done' 53
ed 's#^(RT_PROBE OPTIX2_DENOISE) .*#\1 REFUSED optixDenoiserCreate = 7990 (OPTIX_ERROR_INTERNAL_ERROR)#; s#(OPTIX2_PRIMARY_CTX after_release active=)1#\10#' probe.log
echo "OPTIX_LOG 2 DENOISER: $PESOS" >> "$T/c/probe.log"; run
linea "$NODEN; OptiX: $PESOS" "the second use's denoiser refused, with OptiX's reason"
linea "CHECK PASS CUDA optix-again - $OSAME" "the two uses compared without a denoiser"
linea "CHECK INFO CUDA recursos - ${DOS/=83/=53} ($ANTES; $OX)" "what OptiX leaves, without a retained context"
# the second use fails a step: its own check, with the step; the probe never released its context
caso 25dic-r28 0; dos; ed '/OPTIX2_(TRACE|DENOISE)|^RES after_optix[a-z_]*_2 |OPTIX2_PRIMARY_CTX after_release|OPTIX again/d' probe.log
printf '%s\n' "RT_PROBE OPTIX2_$NOCTX" 'RT_PROBE OPTIX again FAIL the second time ended with 4' >> "$T/c/probe.log"; run
linea "CHECK FAIL CUDA optix-again - again FAIL the second time ended with 4: OPTIX2_$NOCTX" "the second use failed a step"
linea 'CHECK FAIL CUDA optix-denoiser - sin línea OPTIX2_DENOISE' "no denoiser in a second use that stopped before it"
linea "CHECK FAIL CUDA recursos - $DOS ($ANTES; $NOOX; final +30 (53 -> 83): sin explicar)" "a second use that failed proves nothing"
# the first use fails a step: no second use, and nothing to compare
caso 25dic-r28 0; dos; ed '/OPTIX2|OPTIX_TRACE|OPTIX_PRIMARY_CTX after_release|^RES after_optix|OPTIX again/d' probe.log; r 'done' 79
printf '%s\n' "RT_PROBE OPTIX_$NOCTX" 'RT_PROBE OPTIX again SKIP the first time ended with 4' >> "$T/c/probe.log"; run
linea "CHECK FAIL CUDA optix - OPTIX_$NOCTX" "the first use failed a step"
linea 'CHECK SKIP CUDA optix-again - the first time ended with 4' "no second use after a first that failed"
linea "CHECK FAIL CUDA recursos - ${DOS/=83/=79} ($ANTES; final +30 (49 -> 79): sin explicar)" "a context that the failed first use never released"

# Phase i (probes from 25-dic-2026 on): what NVIDIA's Smooth Motion layer uses of CUDA, its 51 functions on the primary
# context ("img-...") and on a context of its own made by cuCtxCreate_v4 ("own-..."), each kind twice; "cig" says
# whether that context shares a queue of the VkDevice, which a driver without VK_NV_external_compute_queue cannot give:
# not available, and not a failure. The script launches the phase only when asked ("img"), in a probe process of its
# own and last: its checks come after all the others, which stay as they were.
# img: the probe's log of that run, everything working on a driver that gives queues. solo: the same on a driver that
# does not (NVIDIA's 620.85.02). edi: an edit of it. runi: the batch with the part.
img() { cp "$F/img-dos.txt" "$T/c/probe-img.log"; }
solo() { cp "$F/img-solo.txt" "$T/c/probe-img.log"; }
real() { cp "$F/img-r32.txt" "$T/c/probe-img.log"; }   # the phase's lines as the card printed them
edi() { sed -E "$1" "$T/c/probe-img.log" > "$T/c/tmp" && mv "$T/c/tmp" "$T/c/probe-img.log"; }
runi() { PARTES=$PARTES,img; run; PARTES=${PARTES%,img}; }
rs() { printf '%s' "$1" | sed 's/[&\\]/\\&/g'; }   # a text as the replacement of a sed s command: its & and \ taken literally
SOLA='cuinit.sh i cudaboost,cubin'
DEFASE='^CHECK [A-Z]* CUDA \(img-\|own-\|cig \)'   # the checks of phase i, by their names
FALLOS='^CHECK FAIL CUDA \(img-\|own-\|cig \)'      # and those of them that say FAIL
caso 25dic-r28 0; dos; run; cp "$T/out" "$T/sin"
caso 25dic-r28 0; dos; img; runi
cat "$T/sin" "$F/img-dos.checks.txt" > "$T/quiere"; igual "$T/quiere" "the batch with phase i"
[ "$(tail -1 "$T/c/llamadas")" = "$SOLA" ] || die "phase i is launched last and alone: $(tail -1 "$T/c/llamadas")"
[ "$(grep -c '^cuinit.sh ' "$T/c/llamadas")" = 2 ] || die "two runs of the probe, the batch's and phase i's: $(grep '^cuinit.sh ' "$T/c/llamadas" | tr '\n' ' ')"
[ ! -s "$T/err" ] || die "the script wrote to stderr with phase i: $(head -3 "$T/err")"
for f in img-probe.log img-cuinit.txt img-kernel-before.log img-kernel-after.log img-summary.txt; do [ -s "$T/o$N/$f" ] || die "phase i's $f is not kept with the results"; done
cmp -s "$T/o$N/img-probe.log" "$F/img-dos.txt" || die "phase i's log is not the one kept"
caso 25dic-r28 0; dos; solo; runi
cat "$T/sin" "$F/img-solo.checks.txt" > "$T/quiere2"; igual "$T/quiere2" "the batch with phase i on a driver without queues to share"
[ "$(grep -c '^CHECK FAIL ' "$T/out")" = 0 ] || die "a driver without queues to share is no failure: $(grep '^CHECK FAIL ' "$T/out")"
caso 25dic-r28 0; dos; real; runi
cat "$T/sin" "$F/img-r32.checks.txt" > "$T/quiere3"; igual "$T/quiere3" "the batch with phase i as it ran on the card"
[ "$(grep -c '^CHECK FAIL ' "$T/out")" = 0 ] || die "phase i as it ran on the card has no failure: $(grep '^CHECK FAIL ' "$T/out")"
caso 25dic-r28 0; dos; img; run; igual "$T/sin" "without the part nothing of phase i"
! grep -qxF "$SOLA" "$T/c/llamadas" || die "phase i ran without being asked"
caso 25dic-r28 0; dos; img; edi "s#^(RES |RT_PROBE |cuda (img|own): )#$MEDIA\\1#"; runi; igual "$T/quiere" "phase i's lines in the middle of a trace line"
# a step that the driver refuses, a result that is wrong, a second time that leaves more: each under its own name
NOMAPA='target REFUSED cuExternalMemoryGetMappedMipmappedArray(&mip, xm, &mm) = 999 (CUDA_ERROR_UNKNOWN)'
caso 25dic-r28 0; dos; img; edi 's#^(RT_PROBE CUDA_IMG) target PASS.*#\1 '"$(rs "$NOMAPA")"'#'; runi
linea "CHECK FAIL CUDA img-target - $NOMAPA" "a step of phase i refused"
linea 'CHECK PASS CUDA img-image - 96x40 RGBA8, any memory: Vulkan -> texture 3840/3840, 2D copy out 3840/3840, surface -> Vulkan 3840/3840' "the subtest before the refused one"
linea 'CHECK PASS CUDA own-target - 96x40 RGBA8, its own memory: Vulkan -> texture 3840/3840, 2D copy out 3840/3840, surface -> Vulkan 3840/3840' "the same subtest on the other kind of context"
caso 25dic-r28 0; dos; img; edi 's#^(RT_PROBE CUDA_OWN image) PASS (.*texture) 3840/#\1 FAIL \2 0/#'; runi
linea 'CHECK FAIL CUDA own-image - image FAIL 96x40 RGBA8, any memory: Vulkan -> texture 0/3840, 2D copy out 3840/3840, surface -> Vulkan 3840/3840' "a wrong result of phase i"
caso 25dic-r28 0; dos; img; edi 's#^(RT_PROBE CUDA_OWN again) PASS rm_live 51 -> 51#\1 LEAK rm_live 51 -> 52#'; runi
linea 'CHECK FAIL CUDA own-again - again LEAK rm_live 51 -> 52, fds 29 -> 29, sockets 5 -> 5, threads 3 -> 3' "its own context's second time leaves one more"
linea 'CHECK PASS CUDA img-again - rm_live 49 -> 49, fds 29 -> 29, sockets 5 -> 5, threads 3 -> 3' "the primary context's second time is its own"
caso 25dic-r28 0; dos; img; edi 's#^(RT_PROBE CUDA_IMG2) target PASS.*#\1 '"$(rs "$NOMAPA")"'#; s#^(RT_PROBE CUDA_IMG again) PASS.*#\1 FAIL the second time ended with 4#'; runi
linea "CHECK FAIL CUDA img-again - again FAIL the second time ended with 4: CUDA_IMG2 $NOMAPA" "the second time failed a step: said with the step"
linea 'CHECK PASS CUDA img-target - 96x40 RGBA8, its own memory: Vulkan -> texture 3840/3840, 2D copy out 3840/3840, surface -> Vulkan 3840/3840' "the first time's result stands"
caso 25dic-r28 0; dos; img; edi '/CUDA_IMG2|^RES img_[a-z_]*_2 |^RES after_cuda_img_2 /d; s#^(RT_PROBE CUDA_IMG events) PASS (.*), 0.250 ms#\1 FAIL \2, -0.250 ms#; s#^(RT_PROBE CUDA_IMG again) PASS.*#\1 SKIP the first time ended with 1#'; runi
linea 'CHECK FAIL CUDA img-events - events FAIL words 1024/1024, -0.250 ms between the two events' "the first time said FAIL"
linea 'CHECK SKIP CUDA img-again - the first time ended with 1' "no second time after a first that failed"
# a driver that gives queues and CUDA refuses the context on one: the sharing's FAIL, and what could not run without a
# context is not run, not failed
SINCTX='/^RT_PROBE CUDA_OWN context /,/^RT_PROBE CUDA_OWN again /d'
NOCIG='cig REFUSED cuCtxCreate_v4(&ctx, &cp, 0, cdev) = 801 (CUDA_ERROR_NOT_SUPPORTED)'
caso 25dic-r28 0; dos; img; edi "$SINCTX"; edi 's#^(RT_PROBE CUDA_OWN) cig PASS.*#\1 '"$(rs "$NOCIG")"'#; s#^RES done .*#RT_PROBE CUDA_OWN again SKIP the first time ended with 4#; s#^(RT_PROBE DONE rc=)0#\14#'; runi
linea "CHECK FAIL CUDA cig - $NOCIG" "the context on a queue refused"
for m in context events capture array image target semaphore; do linea "CHECK SKIP CUDA own-$m - sin contexto propio" "what needs the refused context ($m)"; done
linea 'CHECK SKIP CUDA own-again - the first time ended with 4' "no second time without a context"
linea 'CHECK PASS CUDA img-semaphore - CUDA signal -> Vulkan wait (its copy 1920/1920 words), Vulkan signal -> CUDA wait' "the primary context's results stand"
linea 'CHECK PASS CUDA img-proceso - llegó al final (DONE rc=4)' "the process ended by itself"
[ "$(grep -c "$FALLOS" "$T/out")" = 1 ] || die "one refusal, one FAIL: $(grep "$FALLOS" "$T/out")"
# a driver that gives no queues and CUDA refuses the context without one: the context's FAIL; the sharing stays not available
NOCTX='context REFUSED cuCtxCreate_v4(&ctx, &cp, 0, cdev) = 801 (CUDA_ERROR_NOT_SUPPORTED)'
caso 25dic-r28 0; dos; solo; edi '/^RES own_before_events /,/^RT_PROBE CUDA_OWN again /d'; edi 's#^(RT_PROBE CUDA_OWN) context PASS.*#\1 '"$(rs "$NOCTX")"'#; s#^RES done .*#RT_PROBE CUDA_OWN again SKIP the first time ended with 4#; s#^(RT_PROBE DONE rc=)0#\14#'; runi
linea 'CHECK SKIP CUDA cig - no disponible en este driver: the driver does not offer VK_NV_external_compute_queue (3 device extensions; CUDA says CIG with Vulkan 0)' "the sharing is still what the driver does not offer"
linea "CHECK FAIL CUDA own-context - $NOCTX" "the context without a queue refused"
for m in events capture array image target semaphore; do linea "CHECK SKIP CUDA own-$m - sin contexto propio" "what needs the refused context ($m)"; done
[ "$(grep -c "$FALLOS" "$T/out")" = 1 ] || die "one refusal, one FAIL: $(grep "$FALLOS" "$T/out")"
# a context on a queue that CUDA does not call a CIG one: the sharing's FAIL, and the rest ran on it and says what it saw
caso 25dic-r28 0; dos; img; edi 's#^(RT_PROBE CUDA_OWN cig) PASS (.*CIG limit) 1$#\1 FAIL \2 0#; s#^(RT_PROBE CUDA_OWN again) PASS.*#\1 SKIP the first time ended with 1#'; runi
linea "CHECK FAIL CUDA cig - cig FAIL queue data 96 bytes, CUDA says CIG with Vulkan 1, the context's CIG limit 0" "a context without CIG"
linea 'CHECK PASS CUDA own-context - cuCtxCreate_v4 on a queue of the VkDevice, popped ours, then none, pushed back ours' "the context itself is right"
linea 'CHECK PASS CUDA own-events - words 1024/1024, 0.250 ms between the two events' "what ran on the context that is not CIG"
# a driver that names the extension and gives no queue: the sharing's FAIL before any device, nothing of its own context
caso 25dic-r28 0; dos; img; edi '/^RES own_device_created /,/^RT_PROBE CUDA_OWN again /d'; edi 's#^RES done .*#RT_PROBE CUDA_OWN cig REFUSED the driver offers VK_NV_external_compute_queue and gives no queue: queue data 0 bytes, 0 queues\'$'\n''RT_PROBE CUDA_OWN again SKIP the first time ended with 4#'; runi
linea 'CHECK FAIL CUDA cig - cig REFUSED the driver offers VK_NV_external_compute_queue and gives no queue: queue data 0 bytes, 0 queues' "an extension without queues"
for m in context events semaphore; do linea "CHECK SKIP CUDA own-$m - sin contexto propio" "what needs a context ($m)"; done
# a line of the second time is not the first time's: a subtest the first time did not reach has none
caso 25dic-r28 0; dos; img; edi '/^RT_PROBE CUDA_IMG target /d'; runi
linea 'CHECK FAIL CUDA img-target - sin línea CUDA_IMG target (último paso: cuda img: Vulkan waits on CUDA'"'"'s signal and signals back: submit -> fence 0 in 0.12 ms)' "the second time's line is not taken for the first's"
# the pass ends before its subtests: each says why it has no line
caso 25dic-r28 0; dos; img; edi '/^RES img_before_misc /,/^RT_PROBE CUDA_IMG again /d'; edi 's#^(RES img_device_created .*)#\1\'$'\n''RT_PROBE CUDA_IMG REFUSED cuInit(0) = 100 (CUDA_ERROR_NO_DEVICE)\'$'\n''RT_PROBE CUDA_IMG again SKIP the first time ended with 4#'; runi
for m in misc events capture array image target semaphore; do linea "CHECK FAIL CUDA img-$m - sin línea CUDA_IMG $m (CUDA_IMG REFUSED cuInit(0) = 100 (CUDA_ERROR_NO_DEVICE))" "a pass that ended before its subtests ($m)"; done
linea 'CHECK SKIP CUDA img-again - the first time ended with 4' "no second time after a pass that ended early"
# the process dies in the middle (killed at its time limit, or a crash inside the library): what did not run has no
# line and says how far the pass got; the process has its own check
caso 25dic-r28 0; dos; img; edi '/^cuda own: Vulkan waits on CUDA.s signal/,$d'; echo 137 > "$T/c/rc-img"; runi
linea 'CHECK PASS CUDA own-target - 96x40 RGBA8, its own memory: Vulkan -> texture 3840/3840, 2D copy out 3840/3840, surface -> Vulkan 3840/3840' "what ran before the process died"
linea 'CHECK FAIL CUDA own-semaphore - sin línea CUDA_OWN semaphore (último paso: cuda own: semaphore)' "the step the process died in"
linea 'CHECK FAIL CUDA own-again - sin línea CUDA_OWN again (último paso: cuda own: semaphore)' "no verdict from a process that died"
linea 'CHECK FAIL CUDA img-proceso - no llegó al final (cuinit.sh salió con 137; último paso: cuda own: semaphore)' "the process that died"
caso 25dic-r28 0; dos; echo 2 > "$T/c/rc-img"; runi
linea 'CHECK FAIL CUDA img-misc - sin línea CUDA_IMG misc (sin registro del probe)' "phase i left no log at all"
linea 'CHECK FAIL CUDA cig - sin línea CUDA_OWN cig (sin registro del probe)' "nothing known of the sharing without a log"
linea 'CHECK FAIL CUDA own-context - sin línea CUDA_OWN context (sin registro del probe)' "nor of its own context"
linea 'CHECK FAIL CUDA img-proceso - no llegó al final (cuinit.sh salió con 2; sin registro del probe)' "a run of phase i that never started"
# its guards: the time limit, WindowServer and the fault counters, the kernel's log
caso 25dic-r28 0; dos; img; echo 124 > "$T/c/rc-img"; runi
linea 'CHECK FAIL CUDA img-tiempo - cuinit.sh pasó de 720 s' "phase i out of time"
caso 25dic-r28 0; dos; img; printf 'rc=0\nGUARD FAIL: nvrm_chan_recovered rose 0 -> 1\n' > "$T/c/salida-img"; echo 10 > "$T/c/rc-img"; runi
linea 'CHECK FAIL CUDA img-guardas - GUARD FAIL: nvrm_chan_recovered rose 0 -> 1' "a fault counter rose during phase i"
caso 25dic-r28 0; dos; img; printf 'rc=0\nWindowServer before: 150 a\nWindowServer after:  901 b\nGUARD FAIL: WINDOWSERVER CHANGED\n' > "$T/c/salida-img"; echo 10 > "$T/c/rc-img"; runi
linea 'CHECK FAIL CUDA img-guardas - GUARD FAIL: WINDOWSERVER CHANGED' "WindowServer restarted during phase i"
caso 25dic-r28 0; dos; img; : > "$T/c/salida-img"; runi
linea 'CHECK FAIL CUDA img-guardas - sin resultado de las guardas (cuinit.sh salió con 0)' "guards that did not run prove nothing"
caso 25dic-r28 0; dos; img; echo 'kernel: NVRM: Xid (PCI:0000:01:00): 31, pid=77, name=test_rt_probe' > "$T/c/kernel-img"; runi
linea 'CHECK FAIL CUDA img-kernel - Xid/assert 0 -> 1: 1 Xid (PCI:0000:01:00): 31, pid=77, name=test_rt_probe' "an Xid during phase i"
linea 'CHECK PASS CUDA kernel - sin Xid/assert nuevos (kchannelIsSchedulable conocidos +0)' "the batch's own kernel check is about its own run"
caso 25dic-r28 0; dos; img; echo 'kernel: NVRM: nvAssertFailedNoLog: Assertion failed: kchannelIsSchedulable_HAL(pGpu, pKernelChannel) @ kernel_channel.c:1' > "$T/c/kernel-img"
printf 'rc=0\nWindowServer before: 150 a\nWindowServer after:  150 a\nGUARD FAIL: kernel Xid/assert lines 3 -> 4\n' > "$T/c/salida-img"; echo 10 > "$T/c/rc-img"; runi
linea 'CHECK PASS CUDA img-kernel - sin Xid/assert nuevos (kchannelIsSchedulable conocidos +1)' "the known assert of a channel's creation is not a new one"
linea 'CHECK PASS CUDA img-guardas - WindowServer el mismo y contadores de fallo sin cambios' "cuinit.sh's count of kernel lines is the kernel check's, not a guard"
# nothing more on the card after a batch that left a new Xid or assert, tripped a guard or ran out of time
nada() { ! grep -qxF "$SOLA" "$T/c/llamadas" || die "phase i was launched after $1"; ! grep -q "$DEFASE" "$T/out" || die "checks of a phase i that did not run after $1"; }
caso 25dic-r28 0; dos; img; echo 'kernel: NVRM: Xid (PCI:0000:01:00): 13, pid=77' > "$T/c/kernel-tanda"; runi
linea 'CHECK FAIL CUDA kernel - Xid/assert 0 -> 1: 1 Xid (PCI:0000:01:00): 13, pid=77' "the batch's Xid"
linea 'CHECK SKIP CUDA img - no se lanza tras una corrida que dejó: Xid/assert 0 -> 1' "phase i after an Xid"; nada "an Xid"
caso 25dic-r28 0; dos; img; : > "$T/c/xid-sube"; runi
linea 'CHECK SKIP CUDA img - no se lanza tras una corrida que dejó: xnvg-xid 0 -> 7' "phase i after the RM counted an Xid"; nada "the RM's Xid count rose"
caso 25dic-r28 0; dos; img; echo 124 > "$T/c/rc-tanda"; runi
linea 'CHECK SKIP CUDA img - no se lanza tras una corrida que dejó: cuinit.sh fuera de tiempo' "phase i after a batch out of time"; nada "the time limit"
caso 25dic-r28 0; dos; img; printf 'GUARD FAIL: nvrm_fence_wait_timeout rose 0 -> 2\n' > "$T/c/salida-tanda"; echo 10 > "$T/c/rc-tanda"; runi
linea 'CHECK SKIP CUDA img - no se lanza tras una corrida que dejó: GUARD FAIL: nvrm_fence_wait_timeout rose 0 -> 2' "phase i after a guard"; nada "a guard"
caso 25dic-r28 0; dos; img; ed '/^RT_PROBE DONE /d' probe.log; echo 139 > "$T/c/rc-tanda"; runi
linea 'CHECK SKIP CUDA img - no se lanza tras una corrida que dejó: el probe sin acabar (cuinit.sh salió con 139)' "phase i after a probe that died"; nada "a probe that died"
caso 25dic-r28 0; dos; img; echo 'kernel: NVRM: Xid (PCI:0000:01:00): 13, pid=77' > "$T/c/kernel-tanda"; : > "$T/c/xid-sube"; runi
linea 'CHECK SKIP CUDA img - no se lanza tras una corrida que dejó: Xid/assert 0 -> 1; xnvg-xid 0 -> 7' "every reason is said"

# The kernel check with a log that already had asserts before the run. On macOS 26 the desktop alone makes the RM write
# them all the time (28-dic-2026: 448 of this kind before the batch, no Xid): more of a kind that was there are said and
# are not the batch's failure, and phase i runs after them; a new kind, or any Xid, is a failure under its own text.
VA='nvAssertFailedNoLog: Assertion failed: vaHi <= pMemBlock->end @ gpu_vaspace.c:1801'
kl() { echo "2026-12-28 17:2$1.100 Df kernel[0:1a2b] (NVGRM) NVRM: $2"; }
conocidos() { { kl 0:01 "$VA"; kl 0:02 "$(echo "$VA" | cut -c1-40)"; } > "$T/c/antes-$1"; }   # the second, cut short by the log
caso 25dic-r28 0; dos; img; conocidos tanda; conocidos img; { kl 1:01 "$VA"; kl 1:02 "$(echo "$VA" | cut -c1-50)"; } > "$T/c/kernel-tanda"; kl 3:01 "$VA" > "$T/c/kernel-img"
printf 'rc=0\nWindowServer before: 150 a\nWindowServer after:  150 a\nNOTE: 2 assert lines more of a kind that was in the log before the run (2 then): x\n' > "$T/c/salida-tanda"; runi
linea 'CHECK PASS CUDA kernel - sin Xid ni assert de un tipo nuevo (kchannelIsSchedulable conocidos +0)' "asserts that the driver was already writing"
linea "CHECK INFO CUDA kernel-previos - 2 assert más de los que el driver ya escribía antes de la corrida (2 en este arranque): $VA" "they are said, with their count"
linea 'CHECK PASS CUDA img-kernel - sin Xid ni assert de un tipo nuevo (kchannelIsSchedulable conocidos +0)' "the same in phase i"
linea "CHECK INFO CUDA img-kernel-previos - 1 assert más de los que el driver ya escribía antes de la corrida (2 en este arranque): $VA" "phase i's are its own"
! grep -q '^CHECK FAIL' "$T/out" || die "a run with only known asserts has a FAIL: $(grep '^CHECK FAIL' "$T/out" | head -2)"
caso 25dic-r28 0; dos; conocidos tanda; run
linea 'CHECK PASS CUDA kernel - sin Xid/assert nuevos (kchannelIsSchedulable conocidos +0)' "asserts of before and none during the run"
! grep -q 'kernel-previos' "$T/out" || die "nothing to say when none was added: $(grep kernel-previos "$T/out")"
caso 25dic-r28 0; dos; img; conocidos tanda; { kl 1:01 "$VA"; kl 1:02 'nvAssertFailedNoLog: Assertion failed: pKernelChannel != NULL @ kernel_channel.c:123'; } > "$T/c/kernel-tanda"; runi
linea 'CHECK FAIL CUDA kernel - Xid/assert 2 -> 4: 1 nvAssertFailedNoLog: Assertion failed: pKernelChannel != NULL @ kernel_channel.c:123' "an assert of a new kind"
linea "CHECK INFO CUDA kernel-previos - 1 assert más de los que el driver ya escribía antes de la corrida (2 en este arranque): $VA" "the known one, apart"
linea 'CHECK SKIP CUDA img - no se lanza tras una corrida que dejó: Xid/assert 2 -> 4' "phase i after an assert of a new kind"; nada "an assert of a new kind"
caso 25dic-r28 0; dos; kl 1:01 'Xid (PCI:0000:01:00): 31, pid=77' > "$T/c/antes-tanda"; kl 1:02 'Xid (PCI:0000:01:00): 31, pid=77' > "$T/c/kernel-tanda"; run
linea 'CHECK FAIL CUDA kernel - Xid/assert 1 -> 2: 1 Xid (PCI:0000:01:00): 31, pid=77' "an Xid like one of before is an Xid"
caso 25dic-r28 0; dos; conocidos tanda; kl 1:01 'nvAssertFailedNoLog: Assertion fai' > "$T/c/kernel-tanda"; run
linea 'CHECK FAIL CUDA kernel - Xid/assert 2 -> 3: 1 nvAssertFailedNoLog: Assertion fai' "an assert cut before it says which one it is"
caso 25dic-r28 0; dos; kl 1:01 "$VA" > "$T/c/kernel-tanda"; run
linea "CHECK FAIL CUDA kernel - Xid/assert 0 -> 1: 1 $VA" "the first assert of its kind in the boot"

# Isaac's approval: without it, or with another NVGRM's, no CUDA process at all
SKIP="CHECK SKIP CUDA gpu - CUDA en GPU solo con el OK de Isaac (pánico de UVM FREE arreglado en dc9055a; NVGRM $U; OK de Isaac en $T/shared/cuda-gpu-ok)"
for ok in "" AAAAAAAA-2222-3333-4444-555555555555; do
  caso 25dic 1; img; rm -f "$T/shared/cuda-gpu-ok"; [ -n "$ok" ] && echo "$ok" > "$T/shared/cuda-gpu-ok"; runi
  printf 'CHECK PASS CUDA uvm - xnvg-uvm=ready\n%s\n' "$SKIP" > "$T/quiere"; igual "$T/quiere" "without the approval (${ok:-no file})"
  [ ! -s "$T/c/llamadas" ] || die "a program ran without the approval: $(head -3 "$T/c/llamadas" | tr '\n' ' ')"
done
echo "TANDA_70_CUDA PASS"
