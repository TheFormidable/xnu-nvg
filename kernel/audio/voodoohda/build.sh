#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-only
# build.sh OUT: VoodooHDA.kext (CloverHackyColor/VoodooHDA, BSD-2-Clause, with Apple IOAudioFamily
# under the APSL; AVISOS.txt) from a pinned commit, matching ONLY NVIDIA
# HD Audio functions (HDMI/DisplayPort audio): onboard audio stays with whatever drives it. It carries its own
# IOAudioFamily code path, so it does not need Apple's AppleHDA (gone in macOS 26). MSI off: an NVIDIA audio function
# with MSI panicked this Mac (Local APIC receive accept error). Leaves OUT/VoodooHDA.kext, LICENSE and SHA256SUMS.
set -euo pipefail
H=$(cd "$(dirname "$0")" && pwd); X=$(cd "$H/../../.." && pwd)
OUT=${1:?uso: build.sh OUT}; mkdir -p "$OUT"; OUT=$(cd "$OUT" && pwd)
V=$X/vendor-local; mkdir -p "$V"
get() {  # DIR URL COMMIT
  [ -d "$1/.git" ] || git init -q "$1"
  [ "$(git -C "$1" rev-parse -q --verify HEAD 2>/dev/null)" = "$3" ] || { git -C "$1" fetch -q --depth 1 "$2" "$3" && git -C "$1" checkout -qf "$3"; }
}
get "$V/VoodooHDA" https://github.com/CloverHackyColor/VoodooHDA d9e642d033812f2200050d5a67a940e3285bd415
get "$V/MacKernelSDK" https://github.com/acidanthera/MacKernelSDK 3f750085caa17ec3a7880f11c11bf4f48cd6a164
B=$(mktemp -d); trap 'rm -rf "$B"' EXIT
# VoodooHDA carries its own IOAudioFamily, but some files include it as <IOKit/audio/...>, which finds the SDK's
# headers: two IOAudioEngine layouts in one kext (slots 15 and 16 stay unresolved and it cannot link). One layout: its own.
mkdir -p "$B/own/IOKit/audio"; cp "$V/VoodooHDA/tranc/IOAudioFamily/"*.h "$B/own/IOKit/audio/"
xcodebuild -project "$V/VoodooHDA/tranc/VoodooHDA_BL.xcodeproj" -alltargets -configuration Release ARCHS=x86_64 \
  "HEADER_SEARCH_PATHS=$B/own $V/MacKernelSDK/Headers" CODE_SIGNING_ALLOWED=NO SYMROOT="$B" OBJROOT="$B/obj" > "$OUT/xcodebuild.log" 2>&1 || { tail -40 "$OUT/xcodebuild.log"; exit 1; }
K=$(find "$B" -maxdepth 3 -name 'VoodooHDA*.kext' -type d | head -1); [ -n "$K" ] || { echo "sin kext"; exit 1; }
rm -rf "$OUT/VoodooHDA.kext"; cp -R "$K" "$OUT/VoodooHDA.kext"
P=$OUT/VoodooHDA.kext/Contents/Info.plist; PB=/usr/libexec/PlistBuddy
$PB -c 'Delete :IOKitPersonalities' -c 'Add :IOKitPersonalities dict' -c "Merge $H/personality.plist :IOKitPersonalities" "$P"
# APSL 2.0 2.3: the executable itself says where its source is
$PB -c 'Delete :NSHumanReadableCopyright' "$P" 2>/dev/null || true
$PB -c 'Add :NSHumanReadableCopyright string VoodooHDA (BSD) with Apple IOAudioFamily (APSL). Source: github.com/CloverHackyColor/VoodooHDA commit d9e642d033812f2200050d5a67a940e3285bd415' "$P"
plutil -lint "$P" >/dev/null
cat "$H/AVISOS.txt" "$V/VoodooHDA/LICENSE" "$V/VoodooHDA/tranc/License.h" "$X/LICENSES/APSL-2.0.txt" "$X/LICENSES/AppleALC-BSD-3-Clause.txt" > "$OUT/LICENSE"
(cd "$OUT" && find VoodooHDA.kext -type f | LC_ALL=C sort | while read -r f; do shasum -a 256 "$f"; done > SHA256SUMS)
E=$($PB -c 'Print :CFBundleExecutable' "$P"); file "$OUT/VoodooHDA.kext/Contents/MacOS/$E"
echo "VOODOOHDA PASS $E $($PB -c 'Print :CFBundleIdentifier' "$P")"
