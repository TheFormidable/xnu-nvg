#!/usr/bin/env bash
# Builds NVGFramebuffer.kext on the Mac (Kernel.framework from the SDK). Compiles and links only: nothing is
# installed or loaded. Only NVGDisplayDevice and the official NVIDIA KAPI are supported.
# usage: build_kext.sh target <selected OGKM 620.70.06 or 620.85.02 tree> <out>
set -euo pipefail
V=$1; T=$(cd "$2" && pwd); mkdir -p "$3"; O=$(cd "$3" && pwd)
X=$(cd "$(dirname "$0")" && pwd)
[ "$(uname -s)" = Darwin ] || { echo "build_kext.sh: macOS only (the host tests run anywhere: host/run_host_tests.sh)"; exit 2; }
VERSION=0.1.13
case "$V" in
  target) ID=com.theformidable.xnu-nvg.NVGFramebuffer; PROVIDER=NVGDisplayDevice; PROBE=1000
          KAPI="$T/src/nvidia-modeset/kapi/interface"; EXTRA=""
          # Independent K1 only (xnvg=1 nvgfb=1); see NVGFramebufferClaim.
          PERS=$'\t\t<key>NVGFramebufferClaim</key>\n\t\t<dict>\n'
          PERS+=$'\t\t\t<key>CFBundleIdentifier</key>\n\t\t\t<string>com.theformidable.xnu-nvg.NVGFramebuffer</string>\n'
          PERS+=$'\t\t\t<key>IOClass</key>\n\t\t\t<string>NVGFramebufferClaim</string>\n'
          PERS+=$'\t\t\t<key>IOProviderClass</key>\n\t\t\t<string>IOPCIDevice</string>\n'
          PERS+=$'\t\t\t<key>IOPCIPrimaryMatch</key>\n\t\t\t<string>0x000010de&amp;0x0000ffff</string>\n'
          PERS+=$'\t\t\t<key>IOPCIClassMatch</key>\n\t\t\t<string>0x03000000&amp;0xff000000</string>\n'
          PERS+=$'\t\t\t<key>IOMatchCategory</key>\n\t\t\t<string>IOFramebuffer</string>\n'
          PERS+=$'\t\t\t<key>IOProbeScore</key>\n\t\t\t<integer>35000</integer>\n\t\t</dict>\n' ;;
  *) echo "usage: build_kext.sh target ..."; exit 2 ;;
esac
NVERSION=$(sed -n 's/^NVIDIA_VERSION *= *//p' "$T/version.mk")
case "$NVERSION" in 620.70.06|620.85.02) ;; *) echo "unsupported NVIDIA KAPI tree version: $NVERSION"; exit 2;; esac
KH="$(xcrun --show-sdk-path)/System/Library/Frameworks/Kernel.framework/Headers"
NVI=(-isystem "$KAPI" -isystem "$T/src/nvidia-modeset/interface" -isystem "$T/src/common/inc"
     -isystem "$T/src/common/sdk/nvidia/inc" -isystem "$T/kernel-open/common/inc"
     -isystem "$T/src/common/unix/common/inc" -isystem "$T/src/common/shared/inc")
COMMON=(-arch x86_64 -mmacosx-version-min=13.0 -mkernel -DKERNEL
        "-DNVGFB_KAPI_VERSION=\"$NVERSION\""
        -isystem "$KH" -I "$X/include" -I "$X/../audio/include" "${NVI[@]}" -Wall -Werror -Wno-unused-command-line-argument)
mkdir -p "$O/obj-$V"
xcrun clang "${COMMON[@]}" -std=gnu11 -c "$X/src/nvgfb_core.c" -o "$O/obj-$V/nvgfb_core.o"
xcrun clang "${COMMON[@]}" -std=gnu11 -c "$X/src/nvgfb_gc.c" -o "$O/obj-$V/nvgfb_gc.o"
xcrun clang "${COMMON[@]}" -std=gnu11 -c "$X/src/nvgfb_hdr.c" -o "$O/obj-$V/nvgfb_hdr.o"
xcrun clang "${COMMON[@]}" -std=gnu11 -c "$X/../audio/src/nvgau_core.c" -o "$O/obj-$V/nvgau_core.o"
xcrun clang "${COMMON[@]}" -std=gnu11 -DNVGFB_BUNDLE_ID="$ID" -DNVGFB_VERSION="\"$VERSION\"" \
    -c "$X/src/nvgfb_kmod.c" -o "$O/obj-$V/nvgfb_kmod.o"
xcrun clang++ "${COMMON[@]}" -std=gnu++17 -fno-rtti -fno-exceptions -fapple-kext \
    -c "$X/src/NVGFramebuffer.cpp" -o "$O/obj-$V/NVGFramebuffer.o"
KN=NVGFramebuffer
B="$O/$V/$KN.kext/Contents"
mkdir -p "$B/MacOS"
xcrun clang++ -arch x86_64 -mmacosx-version-min=13.0 -nostdlib -Xlinker -kext -lkmod -lkmodc++ -lcc_kext \
    "$O/obj-$V"/*.o -o "$B/MacOS/NVGFramebuffer"
python3 -I - "$X/kext/Info.plist.in" "$B/Info.plist" "$ID" "$VERSION" "$PROVIDER" "$PROBE" "$EXTRA" "$PERS" "$NVERSION" <<'PY'
import sys
src, dst, bid, ver, prov, probe, extra, pers, nvidia_version = sys.argv[1:10]
s = open(src).read()
for k, v in (('@BUNDLE_ID@', bid), ('@VERSION@', ver), ('@NVIDIA_DRIVER_VERSION@', nvidia_version), ('@PROVIDER@', prov), ('@PROBE@', probe), ('@EXTRA_LIBS@', extra), ('@EXTRA_PERSONALITIES@', pers)):
    s = s.replace(k, v)
open(dst, 'w').write(s)
PY
plutil -lint "$B/Info.plist"
/usr/libexec/PlistBuddy -c "Print :NVGNvidiaDriverVersion" "$B/Info.plist" | grep -qx "$NVERSION" || { echo "NVGFramebuffer: driver version marker mismatch"; exit 1; }
xcrun nm -u "$B/MacOS/NVGFramebuffer" | sort > "$O/$V/undefined.txt"
echo "NVGFB $V built: $B ($(wc -l < "$O/$V/undefined.txt") undefined symbols, listed in $O/$V/undefined.txt)"
# kmutil's --undef-symbols prints only symbols it could NOT resolve; it does not list
# providers. Use --xml: it emits the exact OSBundleLibraries closure, and exits nonzero
# if symbols are unresolved or multiply defined. Never turn an empty report into a PASS.
BUNDLE="${B%/Contents}"
if ! kmutil libraries -p "$BUNDLE" --xml > "$O/$V/libraries.xml" 2> "$O/$V/libraries.stderr"; then
  echo "NVGFB $V: kmutil found unresolved or multiply-defined symbols; see $O/$V/libraries.stderr"
  cat "$O/$V/libraries.stderr" >&2
  exit 1
fi
python3 -I - "$B/Info.plist" "$O/$V/libraries.xml" <<'PY'
import plistlib, sys

info_path, report_path = sys.argv[1:3]
with open(info_path, "rb") as f:
    info = plistlib.load(f)
declared = info.get("OSBundleLibraries", {})
if not isinstance(declared, dict):
    raise SystemExit("NVGFB: Info.plist OSBundleLibraries is missing or invalid")

raw = open(report_path, "rb").read().strip()
if not raw:
    raise SystemExit("NVGFB: kmutil returned an empty --xml dependency report")

def parse_fragment(data):
    candidates = [data]
    prefix = b'<?xml version="1.0" encoding="UTF-8"?>\n<plist version="1.0"><dict>'
    suffix = b'</dict></plist>'
    candidates.append(prefix + data + suffix)
    candidates.append(prefix + b'<key>OSBundleLibraries</key>' + data + suffix)
    for candidate in candidates:
        try:
            value = plistlib.loads(candidate)
        except Exception:
            continue
        if not isinstance(value, dict):
            continue
        for key in ("OSBundleLibraries", "OSBundleLibraries_x86_64"):
            if isinstance(value.get(key), dict):
                return value[key]
        if value and all(isinstance(v, (str, int, float)) for v in value.values()):
            return value
    raise SystemExit("NVGFB: cannot parse kmutil --xml output; inspect libraries.xml")

required = parse_fragment(raw)
if not required:
    raise SystemExit("NVGFB: kmutil dependency report contains no library identifiers")
missing = sorted(set(required) - set(declared))
if missing:
    print("NVGFB: providers required by kmutil but absent from OSBundleLibraries:", file=sys.stderr)
    for item in missing:
        print("  " + item, file=sys.stderr)
    raise SystemExit(1)
print("NVGFB: kmutil resolved all undefined symbols; "
      f"{len(required)} library dependencies, all declared in OSBundleLibraries")
PY
