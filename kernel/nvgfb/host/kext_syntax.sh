#!/usr/bin/env bash
# Syntax and type check of NVGFramebuffer.cpp on Linux (no macOS SDK): clang -fsyntax-only against xnu's and
# IOGraphics' public sources, with empty stand-ins for the headers those trees generate at build time (MIG, iig,
# bsm). It catches compile errors in the cloud before the Mac builds the kext; it is not a build and links nothing.
# usage: kext_syntax.sh <xnu src> <IOGraphics src> <selected supported OGKM tree>
set -euo pipefail
X=$(cd "$1" && pwd); G=$(cd "$2"/IOGraphicsFamily && pwd); T=$(cd "$3" && pwd)
NVERSION=$(sed -n 's/^NVIDIA_VERSION *= *//p' "$T/version.mk")
case "$NVERSION" in 620.70.06|620.85.02) ;; *) echo "unsupported NVIDIA KAPI version: $NVERSION" >&2; exit 2;; esac
KAPI_VERSION_DEFINE="-DNVGFB_KAPI_VERSION=\"$NVERSION\""
D=$(cd "$(dirname "$0")/.." && pwd)
S=$(mktemp -d); trap 'rm -rf "$S"' EXIT
mkdir -p "$S/mach" "$S/DriverKit" "$S/IOKit/hidsystem" "$S/bsm"
for h in $(grep -o '<mach/[a-z_]*\.h>' "$X/osfmk/mach/mach_interface.h" | tr -d '<>'); do
  [ -f "$X/osfmk/$h" ] || : > "$S/$h"
done
for c in OSObject IOMemoryDescriptor IOMemoryMap IOService IOUserClient IOBufferMemoryDescriptor IODispatchQueue \
         IOInterruptDispatchSource OSAction IODataQueueDispatchSource IOTimerDispatchSource IOEventSource \
         IODispatchSource IOUserServer IOWorkGroup IOEventLink; do
  printf '#define %s_Methods\n#define %s_KernelMethods\n' "$c" "$c"
done > "$S/DriverKit/OSObject.h"
: > "$S/DriverKit/IOService.h"; : > "$S/DriverKit/IOMemoryDescriptor.h"; : > "$S/DriverKit/IOMemoryMap.h"
printf '#pragma once\n#include <IOKit/graphics/IOGraphicsTypes.h>\n' > "$S/IOKit/hidsystem/IOHIDTypes.h"
cat > "$S/TargetConditionals.h" <<'EOF'
#pragma once
#define TARGET_OS_OSX 1
#define TARGET_OS_MAC 1
#define TARGET_OS_IPHONE 0
#define TARGET_OS_IOS 0
#define TARGET_OS_WATCH 0
#define TARGET_OS_TV 0
#define TARGET_OS_BRIDGE 0
#define TARGET_OS_SIMULATOR 0
#define TARGET_OS_EMBEDDED 0
#define TARGET_OS_DRIVERKIT 0
#define TARGET_CPU_X86_64 1
EOF
cat > "$S/bsm/audit.h" <<'EOF'
#pragma once
typedef unsigned int au_id_t; typedef int au_asid_t; typedef unsigned short au_event_t; typedef unsigned int au_class_t;
struct au_mask { unsigned int am_success, am_failure; }; typedef struct au_mask au_mask_t;
struct au_tid_addr { int at_port; unsigned int at_type; unsigned int at_addr[4]; }; typedef struct au_tid_addr au_tid_addr_t;
struct auditinfo_addr { au_id_t ai_auid; au_mask_t ai_mask; au_tid_addr_t ai_termid; au_asid_t ai_asid; unsigned long long ai_flags; };
typedef struct auditinfo_addr auditinfo_addr_t;
struct au_session { auditinfo_addr_t *as_aia_p; au_mask_t as_mask; };
EOF
NV="-isystem $T/src/nvidia-modeset/kapi/interface -isystem $T/src/nvidia-modeset/interface -isystem $T/src/common/inc
    -isystem $T/src/common/sdk/nvidia/inc -isystem $T/kernel-open/common/inc -isystem $T/src/common/unix/common/inc
    -isystem $T/src/common/shared/inc"
run() {
  clang++ -fsyntax-only -std=gnu++17 -target x86_64-apple-macos13 -nostdinc -nostdinc++ -DKERNEL -DAPPLE -DNeXT \
    "$KAPI_VERSION_DEFINE" -D__MACH30__ -fno-exceptions -fno-rtti -fapple-kext -Wall -Wno-unused-parameter "$@" -I "$D/include" -I "$D/../audio/include" -I "$S" \
    -I "$G" -I "$X/iokit" -I "$X/libkern" -I "$X/bsd" -I "$X/osfmk" -I "$X/osfmk/libsa" -I "$X/EXTERNAL_HEADERS" \
    -I "$X/pexpert" $NV "$D/src/NVGFramebuffer.cpp" 2>&1 | grep -E "NVGFramebuffer\.cpp|nvgfb_[a-z]*\.(h|inc)" || true
}
echo "== target (official header)"; out=$(run); echo "$out"
fail=0; echo "$out" | grep -q "error:" && fail=1
[ $fail = 0 ] && echo "kext syntax: OK" || { echo "kext syntax: FAILED"; exit 1; }
