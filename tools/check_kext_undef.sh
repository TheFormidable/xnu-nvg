#!/bin/bash
# Every undefined symbol of a kext must resolve: in Apple's KPIs (kmutil libraries reads the kernel collection) or in
# the exports of the kexts it links against (XnuNvgRM for the K1 kexts). kmutil lists only what it places, so the
# check is nm -u minus what kmutil placed minus those exports. A kext with an unresolved symbol is dropped by OpenCore
# or by the kernel collection without a word (reinicio15: NVGDisplay without nvkms_lock_pm_from_kapi, no picture).
# usage: tools/check_kext_undef.sh KEXT [PROVIDER.kext ...]   prints KEXT_UNDEF PASS|FAIL; exit 1 on FAIL
set -u
K=$(cd "${1:?kext}" && pwd -P) || exit 2; shift
n=$(/usr/libexec/PlistBuddy -c 'Print CFBundleExecutable' "$K/Contents/Info.plist")
T=$(mktemp -d); trap 'rm -rf "$T"' EXIT
nm -u "$K/Contents/MacOS/$n" | sort -u > "$T/undef"
kmutil libraries -p "$K" -a x86_64 --undef-symbols 2>/dev/null | grep -E $'^\t+_.* in ' \
  | sed -E 's/^[[:space:]]+//; s/[[:space:]].*//' | sort -u > "$T/kpi"
: > "$T/prov"
for p in "$@"; do pn=$(/usr/libexec/PlistBuddy -c 'Print CFBundleExecutable' "$p/Contents/Info.plist")
  nm -gU "$p/Contents/MacOS/$pn" | awk '{print $NF}' >> "$T/prov"; done
sort -u -o "$T/prov" "$T/prov"
comm -23 "$T/undef" "$T/kpi" | comm -23 - "$T/prov" > "$T/miss"
if [ -s "$T/miss" ]; then echo "KEXT_UNDEF FAIL $n: $(wc -l < "$T/miss" | tr -d ' ') unresolved: $(head -20 "$T/miss" | tr '\n' ' ')"; exit 1; fi
# kmutil libraries also lists what Apple defines but does not export; only linking refuses it (27-dic: the install)
e=$(/usr/bin/python3 -I "$(dirname "$0")/check_kext_export.py" "$K/Contents/MacOS/$n" 2>&1) || { echo "KEXT_UNDEF FAIL $n: $e"; exit 1; }
echo "KEXT_UNDEF PASS $n: $(wc -l < "$T/undef" | tr -d ' ') undefined, $(wc -l < "$T/kpi" | tr -d ' ') in Apple's KPIs, the rest exported by ${*:-nothing}"
