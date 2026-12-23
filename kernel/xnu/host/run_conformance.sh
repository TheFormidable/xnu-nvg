#!/usr/bin/env bash
# D-K14: build the NVIDIA side of the XNU layer for the host with the RM's own defines and includes, link it with
# the pthread stand-in for nvxnu_kpi.h, and run the conformance test under ASan and UBSan.
# usage: run_conformance.sh <ogkm-tree> <k0c-out> <out> <firmware-profile.h> <driver-version>
set -euo pipefail
T=$(cd "$1" && pwd); K=$(cd "$2" && pwd); mkdir -p "$3"; O=$(cd "$3" && pwd)
FW_PROFILE=$(cd "$(dirname "$4")" && pwd)/$(basename "$4")
VER=$5
[ -s "$FW_PROFILE" ] || { echo "missing generated firmware profile: $FW_PROFILE" >&2; exit 2; }
case "$VER" in 620.70.06|620.85.02) ;; *) echo "unsupported driver version: $VER" >&2; exit 2;; esac
FW_PROFILE_DIR=$(dirname "$FW_PROFILE")
X=$(cd "$(dirname "$0")/.." && pwd)
CC=${CC:-gcc}  # the compiler NVIDIA builds this code with on Linux; its ASan runtime is the one usually installed
host_flags() {  # keep the RM's defines, includes, forced includes, language and warnings; drop kernel codegen flags
  grep -F " -c $1 " "$K/compile-lines.txt" | head -1 | sed -E 's/^__CC__ //; s/ -c [^ ]+\.c .*//' \
    | python3 -c '
import shlex, sys
a = shlex.split(sys.stdin.read()); out = []; i = 0
while i < len(a):
    x = a[i]
    if x in ("-I", "-include"):
        out += [x, a[i + 1]]; i += 2; continue
    if x.startswith(("-D", "-I", "--std", "-W")) or x in ("-fno-strict-aliasing", "-fno-common", "-ffreestanding"):
        out.append(x)
    i += 1
print(" ".join(shlex.quote(x) for x in out))'
}
OSF=$(host_flags arch/nvalloc/unix/src/os.c)
SAN="-fsanitize=address,undefined -fno-sanitize-recover=all -g -O1"
cd "$T/src/nvidia"
objs=()
for f in "$X"/src/nvxnu_mem.c "$X"/src/nvxnu_sync.c "$X"/src/nvxnu_time.c "$X"/src/nvxnu_cpu.c "$X"/src/nvxnu_log.c "$X"/src/nvxnu_process.c "$X"/src/nvxnu_registry.c "$X"/src/nvxnu_state.c "$X"/src/nvxnu_pci.c "$X"/src/nvxnu_workq.c "$X"/src/nvxnu_platform.c "$X"/src/nvxnu_firmware.c "$X"/src/nvxnu_caps.c "$X"/src/nvxnu_absent.c "$X"/src/nvxnu_vm.c "$X"/src/nvxnu_device.c "$X"/src/nvxnu_rmt.c "$X"/src/nvxnu_modeset.c "$X"/src/nvxnu_ddc.c \
         "$X"/gen/nvxnu_stubs_os.c "$X"/host/test_conformance.c "$X"/host/test_device.c "$X"/host/test_rmt.c "$X"/host/test_modeset.c "$X"/host/test_ddc.c; do
  o="$O/$(basename "$f" .c).o"
  eval "$CC $SAN -DNV_UNIX $OSF -I $T -I $X/include -I $X/src -I $FW_PROFILE_DIR -DNVXNU_FW_VERSION=\\\"$VER\\\" -Wno-unused-command-line-argument -Werror -c $f -o $o"
  objs+=("$o")
done
$CC $SAN -Wall -Werror -I "$X/include" -c "$X/host/nvxnu_kpi_host.c" -o "$O/nvxnu_kpi_host.o"
$CC $SAN -o "$O/test_conformance" "${objs[@]}" "$O/nvxnu_kpi_host.o" -lpthread
"$O/test_conformance"
# audit 15-dic R3/R4: kernel log pacing and Xid counting (pure header)
$CC $SAN -std=c11 -Wall -Wextra -Werror "$X/host/test_lograte.c" -o "$O/test_lograte"
$CC $SAN -std=c11 -Wall -Wextra -Werror -I "$X/include" "$X/host/test_dma_fill.c" -o "$O/test_dma_fill"
"$O/test_dma_fill"
"$O/test_lograte"
# K-UVM U3: the XnuNvgUVM connection contract (no NVIDIA header, no GPU)
$CC $SAN -std=c11 -Wall -Wextra -Werror -I "$X/include" "$X/src/nvxnu_uvm_conn.c" "$X/host/test_uvm_conn.c" -o "$O/test_uvm_conn"
"$O/test_uvm_conn"
# NVGA A8 §8.1: XnuNvgRM's "nvgRmNewClient" decision (no NVIDIA header, no IOKit)
$CC $SAN -std=c11 -Wall -Wextra -Werror -I "$X/include" "$X/src/nvxnu_rmt_new.c" "$X/host/test_rmt_new.c" -o "$O/test_rmt_new"
"$O/test_rmt_new"
# NVGRM: page attribute table verdict (nvxnu_pat.h), pure
$CC $SAN -std=c11 -Wall -Wextra -Werror -pedantic -I "$X/include" "$X/host/test_pat.c" -o "$O/test_pat"
"$O/test_pat"
# NVGRM: PCIe link / ASPM / BAR sizing / runtime D3 (nvxnu_pcie.h, nvxnu_rtd3.h), pure
$CC $SAN -std=c11 -Wall -Wextra -Werror -pedantic -I "$X/include" "$X/host/test_pcie.c" -o "$O/test_pcie"
"$O/test_pcie"
# NVGRM: where BAR1 goes without xnvgbar1 (nvxnu_bar1_auto.h), pure
$CC $SAN -std=c11 -Wall -Wextra -Werror -pedantic -I "$X/include" "$X/host/test_bar1_auto.c" -o "$O/test_bar1_auto"
"$O/test_bar1_auto"
