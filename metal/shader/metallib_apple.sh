#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-only
# The system's metallibs (and, with KEXTS=1, the kexts and kernel the accelerator tables read) of one macOS release,
# in the cloud, from Apple's own restore image on updates.cdn-apple.com: only the byte ranges of those files are read
# (blacktop/ipsw `extract --remote --ranged`, built from proxy.golang.org), never the whole image. macOS 15 and later
# are encrypted: the key comes from wkms-public.apple.com and fcs-keys-pub-prod.cdn-apple.com.
# The image is the universal one (Apple silicon and Intel): its metallibs are AIR, the same files an Intel Mac has;
# AGX*.bundle are Apple silicon's and test_generaciones.sh skips them (no MTLB header).
#   metal/shader/metallib_apple.sh RELEASE OUT_DIR      RELEASE: 12 13 14 27 (or a restore image URL)
# OUT_DIR must not exist: Apple's files (untrusted data, never executed) go there and nowhere else; nothing of it goes
# into git. Then: test_generaciones.sh <ws_pipelines> <NVIDIA libs> OUT_DIR/<build>__<device>  (docs/GENERACIONES.md)
set -euo pipefail
V=${1:?RELEASE}; O=${2:?OUT_DIR}
case "$V" in   # the last restore image of each release (12.6.1, 13.6 and 14.6.1 are the last Apple published)
  12) U=https://updates.cdn-apple.com/2022FallFCS/fullrestores/012-66032/8D8D90C6-A876-4FFF-BBF4-D158939B3841/UniversalMac_12.6.1_21G217_Restore.ipsw ;;
  13) U=https://updates.cdn-apple.com/2023FallFCS/fullrestores/042-55833/C0830847-A2F8-458F-B680-967991820931/UniversalMac_13.6_22G120_Restore.ipsw ;;
  14) U=https://updates.cdn-apple.com/2024SummerFCS/fullrestores/062-52859/932E0A8F-6644-4759-82DA-F8FA8DEA806A/UniversalMac_14.6.1_23G93_Restore.ipsw ;;
  27) U=https://updates.cdn-apple.com/2026FallFCS/b4fd2908-58c9-4027-b19b-0a631089ba22/UniversalMac_27.3.1_26C91_Restore.ipsw ;;
  https://*) U=$V ;;
  *) echo "unknown release $V: 12, 13, 14, 27 or a restore image URL"; exit 2 ;;
esac
[ ! -e "$O" ] || { echo "$O exists: give a new, empty directory"; exit 2; }
T=${IPSW_TOOL:-}
if [ -z "$T" ]; then   # blacktop/ipsw (MIT), pinned; built once, outside OUT_DIR
  IV=${IPSW_VERSION:-v0.0.0-20261230110216-2e9061582d73}; B=${XDG_CACHE_HOME:-$HOME/.cache}/xnvg-ipsw-$IV
  if [ ! -x "$B/ipsw" ]; then
    M=$(mktemp -d); (cd "$M" && go mod init x >/dev/null 2>&1 && go mod download github.com/blacktop/ipsw@"$IV")
    S=$(go env GOMODCACHE)/github.com/blacktop/ipsw@$IV; mkdir -p "$B"; cp -R "$S" "$B/src"; chmod -R u+w "$B/src"
    (cd "$B/src" && go build -o "$B/ipsw" ./cmd/ipsw); rm -rf "$M" "$B/src"
  fi
  T=$B/ipsw
fi
mkdir -p "$O"
D=(); case "$V" in 27|https://*) D=(--device "${IPSW_DEVICE:-Macmini9,1}") ;; esac   # 15 and later: one system image per family
P='\.metallib$'
[ -z "${KEXTS:-}" ] || P='\.metallib$|^/?System/Library/Kernels/kernel$|^/?System/Library/Extensions/[^/]+\.kext/(Contents/(MacOS/[^/]+|Info\.plist)|[^/.]+|Info\.plist)$'
"$T" extract --remote --files --ranged "${D[@]}" --pattern "$P" -o "$O" "$U" > "$O.log" 2>&1
echo "METALLIB_APPLE $(find "$O" -name '*.metallib' -type f | wc -l | tr -d ' ') metallib in $(ls -d "$O"/*/ | head -n 1)"
