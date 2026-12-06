#!/usr/bin/env bash
# Builds NVGFramebuffer.kext on the Mac (Kernel.framework from the SDK). Compiles and links only: nothing is
# installed or loaded. Two builds, never mixed:
#   target: provider NVGDisplayDevice, official nvkms-kapi.h, NVGDisplay's entry points from the nub (no link)
#   bridge: provider NVRMDisplay (fork's NVRM), fork-patched header copy, for the USB validation entry only
# usage: build_kext.sh target|bridge <ogkm-620.70.06 tree> <out> [nullmoth fork tree (bridge)]
set -euo pipefail
V=$1; T=$(cd "$2" && pwd); mkdir -p "$3"; O=$(cd "$3" && pwd)
X=$(cd "$(dirname "$0")" && pwd)
[ "$(uname -s)" = Darwin ] || { echo "build_kext.sh: macOS only (the host tests run anywhere: host/run_host_tests.sh)"; exit 2; }
VERSION=0.1.2
case "$V" in
  target) ID=com.theformidable.xnu-nvg.NVGFramebuffer; PROVIDER=NVGDisplayDevice; PROBE=1000; ABI=0
          KAPI="$T/src/nvidia-modeset/kapi/interface"; EXTRA=""
          # K1 boot only (-nvoff xnvg=1 nvgfb=1): keeps the fork's NVRMBootFB off the card; see NVGFramebufferClaim
          PERS=$'\t\t<key>NVGFramebufferClaim</key>\n\t\t<dict>\n'
          PERS+=$'\t\t\t<key>CFBundleIdentifier</key>\n\t\t\t<string>com.theformidable.xnu-nvg.NVGFramebuffer</string>\n'
          PERS+=$'\t\t\t<key>IOClass</key>\n\t\t\t<string>NVGFramebufferClaim</string>\n'
          PERS+=$'\t\t\t<key>IOProviderClass</key>\n\t\t\t<string>IOPCIDevice</string>\n'
          PERS+=$'\t\t\t<key>IOPCIPrimaryMatch</key>\n\t\t\t<string>0x000010de&amp;0x0000ffff</string>\n'
          PERS+=$'\t\t\t<key>IOPCIClassMatch</key>\n\t\t\t<string>0x03000000&amp;0xff000000</string>\n'
          PERS+=$'\t\t\t<key>IOMatchCategory</key>\n\t\t\t<string>IOFramebuffer</string>\n'
          PERS+=$'\t\t\t<key>IOProbeScore</key>\n\t\t\t<integer>35000</integer>\n\t\t</dict>\n' ;;
  bridge) [ $# -ge 4 ] || { echo "bridge needs the fork tree"; exit 2; }
          ID=com.theformidable.xnu-nvg.NVGFramebufferBridge; PROVIDER=NVRMDisplay; PROBE=900; ABI=1
          KAPI=$(bash "$X/host/prep_fork_header.sh" "$T" "$4" "$O/forkabi"); EXTRA=""; PERS="" ;;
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
python3 -I - "$X/kext/Info.plist.in" "$B/Info.plist" "$ID" "$VERSION" "$PROVIDER" "$PROBE" "$EXTRA" "$PERS" <<'PY'
import sys
src, dst, bid, ver, prov, probe, extra, pers = sys.argv[1:9]
s = open(src).read()
for k, v in (('@BUNDLE_ID@', bid), ('@VERSION@', ver), ('@PROVIDER@', prov), ('@PROBE@', probe), ('@EXTRA_LIBS@', extra), ('@EXTRA_PERSONALITIES@', pers)):
    s = s.replace(k, v)
open(dst, 'w').write(s)
PY
plutil -lint "$B/Info.plist"
xcrun nm -u "$B/MacOS/NVGFramebuffer" | sort > "$O/$V/undefined.txt"
echo "NVGFB $V built: $B ($(wc -l < "$O/$V/undefined.txt") undefined symbols, listed in $O/$V/undefined.txt)"
# The auxiliary collection binds only against the kexts OSBundleLibraries names, and refuses private KPIs
# (2026-12-04: _thread_call_cancel_wait from com.apple.kpi.private passed nm and failed at aux_nvgfb.sh check).
# kmutil names the bundle that resolves the undefined symbols: any bundle beyond OSBundleLibraries fails the build.
DECL=$(/usr/libexec/PlistBuddy -c "Print :OSBundleLibraries" "$B/Info.plist" | grep -oE 'com\.[A-Za-z0-9._-]+' | sort -u || true)
if kmutil libraries -p "${B%/Contents}" --undef-symbols > "$O/$V/libraries.txt" 2>&1; then
  # one line per symbol, ending "in /path/to/binary" inside the kext that exports it: path -> enclosing .kext -> id
  USED=""
  for k in $(sed -nE 's#.* in (/.*\.kext)(/.*)?$#\1#p' "$O/$V/libraries.txt" | sort -u); do
    pl="$k/Contents/Info.plist"; [ -f "$pl" ] || pl="$k/Info.plist"
    id=$(/usr/libexec/PlistBuddy -c "Print :CFBundleIdentifier" "$pl" 2>/dev/null || echo "?$k")
    USED="$USED$id"$'\n'
  done
  USED=$(printf '%s' "$USED" | sort -u)
  if [ -z "$USED" ]; then
    echo "NVGFB $V: no 'in /...kext' line in kmutil's output; library check skipped (see $O/$V/libraries.txt)"
  else
    EXTRA=$(comm -13 <(printf '%s\n' "$DECL") <(printf '%s\n' "$USED") || true)
    if [ -n "$EXTRA" ]; then
      echo "NVGFB $V: symbols resolved by bundles not in OSBundleLibraries (the auxiliary collection will refuse them):"
      printf '  %s\n' $EXTRA; echo "  (details in $O/$V/libraries.txt)"; exit 1
    fi
    echo "NVGFB $V: every undefined symbol resolves in OSBundleLibraries: $(printf '%s ' $USED)"
  fi
else
  echo "NVGFB $V: kmutil libraries failed (see $O/$V/libraries.txt); library check skipped"
fi
