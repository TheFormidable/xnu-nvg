#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-only
# dlss.sh DIR [NAME...]: NVIDIA's DLSS libraries are not in the driver's .run; they come from NVIDIA's own repository
# (github.com/NVIDIA/DLSS, tag v310.9.16, under NVIDIA's DLSS SDK licence), pinned by commit and SHA-256. Puts the
# named ones (default all three) in DIR. Takes a copy already in DIR, XNVG_DLSS_DIR or ~/Downloads before downloading;
# XNVG_SIN_DESCARGA=1 never downloads. rc 0 = all there, 1 = some could not be had, 2 = a wrong file was downloaded.
set -u
U=https://raw.githubusercontent.com/NVIDIA/DLSS/9981c6350dc58c0ce21f024fd65e31e851c31689/lib/Linux_x86_64/rel
TABLA="libnvidia-ngx-dlss.so.310.9.16 ${XNVG_DLSS_SHA_dlss:-30982c937afed85c96b8d313323de9a650a2eec6de1bb0f714b21750f4ce98f6}
libnvidia-ngx-dlssd.so.310.9.16 ${XNVG_DLSS_SHA_dlssd:-a5d59de18841f15779039dda567a15dd723ba737915f489271fdb5f109fbfb96}
libnvidia-ngx-dlssg.so.310.9.16 ${XNVG_DLSS_SHA_dlssg:-574839cae01c835de4d5845c36ca9cf75361f8160bd52397142c36a24e29e6f7}"
sum() { if command -v shasum >/dev/null 2>&1; then shasum -a 256 "$1"; else sha256sum "$1"; fi 2>/dev/null | awk '{print $1}'; }
d=${1:?uso: tools/dlss.sh DIR [NOMBRE...]}; shift; mkdir -p "$d" || { echo "dlss.sh: no puedo crear $d" >&2; exit 1; }
[ $# -gt 0 ] || set -- $(echo "$TABLA" | awk '{print $1}')
home=$(eval echo "~${SUDO_USER:-$(id -un)}"); rc=0
for n in "$@"; do
  h=$(echo "$TABLA" | awk -v n="$n" '$1 == n { print $2 }'); [ -n "$h" ] || { echo "dlss.sh: no conozco $n" >&2; exit 2; }
  [ "$(sum "$d/$n")" != "$h" ] || continue
  ok=
  for c in "${XNVG_DLSS_DIR:-/nonexistent}/$n" "$home/Downloads/$n"; do [ "$(sum "$c")" = "$h" ] && { cp "$c" "$d/$n" && ok=1; break; }; done
  if [ -z "$ok" ] && [ "${XNVG_SIN_DESCARGA:-0}" != 1 ]; then
    if curl -fL --proto '=https' --tlsv1.2 --retry 3 -sS -o "$d/$n.part" "$U/$n"; then
      [ "$(sum "$d/$n.part")" = "$h" ] || { rm -f "$d/$n.part"; echo "dlss.sh: $U/$n no coincide con su SHA-256" >&2; exit 2; }
      mv "$d/$n.part" "$d/$n"; ok=1
    else rm -f "$d/$n.part"; fi
  fi
  [ -n "$ok" ] || { echo "dlss.sh: falta $n ($U/$n)" >&2; rc=1; }
done
exit $rc
