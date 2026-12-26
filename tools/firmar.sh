#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-only
# firmar.sh DIR: AMFI on without Xcode. Signs a tanda DIR (NVIDIA's files already put back, tools/nvidia.sh) with a CA
# that lives only on this Mac and writes DIR/efi-kexts/AnchorInjector.kext, the AMFIAnchor provider that trusts it.
# Keys: XNVG_SIGNING_DIR, else the user's own ~/xnu-nvg-signing if it exists, else
# "/Library/Application Support/xnu-nvg/signing" (made on first use, root only; keep it for the next versions).
set -eu
PATH=/usr/bin:/bin:/usr/sbin:/sbin   # macOS's own openssl and tools, as on a Mac without Homebrew
X=$(cd "$(dirname "$0")/.." && pwd -P)
die() { echo "FIRMAR FAIL $*" >&2; exit 1; }
d=${1:?usage: firmar.sh DIR}; d=$(cd "$d" && pwd)
KD=${XNVG_SIGNING_DIR:-}
if [ -z "$KD" ]; then
  KD=$(eval echo "~${SUDO_USER:-$(id -un)}")/xnu-nvg-signing
  [ -f "$KD/signing.keychain-db" ] || KD="/Library/Application Support/xnu-nvg/signing"
fi
KC=$KD/signing.keychain-db
if [ ! -f "$KC" ]; then
  echo "Creando la clave de firma de este Mac (solo la primera vez) en $KD"
  bash "$X/tools/make_amfi_anchor.sh" --keydir "$KD" --force >/dev/null || die "no pude crear la clave"
fi
[ -d "$KD/AnchorInjector.kext" ] || die "falta $KD/AnchorInjector.kext"
# As root codesign only builds the chain if the two CA certificates (public) are in the System keychain; no trust is set.
if [ "$(id -u)" = 0 ]; then
  for c in intermediate root; do security add-certificates -k /Library/Keychains/System.keychain "$KD/$c.cert.pem" >/dev/null 2>&1 || true; done
fi
H=$(openssl x509 -in "$KD/leaf.cert.pem" -noout -fingerprint -sha1 | sed 's/.*=//; s/://g')
bash "$X/metal/install/nvgmetal_elfsign.sh" "$d/nvgmetal/NVGMetal.bundle" "$H" "$KC" || die "NVGMetal"
bash "$X/tools/install/b2_sign_extra.sh" "$d" "$H" "$KC" || die "NVGGL y vídeo"
mkdir -p "$d/efi-kexts"; rm -rf "$d/efi-kexts/AnchorInjector.kext"; cp -R "$KD/AnchorInjector.kext" "$d/efi-kexts/"
echo b2 > "$d/FIRMA"; rm -f "$d/AMFI-OFF"
bash "$X/tools/nvidia.sh" resumir "$d"
echo "FIRMAR PASS $d"
