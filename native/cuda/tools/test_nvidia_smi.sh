#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-only
# Host test of bin/nvidia-smi (nvidia_smi.c) with a stand-in for NVIDIA's NVML that answers as an idle RTX 5050 does: every
# form the AI engines ask it in, its layout, what it says with no driver and no card, and the exit codes programs go by.
set -uo pipefail
H=$(cd "$(dirname "$0")" && pwd); T=$(mktemp -d); trap 'rm -rf "$T"' EXIT; fails=0; n=0
t() { n=$((n + 1)); if "${@:2}"; then :; else fails=$((fails + 1)); echo "FAIL $1"; sed 's/^/    /' "$T/out" | head -4; fi; }
C=(${CC:-cc}); [ "$(uname -s)" = Darwin ] && C=(xcrun --sdk macosx clang -arch x86_64)
cat > "$T/nvml.c" <<'C'
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static int mode(const char *m) { const char *e = getenv("FAKE_NVML"); return e && !strcmp(e, m); }
#define N(d) ((unsigned)(size_t)(d) - 1)
#define V(name, type, value) int name(void *d, type *v) { (void)d; *v = (value); return 0; }
#define NO(name) int name(void *d, unsigned *v) { (void)d; (void)v; return 3; }
int nvmlInit_v2(void) { return mode("driver") ? 9 : mode("version") ? 18 : 0; }
int nvmlShutdown(void) { return 0; }
const char *nvmlErrorString(int e) { return e == 18 ? "Driver/library version mismatch" : e == 3 ? "Not Supported" : e == 9 ? "the reason, from the library" : "Unknown Error"; }
int nvmlSystemGetDriverVersion(char *o, unsigned n) { snprintf(o, n, "620.85.02"); return 0; }
int nvmlSystemGetNVMLVersion(char *o, unsigned n) { snprintf(o, n, "13.620.85.02"); return 0; }
int nvmlSystemGetCudaDriverVersion_v2(int *v) { *v = 13040; return 0; }
int nvmlSystemGetProcessName(unsigned pid, char *o, unsigned n) { snprintf(o, n, "/Applications/App %u.app/Contents/MacOS/llama-server", pid); return 0; }
int nvmlDeviceGetCount_v2(unsigned *v) { *v = mode("none") ? 0 : mode("two") ? 2 : 1; return 0; }
int nvmlDeviceGetHandleByIndex_v2(unsigned i, void **d) { unsigned c; nvmlDeviceGetCount_v2(&c); if (i >= c) return 2; *d = (void *)(size_t)(i + 1); return 0; }
int nvmlDeviceGetName(void *d, char *o, unsigned n) { snprintf(o, n, N(d) ? "NVIDIA RTX PRO 6000 Blackwell Workstation Edition" : "NVIDIA GeForce RTX 5050"); return 0; }
int nvmlDeviceGetUUID(void *d, char *o, unsigned n) { snprintf(o, n, "GPU-0000000%u-1111-2222-3333-444444444444", N(d)); return 0; }
int nvmlDeviceGetSerial(void *d, char *o, unsigned n) { (void)d; (void)o; (void)n; return 3; }
int nvmlDeviceGetVbiosVersion(void *d, char *o, unsigned n) { (void)d; snprintf(o, n, "98.07.1F.00.AA"); return 0; }
struct pci { char old[16]; unsigned domain, bus, device, id, sub; char bus_id[32]; };
int nvmlDeviceGetPciInfo_v3(void *d, struct pci *p) { memset(p, 0, sizeof *p); p->bus = N(d) + 1; p->id = 0x2d8310de; p->sub = 0x14623460; snprintf(p->bus_id, 32, "00000000:%02X:00.0", p->bus); return 0; }
struct mem1 { unsigned long long total, free, used; };
struct mem2 { unsigned version; unsigned long long total, reserved, free, used; };
int nvmlDeviceGetMemoryInfo(void *d, struct mem1 *m) { (void)d; m->total = 8546484224ull; m->used = 800ull << 20; m->free = m->total - m->used; return 0; }
int nvmlDeviceGetMemoryInfo_v2(void *d, struct mem2 *m)
{
    (void)d; if (mode("old") || m->version != (sizeof *m | 2u << 24)) return 25;
    m->total = 8546484224ull; m->reserved = 288ull << 20; m->used = 512ull << 20; m->free = m->total - m->reserved - m->used; return 0;
}
int nvmlDeviceGetTemperature(void *d, int s, unsigned *v) { (void)d; if (s) return 2; *v = 41; return 0; }
struct util { unsigned gpu, memory; };
int nvmlDeviceGetUtilizationRates(void *d, struct util *u) { (void)d; u->gpu = 7; u->memory = 3; return 0; }
int nvmlDeviceGetEncoderUtilization(void *d, unsigned *v, unsigned *p) { (void)d; *v = 0; *p = 1; return 0; }
int nvmlDeviceGetDecoderUtilization(void *d, unsigned *v, unsigned *p) { (void)d; *v = 0; *p = 1; return 0; }
V(nvmlDeviceGetPowerUsage, unsigned, 12345) V(nvmlDeviceGetEnforcedPowerLimit, unsigned, 130000) V(nvmlDeviceGetPowerManagementLimit, unsigned, 130000)
V(nvmlDeviceGetPowerManagementDefaultLimit, unsigned, 130000) V(nvmlDeviceGetPerformanceState, int, 8)
int nvmlDeviceGetPowerManagementLimitConstraints(void *d, unsigned *lo, unsigned *hi) { (void)d; *lo = 110000; *hi = 150000; return 0; }
int nvmlDeviceGetFanSpeed(void *d, unsigned *v) { *v = 0; return N(d) ? 3 : 0; }
int nvmlDeviceGetClockInfo(void *d, int k, unsigned *v) { (void)d; *v = k == 2 ? 405 : 210 + (unsigned)k; return k < 4 ? 0 : 2; }
int nvmlDeviceGetMaxClockInfo(void *d, int k, unsigned *v) { (void)d; *v = k == 2 ? 14001 : 3090; return k < 4 ? 0 : 2; }
int nvmlDeviceGetCurrentClocksThrottleReasons(void *d, unsigned long long *v) { (void)d; *v = 0x81; return 0; }
int nvmlDeviceGetSupportedClocksThrottleReasons(void *d, unsigned long long *v) { (void)d; *v = 0x1ff; return 0; }
V(nvmlDeviceGetCurrPcieLinkGeneration, unsigned, 1) V(nvmlDeviceGetMaxPcieLinkGeneration, unsigned, mode("gen5") ? 5 : 3) V(nvmlDeviceGetGpuMaxPcieLinkGeneration, unsigned, 5)
V(nvmlDeviceGetCurrPcieLinkWidth, unsigned, 8) V(nvmlDeviceGetMaxPcieLinkWidth, unsigned, 8)
int nvmlDeviceGetPcieThroughput(void *d, int k, unsigned *v) { (void)d; *v = k ? 2500 : 1000; return 0; }
V(nvmlDeviceGetDisplayActive, int, 1) V(nvmlDeviceGetDisplayMode, int, 1) V(nvmlDeviceGetPersistenceMode, int, 0) V(nvmlDeviceGetComputeMode, int, 0)
int nvmlDeviceGetCudaComputeCapability(void *d, int *a, int *b) { (void)d; *a = 12; *b = 0; return 0; }
int nvmlDeviceGetMigMode(void *d, unsigned *a, unsigned *b) { (void)d; (void)a; (void)b; return 3; }
int nvmlDeviceGetEccMode(void *d, int *a, int *b) { (void)d; (void)a; (void)b; return 3; }
int nvmlDeviceGetTotalEccErrors(void *d, int k, int c, unsigned long long *v) { (void)d; (void)k; (void)c; (void)v; return 3; }
struct field { unsigned id, scope; long long when, took; int type, rc; union { double d; int i; unsigned u; unsigned long l; unsigned long long ll; } v; };
int nvmlDeviceGetFieldValues(void *d, int n, struct field *f)
{
    (void)d; for (int i = 0; i < n; i++) { f[i].rc = 0; f[i].type = 1; if (f[i].id == 186) f[i].v.u = 14000; else if (f[i].id == 185) f[i].v.u = 12345; else f[i].rc = 3; } return 0;
}
struct proc { unsigned pid; unsigned long long used; unsigned gi, ci; };
int nvmlDeviceGetComputeRunningProcesses_v3(void *d, unsigned *n, struct proc *p)
{
    if (mode("idle") || N(d)) return *n = 0, 0;
    if (*n < 2) return *n = 2, 7;
    p[0] = (struct proc){ 4000001, 5349ull << 20, ~0u, ~0u }; p[1] = (struct proc){ 4000002, ~0ull, ~0u, ~0u }; *n = 2; return 0;
}
int nvmlDeviceGetGraphicsRunningProcesses_v3(void *d, unsigned *n, struct proc *p)
{
    if (mode("idle") || N(d)) return *n = 0, 0;
    if (*n < 2) return *n = 2, 7;
    p[0] = (struct proc){ 4000002, ~0ull, ~0u, ~0u }; p[1] = (struct proc){ 4000003, 200ull << 20, ~0u, ~0u }; *n = 2; return 0;
}
C
D=(-DCUDA_LIBRARY=\"/no/hay/libcuda.so\"); compila() { "${C[@]}" -std=c11 -O2 -Wall -Wextra -Werror "${D[@]}" "$H/nvidia_smi.c" "$T/nvml.c" -o "$T/smi" -ldl; }; compila || exit 1
smi() { "$T/smi" "$@" > "$T/out" 2> "$T/err"; rc=$?; }
is() { [ $rc = 0 ] && [ "$(cat "$T/out")" = "$1" ]; }
has() { grep -qF -- "$1" "$T/out"; }

# ---- the questions the engines ask, as they ask them
smi --query-gpu=compute_cap --format=csv,noheader,nounits; t "llama.cpp's: the architecture" is 12.0
smi --query-gpu=index,name,memory.total,compute_cap,driver_version,memory.free --format=csv,noheader,nounits
t "Strata's: every card" is '0, NVIDIA GeForce RTX 5050, 8150, 12.0, 620.85.02, 7350'
smi -i 0 --query-gpu=display_active,memory.used --format=csv,noheader,nounits; t "whether it shows a desktop" is 'Enabled, 512'
smi -i 0 --query-gpu=compute_mode --format=csv,noheader; t "its compute mode" is Default
smi -i 0 --query-gpu=pcie.link.gen.max,pcie.link.gen.gpumax,pcie.link.gen.hostmax,pcie.link.width.current,pcie.link.width.max --format=csv,noheader,nounits
t "the link: a board older than the card is what holds it" is '3, 5, 3, 8, 8'
FAKE_NVML=gen5 smi --query-gpu=pcie.link.gen.max,pcie.link.gen.hostmax --format=csv,noheader; t "where NVML does not tell the board's, it is not made up" is '5, [N/A]'
smi --query-gpu=uuid,temperature.gpu,utilization.gpu,memory.used,power.draw,power.limit,pcie.link.gen.current,pcie.link.gen.max,pcie.link.width.current,fan.speed,clocks.current.graphics --format=csv,noheader,nounits
t "the app's sensors" is 'GPU-00000000-1111-2222-3333-444444444444, 41, 7, 512, 12.35, 130.00, 1, 3, 8, 0, 210'
smi -i 00000000:01:00.0 --query-gpu=power.limit,enforced.power.limit --format=csv,noheader,nounits; t "Basalt's: by bus" is '130.00, 130.00'
smi --query-gpu=pstate,clocks.sm,clocks.max.sm,clocks.current.memory,clocks_throttle_reasons.active,pci.bus_id --format=csv,noheader
t "clocks and why they are what they are" is 'P8, 211 MHz, 3090 MHz, 405 MHz, 0x0000000000000081, 00000000:01:00.0'
smi --query-compute-apps=pid,used_memory --format=csv,noheader,nounits; t "the programs on the card and their memory" is $'4000001, 5349\n4000002, [N/A]'
FAKE_NVML=idle smi --query-compute-apps=pid,used_memory --format=csv,noheader; t "none: nothing, and it is no failure" is ''
smi dmon -s t -c 1; t "the traffic of the link" is $'# gpu   rxpci   txpci\n# Idx    MB/s    MB/s\n    0       2       1'

# ---- the way it writes them
smi --query-gpu=name,memory.total,utilization.gpu,power.draw,temperature.gpu --format=csv
t "a header with the units, and the units" is $'name, memory.total [MiB], utilization.gpu [%], power.draw [W], temperature.gpu\nNVIDIA GeForce RTX 5050, 8150 MiB, 7 %, 12.35 W, 41'
smi --query-gpu=gpu_name,memory.used --format=csv,nounits; t "without units they stay in the header; another name of a field is the same field" is $'name, memory.used [MiB]\nNVIDIA GeForce RTX 5050, 512'
smi '--query-gpu= name , index ' --format=noheader,csv; t "spaces, and the format in any order" is 'NVIDIA GeForce RTX 5050, 0'
smi --query-gpu=serial,mig.mode.current,ecc.mode.current,temperature.memory --format=csv,noheader; t "what the driver does not give is [N/A]" is '[N/A], [N/A], [N/A], [N/A]'
smi --query-gpu=power.draw.instant,power.default_limit,power.min_limit,power.max_limit,utilization.memory,utilization.encoder,vbios_version,persistence_mode,count --format=csv,noheader,nounits
t "the rest of the card's data" is '14.00, 130.00, 110.00, 150.00, 3, 0, 98.07.1F.00.AA, Disabled, 1'
smi --query-gpu=pci.domain,pci.bus,pci.device,pci.device_id,pci.sub_device_id --format=csv,noheader; t "the place it is in" is '0x0000, 0x01, 0x00, 0x2D8310DE, 0x14623460'
smi --query-gpu=clocks_event_reasons.gpu_idle,clocks_throttle_reasons.hw_power_brake_slowdown,clocks_event_reasons.sw_power_cap --format=csv,noheader; t "each reason by its name" is 'Active, Active, Not Active'
smi --query-gpu=timestamp --format=csv,noheader; t "the time" grep -qxE '20[0-9]{2}/[01][0-9]/[0-3][0-9] [0-2][0-9]:[0-5][0-9]:[0-5][0-9]\.[0-9]{3}' "$T/out"
smi --query-compute-apps=gpu_uuid,pid,process_name,used_gpu_memory --format=csv
t "the programs with a header" is $'gpu_uuid, pid, process_name, used_gpu_memory [MiB]\nGPU-00000000-1111-2222-3333-444444444444, 4000001, /Applications/App 4000001.app/Contents/MacOS/llama-server, 5349 MiB\nGPU-00000000-1111-2222-3333-444444444444, 4000002, /Applications/App 4000002.app/Contents/MacOS/llama-server, [N/A]'
FAKE_NVML=old smi --query-gpu=memory.used,memory.free --format=csv,noheader; t "a driver without the newer memory question" is '800 MiB, 7350 MiB'
smi -L; t "the list" is 'GPU 0: NVIDIA GeForce RTX 5050 (UUID: GPU-00000000-1111-2222-3333-444444444444)'
smi --list-gpus; t "the list by its long name" has 'GPU 0: NVIDIA GeForce RTX 5050 (UUID: GPU-'
smi --version; t "its version" is $'NVIDIA-SMI version  : 620.85.02\nNVML version        : 620.85\nDRIVER version      : 620.85.02\nCUDA Version        : 13.4'
smi; t "the table" [ $rc = 0 ]
t "the driver and the newest CUDA it takes, where programs look for them" has '| NVIDIA-SMI 620.85.02              Driver Version: 620.85.02      CUDA Version: 13.4     |'
t "the card" has '|   0  NVIDIA GeForce RTX 5050        Off |   00000000:01:00.0  On |                  N/A |'
t "its state" has '|  0%   41C    P8             12W /  130W |     512MiB /   8150MiB |      7%      Default |'
t "a program that computes" has '|    0   N/A  N/A   4000001      C   ...001.app/Contents/MacOS/llama-server       5349MiB |'
t "every line of the table is as wide as the others" eval '[ "$(grep "^[|+]" "$T/out" | awk "{print length}" | sort -u)" = 91 ]'
t "one that computes and draws, and one that draws" eval 'has "4000002    C+G" && has "4000003      G" && has " 200MiB |"'
FAKE_NVML=idle smi; t "a table with no programs says so" has '|  No running processes found                                                             |'
smi -q; t "the whole report" eval '[ $rc = 0 ] && has "==============NVSMI LOG==============" && has "Driver Version                            : 620.85.02" && has "GPU 00000000:01:00.0" && has "    Product Name                          : NVIDIA GeForce RTX 5050" && has "        Used                              : 512 MiB"'
smi -q -d PERFORMANCE; t "one part of it" eval 'has "    Performance State                     : P8" && has "        SW Power Cap                      : Not Active" && ! has "Product Name" && ! has "FB Memory"'
smi -q -d MEMORY,POWER -i 0; t "two parts" eval 'has "FB Memory Usage" && has "Power Draw" && ! has "Performance State"'
smi dmon -c 1; t "the monitor" eval 'has "# gpu     pwr   gtemp   mtemp      sm     mem     enc     dec    mclk    pclk" && has "    0      12      41       -       7       3       0       0     405     210"'
smi --help-query-gpu; t "the fields it knows" eval 'has "\"memory.total\"" && has "\"clocks_event_reasons.active\" or \"clocks_throttle_reasons.active\""'
smi -h; t "help" has 'nvidia-smi [OPTION1 [ARG1]]'
smi --query-gpu=name --format=csv,noheader -f "$T/file"; t "to a file" eval '[ $rc = 0 ] && [ ! -s "$T/out" ] && [ "$(cat "$T/file")" = "NVIDIA GeForce RTX 5050" ]'
("$T/smi" --query-gpu=index --format=csv -lms 20 > "$T/out" & p=$!; sleep 0.5; kill $p; wait $p) 2>/dev/null; t "again and again, with one header" eval '[ "$(grep -c "^index$" "$T/out")" = 1 ] && [ "$(grep -c "^0$" "$T/out")" -gt 2 ]'

# ---- two cards
export FAKE_NVML=two
smi --query-gpu=index,name --format=csv,noheader; t "two cards, one line each" is $'0, NVIDIA GeForce RTX 5050\n1, NVIDIA RTX PRO 6000 Blackwell Workstation Edition'
smi -i 1 --query-gpu=index,fan.speed --format=csv,noheader; t "one of them by its number" is '1, [N/A]'
smi --id=GPU-00000001-1111-2222-3333-444444444444 --query-gpu=index --format=csv,noheader; t "by its UUID" is 1
smi -i 1,0 --query-gpu=index --format=csv,noheader; t "several" is $'1\n0'
smi; t "a name longer than the table's place, and no fan" eval 'has "|   1  NVIDIA RTX PRO 6000 Blac...    Off |" && has "| N/A   41C    P8 "'
unset FAKE_NVML

# ---- what it answers when it cannot
FAKE_NVML=driver smi; t "no driver: what NVIDIA says, why, and its exit code" eval '[ $rc = 9 ] && has "NVIDIA-SMI has failed because it couldn'"'"'t communicate with the NVIDIA driver." && has "the reason, from the library"'
FAKE_NVML=version smi -L; t "NVML's own reason" eval '[ $rc = 18 ] && has "Failed to initialize NVML: Driver/library version mismatch"'
FAKE_NVML=none smi; t "no card" eval '[ $rc = 6 ] && has "No devices were found"'
smi -i 3 --query-gpu=name --format=csv; t "a card that is not there" eval '[ $rc = 6 ] && has "No devices were found"'
smi --query-gpu=name,no.such --format=csv; t "a field that does not exist, by name" eval '[ $rc = 2 ] && has "Field \"no.such\" is not a valid field to query."'
smi --query-gpu=name; t "the format has to be said, as in NVIDIA's" [ $rc = 2 ]
smi --query-gpu=name --format=xml; t "and it is csv" [ $rc = 2 ]
for o in "-pl 120" "-c 0" "-pm 1" "--gpu-reset" "--power-limit=120" "-lgc 210"; do smi $o; t "$o: it does not change the card, and says so" eval '[ $rc = 4 ] && has "only reads"'; done
smi --nothing; t "an option that does not exist" eval '[ $rc = 2 ] && has "--nothing"'
smi -q -x; t "XML is not there, and it says so" eval '[ $rc = 2 ] && has "-x"'
# --cuda-check, with a stand-in for libcuda whose step FAKE_CUDA fails
cat > "$T/cuda.c" <<'C'
#include <stdlib.h>
#include <string.h>
static unsigned mem[1 << 18];
static int r(const char *n) { const char *e = getenv("FAKE_CUDA"); return e && !strcmp(e, n) ? 304 : 0; }
int cuInit(unsigned f) { return f ? 1 : r("init"); }
int cuDeviceGetCount(int *n) { *n = r("none") ? 0 : 1; return 0; }
int cuDeviceGet(int *d, int i) { *d = i; return 0; }
int cuDeviceGetAttribute(int *v, int a, int d) { (void)d; *v = a == 75 ? 8 : 9; return 0; }
int cuDevicePrimaryCtxRetain(void **c, int d) { (void)d; *c = mem; return r("context"); }
int cuCtxPushCurrent_v2(void *c) { return c != mem; }
int cuMemAlloc_v2(unsigned long long *p, size_t n) { *p = (size_t)mem; return n != sizeof mem; }
int cuMemsetD32_v2(unsigned long long p, unsigned v, size_t n) { if (!r("memory")) for (size_t i = 0; i < n; i++) ((unsigned *)(size_t)p)[i] = v; return 0; }
int cuMemcpyDtoH_v2(void *o, unsigned long long p, size_t n) { memcpy(o, (void *)(size_t)p, n); return 0; }
int cuMemFree_v2(unsigned long long p) { return p != (size_t)mem; }
int cuDevicePrimaryCtxRelease_v2(int d) { return d; }
C
"${C[@]}" -shared -fPIC "$T/cuda.c" -o "$T/libfakecuda.so" || exit 1
smi --cuda-check; t "--cuda-check without CUDA" eval '[ $rc = 1 ] && has "CUDA_CHECK FAIL the library does not open"'
D=(-DCUDA_LIBRARY=\"$T/libfakecuda.so\"); compila || exit 1
smi --cuda-check; t "--cuda-check: CUDA starts" eval '[ $rc = 0 ] && has "CUDA_CHECK PASS 1 card(s), sm_89"'
FAKE_CUDA=context smi --cuda-check; t "a card with no context: the step and its error" eval '[ $rc = 1 ] && has "CUDA_CHECK cuInit 0" && has "CUDA_CHECK FAIL cuDevicePrimaryCtxRetain, CUDA error 304"'
FAKE_CUDA=none smi --cuda-check; t "no card for CUDA" eval '[ $rc = 1 ] && has "CUDA_CHECK FAIL no card"'
FAKE_CUDA=memory smi --cuda-check; t "memory the card did not write" eval '[ $rc = 1 ] && has "CUDA_CHECK FAIL the memory reads back"'
[ $fails = 0 ] && { echo "NVIDIA_SMI PASS $n checks"; exit 0; }
echo "NVIDIA_SMI FAIL $fails of $n"; exit 1
