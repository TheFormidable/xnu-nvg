#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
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
# over stand-ins that count what reinicio28 counted. No such probe has run on the card yet.
set -u
X=$(cd "$(dirname "$0")" && pwd); F=$X/testdata/70-cuda; T=$(mktemp -d); trap 'rm -rf "$T"' EXIT
die() { echo "TANDA_70_CUDA FAIL: $*"; exit 1; }
U=11111111-2222-3333-4444-555555555555
mkdir -p "$T/x/tools/tanda" "$T/x/tools/cuinit" "$T/x/native/cuda" "$T/x/build" "$T/bin" "$T/shared" "$T/c"
sed "s#/Users/Shared/xnu-nvg#$T/shared#g" "$X/70-cuda.sh" > "$T/x/tools/tanda/70-cuda.sh"; chmod +x "$T/x/tools/tanda/70-cuda.sh"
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
cat > "$T/x/tools/cuinit/cuinit.sh" <<'EOF'
#!/bin/bash
X=$(cd "$(dirname "$0")/../.." && pwd); D=$X/tools/cuinit/runs/$1
shift; echo "cuinit.sh $*" >> "$T70/c/llamadas"
mkdir -p "$D" "$X/tools/cuinit/runs/s148-${D##*/}"
cp "$T70/c/probe.log" "$X/tools/cuinit/runs/s148-${D##*/}/probe.log"
echo "kernel line" > "$D/kernel-before.log"; cp "$D/kernel-before.log" "$D/kernel-after.log"; echo "rc 0" > "$D/summary.txt"
EOF
cat > "$T/programa" <<'EOF'
#!/bin/bash
k=$(basename "$0")${1:+.$1}; echo "$k" >> "$T70/c/llamadas"
grep "^$k|" "$T70/c/programas.txt" | cut -d'|' -f2-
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
  for p in cuda_dylib_gpu cuda_dylib_ipc cudart_dylib_gpu nvrtc_dylib_gpu cublas_dylib_gpu cuda_libs_gpu nvml_dylib_gpu sdk_axpy_gpu; do
    rm -f "$T/x/build/$p"; grep -q "^${p}[.|]" "$T/c/programas.txt" && cp "$T/programa" "$T/x/build/$p"
  done
}
N=0
# launched as tools/tanda/run.sh launches it: by its own first line, which on the Mac is the system's bash 3.2
run() { N=$((N + 1)); ( cd "$T" && PATH="$T/bin:$PATH" T70="$T" "$T/x/tools/tanda/70-cuda.sh" "$T/o$N" api,dylib,vk,optix,managed ) > "$T/out" 2> "$T/err"; }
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

# Isaac's approval: without it, or with another NVGRM's, no CUDA process at all
SKIP="CHECK SKIP CUDA gpu - CUDA en GPU solo con el OK de Isaac (pánico de UVM FREE arreglado en dc9055a; NVGRM $U; OK de Isaac en $T/shared/cuda-gpu-ok)"
for ok in "" AAAAAAAA-2222-3333-4444-555555555555; do
  caso 25dic 1; rm -f "$T/shared/cuda-gpu-ok"; [ -n "$ok" ] && echo "$ok" > "$T/shared/cuda-gpu-ok"; run
  printf 'CHECK PASS CUDA uvm - xnvg-uvm=ready\n%s\n' "$SKIP" > "$T/quiere"; igual "$T/quiere" "without the approval (${ok:-no file})"
  [ ! -s "$T/c/llamadas" ] || die "a program ran without the approval: $(head -3 "$T/c/llamadas" | tr '\n' ' ')"
done
echo "TANDA_70_CUDA PASS"
