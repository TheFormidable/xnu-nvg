#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# NVGA-A7 (2508c38b:docs/historico/diseno/NVGA-A7-cabeceras-kdk.md): fetch one build's Kernel Debug Kit from the public mirror, check its SHA-256,
# unpack it on Linux and make the interoperability table and the family headers from it.
#
#   kernel/accel/tools/kdk_fetch.sh BUILD WORKDIR [OUT_DIR]
#
# BUILD is one of the builds below. WORKDIR must not exist yet: the download and everything unpacked from it (Apple's
# binaries, untrusted data) go there and nowhere else; nothing in it is executed. OUT_DIR (default: WORKDIR/out) gets
#   iofam2-BUILD.json, iofam2_BUILD.h and iofam2_BUILD_fields.h.
# Needs curl, sha256sum, 7z (p7zip: the HFS+ image), cpio, python3, c++filt, llvm-dwarfdump and
# llvm-objdump (iofam_fields_asm.py: the family's data members that NVGA reads, A8 §11 H7).
# Nothing from a KDK goes into git.
set -eu
A=$(cd "$(dirname "$0")/.." && pwd)
B=${1:?BUILD}; W=${2:?WORKDIR}; O=${3:-$W/out}
MIRROR=https://github.com/dortania/KdkSupportPkg/releases/download
case "$B" in
  25G342) V=26.7.3; SUM=219f27c7e039b6ab3426496e0d5852d55a31d00b3d3984d855cba04377c5dba0 ;;
  24G517) V=15.7.4; SUM=ecdaee639a8a57a5776e7b9216373ec84906fc399fe94538375ac5e2d06c9ef2 ;;
  26C60)  V=27.3;   SUM=9950f78107eaab7447598456045c3c0e0478398cd1c915c07d9d61444ea78126 ;;   # the xnu of 26C62, which has no kit
  26C91)  V=27.3.1; SUM=9a0e74a292938dac9820b9f8a4b83e445c81f597fa2c234046b553c3b82f592f ;;
  23J643) V=14.8.10; SUM=4e8f7011724ca24744620d12c941e161eae36554eeb228f9edea252134b701ac ;;
  22H722) V=13.7.7; SUM=3ea52a963825860100ef071b02f1742fc276980cd200313b8b5b8bd2a14a926b ;;
  24G84)  V=15.6;   SUM= ;;   # reachable on the mirror (HTTP 200), not fetched in A7: no checksum recorded yet
  *) echo "unknown build $B (add its version and SHA-256 here)"; exit 2 ;;
esac
DMG=Kernel_Debug_Kit_${V}_build_${B}.dmg
[ ! -e "$W" ] || { echo "$W exists: give a new, empty work directory"; exit 2; }
mkdir -p "$W/dl" "$W/dmg" "$W/KDK" "$O"
curl -fsSL -o "$W/dl/$DMG" "$MIRROR/$B/$DMG"
GOT=$(sha256sum "$W/dl/$DMG" | cut -d' ' -f1)
echo "$DMG sha256 $GOT"
if [ -n "$SUM" ] && [ "$GOT" != "$SUM" ]; then echo "SHA-256 mismatch: expected $SUM"; exit 1; fi
7z x -y -o"$W/dmg" "$W/dl/$DMG" >/dev/null || true          # HFS+ image; 7z warns about the trailing koly block
PKG=$(find "$W/dmg" -name KernelDebugKit.pkg -type f | head -n 1)
[ -n "$PKG" ] || { echo "no KernelDebugKit.pkg in $DMG"; exit 1; }
python3 -I "$A/tools/kdk_xar.py" "$PKG" KDK.pkg/Payload "$W/Payload"
python3 -I "$A/tools/kdk_pbzx.py" "$W/Payload" "$W/KDK.cpio"
(cd "$W/KDK" && cpio -idm --no-absolute-filenames --quiet < "$W/KDK.cpio")
python3 -I "$A/tools/kdk_contract.py" "$W/KDK" "$B" "$O/iofam2-$B.json" --dmg "$W/dl/$DMG"
python3 -I "$A/tools/iofam_fields_asm.py" \
    "$W/KDK/System/Library/Extensions/IOAcceleratorFamily2.kext/Contents/MacOS/IOAcceleratorFamily2" \
    "$O/iofam2-$B.json" --write | tail -n 1
python3 -I "$A/tools/gen_family_headers.py" "$O/iofam2-$B.json" "$O/iofam2_$B.h"
python3 -I "$A/tools/gen_fields_header.py" "$O/iofam2-$B.json" "$O/iofam2_${B}_fields.h"
python3 -I "$A/tools/check_vtable_obj.py" "$O/iofam2-$B.json" "$O/iofam2_$B.h" | tail -n 1
