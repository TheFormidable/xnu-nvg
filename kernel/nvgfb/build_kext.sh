#!/usr/bin/env bash
# Builds NVGFramebuffer.kext on the Mac (Kernel.framework from the SDK). Compiles and links only: nothing is
# installed or loaded. Two builds, never mixed:
#   target: provider NVGDisplayDevice, official nvkms-kapi.h, links against NVGDisplay at load
#   bridge: provider NVRMDisplay (fork's NVRM), fork-patched header copy, for the USB validation entry only
# usage: build_kext.sh target|bridge <ogkm-620.70.06 tree> <out> [nullmoth fork tree (bridge)]
set -euo pipefail
V=$1; T=$(cd "$2" && pwd); mkdir -p "$3"; O=$(cd "$3" && pwd)
X=$(cd "$(dirname "$0")" && pwd)
[ "$(uname -s)" = Darwin ] || { echo "build_kext.sh: macOS only (the host tests run anywhere: host/run_host_tests.sh)"; exit 2; }
VERSION=0.1.0
case "$V" in
  target) ID=com.theformidable.xnu-nvg.NVGFramebuffer; PROVIDER=NVGDisplayDevice; PROBE=1000; ABI=0
          KAPI="$T/src/nvidia-modeset/kapi/interface"
          EXTRA=$'\t\t<key>com.theformidable.xnu-nvg.NVGDisplay</key>\n\t\t<string>620.70.06</string>\n' ;;
  bridge) [ $# -ge 4 ] || { echo "bridge needs the fork tree"; exit 2; }
          ID=com.theformidable.xnu-nvg.NVGFramebufferBridge; PROVIDER=NVRMDisplay; PROBE=900; ABI=1
          KAPI=$(bash "$X/host/prep_fork_header.sh" "$T" "$4" "$O/forkabi"); EXTRA="" ;;
  *) echo "usage: build_kext.sh target|bridge ..."; exit 2 ;;
esac
KH="$(xcrun --show-sdk-path)/System/Library/Frameworks/Kernel.framework/Headers"
NVI=(-isystem "$KAPI" -isystem "$T/src/nvidia-modeset/interface" -isystem "$T/src/common/inc"
     -isystem "$T/src/common/sdk/nvidia/inc" -isystem "$T/kernel-open/common/inc"
     -isystem "$T/src/common/unix/common/inc" -isystem "$T/src/common/shared/inc")
COMMON=(-arch x86_64 -mmacosx-version-min=13.0 -mkernel -DKERNEL -DNVGFB_KAPI_ABI_NULLMOTH=$ABI
        -isystem "$KH" -I "$X/include" "${NVI[@]}" -Wall -Werror -Wno-unused-command-line-argument)
mkdir -p "$O/obj-$V"
xcrun clang "${COMMON[@]}" -std=gnu11 -c "$X/src/nvgfb_core.c" -o "$O/obj-$V/nvgfb_core.o"
xcrun clang "${COMMON[@]}" -std=gnu11 -DNVGFB_BUNDLE_ID="$ID" -DNVGFB_VERSION="\"$VERSION\"" \
    -c "$X/src/nvgfb_kmod.c" -o "$O/obj-$V/nvgfb_kmod.o"
xcrun clang++ "${COMMON[@]}" -std=gnu++17 -fno-rtti -fno-exceptions -fapple-kext \
    -c "$X/src/NVGFramebuffer.cpp" -o "$O/obj-$V/NVGFramebuffer.o"
KN=NVGFramebuffer; [ "$V" = bridge ] && KN=NVGFramebufferBridge
B="$O/$V/$KN.kext/Contents"
mkdir -p "$B/MacOS"
xcrun clang++ -arch x86_64 -mmacosx-version-min=13.0 -nostdlib -Xlinker -kext -lkmod -lkmodc++ -lcc_kext \
    "$O/obj-$V"/*.o -o "$B/MacOS/NVGFramebuffer"
python3 -I - "$X/kext/Info.plist.in" "$B/Info.plist" "$ID" "$VERSION" "$PROVIDER" "$PROBE" "$EXTRA" <<'PY'
import sys
src, dst, bid, ver, prov, probe, extra = sys.argv[1:8]
s = open(src).read()
for k, v in (('@BUNDLE_ID@', bid), ('@VERSION@', ver), ('@PROVIDER@', prov), ('@PROBE@', probe), ('@EXTRA_LIBS@', extra)):
    s = s.replace(k, v)
open(dst, 'w').write(s)
PY
plutil -lint "$B/Info.plist"
xcrun nm -u "$B/MacOS/NVGFramebuffer" | sort > "$O/$V/undefined.txt"
echo "NVGFB $V built: $B ($(wc -l < "$O/$V/undefined.txt") undefined symbols, listed in $O/$V/undefined.txt)"
