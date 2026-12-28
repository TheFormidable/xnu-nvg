#!/bin/sh
# NVGAccelerator host tests: the A0 core, and the A4 selector counter of the kext, under ASan and UBSan (and TSan).
# usage: kernel/accel/host/run_host.sh [out-dir]
set -eu
A=$(cd "$(dirname "$0")/.." && pwd)
O=${1:-${TMPDIR:-/tmp}/nvga-host}; mkdir -p "$O"
# no merge left half done: a conflict marker in any source fails here, before a build on the Mac does
if grep -rnE '^(<<<<<<<|>>>>>>>) ' "$A" --include='*.[ch]' --include='*.cpp' --include='*.inc' --include='*.sh' --include='*.py' --include='*.md'; then
    echo "conflict markers left in kernel/accel"; exit 1
fi
CC=${CC:-cc}
FLAGS="-std=c11 -Wall -Wextra -Wpedantic -Wconversion -Wno-sign-conversion -Werror -g -O1"
SAN="-fsanitize=address,undefined -fno-sanitize-recover=all"
$CC $FLAGS $SAN -I "$A/include" -I "$A/src" "$A/src/nvga_core.c" "$A/host/test_nvga_core.c" -o "$O/test_nvga_core"
# The same RM version parser used by NVGA and NVGAControl, with valid .70/.85 releases and malformed inputs.
$CC $FLAGS $SAN -I "$A/include" "$A/host/test_nvga_version.c" -o "$O/test_nvga_version"
"$O/test_nvga_version"
"$O/test_nvga_core"
# P5: the family's events over the writers' semaphores (kext/nvga_event_core.c): mirrors, pairs, wrap, abandon, unbind
$CC $FLAGS $SAN -I "$A/kext" "$A/kext/nvga_event_core.c" "$A/host/test_nvga_event.c" -o "$O/test_nvga_event"
"$O/test_nvga_event"
# the surfaces not to wire for writing again for a while (kext/nvga_ro_memo.h)
$CC $FLAGS $SAN -I "$A/kext" "$A/host/test_nvga_ro_memo.c" -o "$O/test_nvga_ro_memo"
"$O/test_nvga_ro_memo"
# the display pipe's transaction record for a new transaction (kext/nvga_ps_slot.h)
$CC $FLAGS $SAN -I "$A/kext" "$A/host/test_nvga_ps_slot.c" -o "$O/test_nvga_ps_slot"
"$O/test_nvga_ps_slot"
# A5: the display side over the core (kext/nvga_present_core.c): formats, scan-out memory, free order, semaphore imports
$CC $FLAGS $SAN -I "$A/include" -I "$A/src" -I "$A/kext" "$A/src/nvga_core.c" "$A/kext/nvga_present_core.c" "$A/host/test_nvga_present.c" -o "$O/test_nvga_present"
"$O/test_nvga_present"
# P7: WindowServer's legacy blit rectangles in plane bytes (kext/nvga_wsurf_plan.h), also as C++ as the kext includes it
$CC $FLAGS $SAN -I "$A/kext" "$A/host/test_nvga_wsurf_plan.c" -o "$O/test_nvga_wsurf_plan"
"$O/test_nvga_wsurf_plan" > "$O/test_nvga_wsurf_plan.txt" || { cat "$O/test_nvga_wsurf_plan.txt"; exit 1; }
tail -n 1 "$O/test_nvga_wsurf_plan.txt"
printf '#include "nvga_wsurf_plan.h"\nint main(void) { return 0; }\n' > "$O/wsurf_plan.cpp"
${CXX:-clang++} -std=c++17 -Wall -Wextra -Werror -Wconversion -I "$A/kext" -fsyntax-only "$O/wsurf_plan.cpp"
# Safari's GPU-process sandbox: the method numbers we send pass its filter (NVGA_SEL_HOLD_SANDBOX)
$CC $FLAGS $SAN -I "$A/include" "$A/host/test_nvga_sandbox_sel.c" -o "$O/test_nvga_sandbox_sel"
"$O/test_nvga_sandbox_sel"
# A4: the user client selector counter of the kext (kext/nvga_selstat.h), with threads
$CC $FLAGS $SAN -pthread -I "$A/kext" "$A/host/test_nvga_selstat.c" -o "$O/test_nvga_selstat"
"$O/test_nvga_selstat"
$CC $FLAGS -fsanitize=thread -pthread -I "$A/kext" "$A/host/test_nvga_selstat.c" -o "$O/test_nvga_selstat_tsan"
"$O/test_nvga_selstat_tsan"
# The local page-off copy timeline also used by NVGAccelerator, enumerating short event orders under the sanitizers.
FF="-std=c11 -Wall -Wextra -Werror -g -O1"
$CC $FF $SAN -I "$A/kext" "$A/host/test_pageoff_timeline.c" -o "$O/test_pageoff_timeline"
"$O/test_pageoff_timeline" > "$O/test_pageoff_timeline.txt" || { cat "$O/test_pageoff_timeline.txt"; exit 1; }
tail -n 1 "$O/test_pageoff_timeline.txt"
# Reference-only plane-range probes: the production plane and range path is implemented in nvga_core.c.
$CC $FF $SAN -I "$A/include" -I "$A/reuse" "$A/host/reuse/test_plane_range.c" -o "$O/test_plane_range"
"$O/test_plane_range" > "$O/test_plane_range.txt" || { cat "$O/test_plane_range.txt"; exit 1; }
tail -n 1 "$O/test_plane_range.txt"
${CXX:-clang++} -x c++ -std=c++17 -Wall -Wextra -Werror -g -O1 -I "$A/include" -I "$A/reuse" "$A/host/reuse/test_plane_range.c" -o "$O/test_plane_range_cpp"
"$O/test_plane_range_cpp" > "$O/test_plane_range_cpp.txt" || { cat "$O/test_plane_range_cpp.txt"; exit 1; }
tail -n 1 "$O/test_plane_range_cpp.txt"
# A6: the layout guard (kext/nvga_layout.h) on the generated rows, with sizes that differ; and the reference driver's pure layout
# comparisons it is built on (reuse/nvrm_layout_pure.h, with the reference driver's own test)
XX=${CXX:-c++}
$XX -std=c++17 -Wall -Wextra -Werror -g -O1 $SAN -I "$A/reuse" "$A/host/reuse/test_layout_pure.cpp" -o "$O/test_layout_pure"
"$O/test_layout_pure" > "$O/test_layout_pure.txt" || { cat "$O/test_layout_pure.txt"; exit 1; }
tail -n 1 "$O/test_layout_pure.txt"
$XX -std=c++17 -Wall -Wextra -Werror -Wno-overloaded-virtual -g -O1 $SAN -I "$A/kext" "$A/host/test_nvga_layout.cpp" -o "$O/test_nvga_layout"
"$O/test_nvga_layout" > "$O/test_nvga_layout.txt" || { cat "$O/test_nvga_layout.txt"; exit 1; }
tail -n 1 "$O/test_nvga_layout.txt"
# A4 increment 2b (IOSurface device cache): the family lock's owner with its pin (kext/nvga_lock_owner.h), with
# threads and under TSan, and the pure page-off decision with its bounded waits (kext/nvga_cache_model.h) on a
# scripted clock; both headers also compile as C++, as the kext includes them
$CC $FLAGS $SAN -pthread -I "$A/kext" "$A/host/test_lock_owner.c" -o "$O/test_lock_owner"
"$O/test_lock_owner"
$CC $FLAGS -fsanitize=thread -pthread -I "$A/kext" "$A/host/test_lock_owner.c" -o "$O/test_lock_owner_tsan"
"$O/test_lock_owner_tsan"
$CC $FLAGS $SAN -I "$A/kext" "$A/host/test_cache_model.c" -o "$O/test_cache_model"
"$O/test_cache_model"
printf '#include "nvga_lock_owner.h"\n#include "nvga_cache_model.h"\nint main(void) { return 0; }\n' > "$O/cache_headers.cpp"
${CXX:-clang++} -std=c++17 -Wall -Wextra -Werror -Wconversion -I "$A/kext" -fsyntax-only "$O/cache_headers.cpp"
echo "cache headers as C++: PASS"
# A8 (2508c38b:docs/historico/diseno/NVGA-A8-sala-limpia.md): the copy path's checks and pixel rules (kext/nvga_fam_pixconv.c), every half float
# and channel value against a reference, both scan-out layouts, padding and unaligned mappings
$CC $FLAGS $SAN -I "$A/include" -I "$A/src" -I "$A/kext" "$A/kext/nvga_fam_pixconv.c" "$A/host/test_nvga_fam_pixconv.c" -o "$O/test_nvga_fam_pixconv"
"$O/test_nvga_fam_pixconv"
# A8: a resource's level offsets and a legacy surface's buffer shape (kext/nvga_fam_geom.c)
$CC $FLAGS $SAN -I "$A/kext" "$A/kext/nvga_fam_geom.c" "$A/host/test_nvga_fam_geom.c" -o "$O/test_nvga_fam_geom"
"$O/test_nvga_fam_geom"
# A8: RM clients through the accelerator (kext/nvga_fam_rmc.c): order and results of spec 02, carriers, close, threads
$CC $FLAGS $SAN -pthread -I "$A/include" -I "$A/kext" "$A/kext/nvga_fam_rmc.c" "$A/host/test_nvga_fam_rmc.c" -o "$O/test_nvga_fam_rmc"
"$O/test_nvga_fam_rmc"
$CC $FLAGS -fsanitize=thread -pthread -I "$A/include" -I "$A/kext" "$A/kext/nvga_fam_rmc.c" "$A/host/test_nvga_fam_rmc.c" -o "$O/test_nvga_fam_rmc_tsan"
"$O/test_nvga_fam_rmc_tsan"
# A8 (§11): PerformanceStatistics from the RM's raw answers (kext/nvga_fam_perf_core.c): sensor choice, ranges, the
# utilization ring and its age, VRAM, keys withdrawn instead of made up
$CC $FLAGS $SAN -I "$A/kext" "$A/kext/nvga_fam_perf_core.c" "$A/host/test_nvga_fam_perf.c" -o "$O/test_nvga_fam_perf"
"$O/test_nvga_fam_perf"
# 0.6.46: gamma by the pipe (kext/nvga_gamma_core.c): the AGDC gamma entry and the float table to the 16-bit LUT
$CC $FLAGS $SAN -I "$A/kext" "$A/kext/nvga_gamma_core.c" "$A/host/test_nvga_gamma.c" -o "$O/test_nvga_gamma"
"$O/test_nvga_gamma"
printf '#include "nvga_gamma_core.h"\nint main(void) { return 0; }\n' > "$O/gamma_core.cpp"
${CXX:-clang++} -std=c++17 -Wall -Wextra -Werror -Wconversion -I "$A/kext" -fsyntax-only "$O/gamma_core.cpp"
# A8 (spec 08 §1-§3): late registration of framebuffers (kext/nvga_fam_fbreg_core.c): the head table, the walk and its
# stops, giving the count back after a NULL pipe, the arming levels; the header also as C++, as the kext includes it
$CC $FLAGS $SAN -I "$A/kext" "$A/kext/nvga_fam_fbreg_core.c" "$A/host/test_nvga_fam_fbreg.c" -o "$O/test_nvga_fam_fbreg"
"$O/test_nvga_fam_fbreg"
printf '#include "nvga_fam_fbreg_core.h"\nint main(void) { return 0; }\n' > "$O/fbreg_core.cpp"
${CXX:-clang++} -std=c++17 -Wall -Wextra -Werror -Wconversion -I "$A/kext" -fsyntax-only "$O/fbreg_core.cpp"
