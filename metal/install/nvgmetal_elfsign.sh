#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-only
# B2 (AMFI on): give each ELF of a packed NVGMetal bundle's vendor closure a signed Mach-O twin, <name>.nvgx, whose
# __TEXT,__nvg_elf section is that ELF byte for byte. The loader (native/inproc/nvg_loader.c wrapper_open) registers the
# twin's signature with the kernel and maps the module's code from it, so no anonymous page is ever made executable
# (AMFI refuses that in hardened and platform processes such as WindowServer). The ELF itself is kept: the loader still
# checks the manifest's SHA-256 against the twin's section, and falls back to the ELF when a twin is missing or unusable.
#   metal/install/nvgmetal_elfsign.sh BUNDLE [IDENTITY [KEYCHAIN]]
# BUNDLE: a bundle from make_bundle.sh (BUILD_OUT/install/NVGMetal.bundle). IDENTITY: a codesign identity (the leaf of
# the AMFIAnchor CA, so platform processes accept it) or "-" (ad hoc, the default: enough to test the mapping with AMFI
# off). KEYCHAIN: the keychain that holds IDENTITY (tools/make_amfi_anchor.sh makes one, unlocked here with the
# keychain.pass next to it). Re-signs the bundle with the same identity and checks it (nvgb_verify). Changes nothing outside BUNDLE.
set -euo pipefail
here=$(cd "$(dirname "$0")" && pwd)
[ $# -ge 1 ] && [ $# -le 3 ] || { echo "usage: $0 BUNDLE [IDENTITY [KEYCHAIN]]" >&2; exit 2; }
. "$here/nvgmetal_bundle.sh"
B=$(cd "$1" && pwd)
ID=${2:--}
SIGN=(codesign -s "$ID" --force --timestamp=none)
if [ $# -eq 3 ]; then
  KC=$3
  [ -f "$(dirname "$KC")/keychain.pass" ] && security unlock-keychain -p "$(cat "$(dirname "$KC")/keychain.pass")" "$KC"
  SIGN+=(--keychain "$KC")
  # codesign only finds the identity when KC is in the user search list (--keychain alone: "item could not be found"):
  # add it for this run and put the list back exactly as it was on exit.
  KC_ABS=$(cd "$(dirname "$KC")" && pwd)/$(basename "$KC")
  kc_orig=()
  while IFS= read -r l; do l=${l#"${l%%[![:space:]]*}"}; l=${l#\"}; l=${l%\"}; [ -n "$l" ] && kc_orig+=("$l"); done \
    < <(security list-keychains -d user)
  case " ${kc_orig[*]-} " in
    *" $KC_ABS "*) ;;
    *) security list-keychains -d user -s ${kc_orig[@]+"${kc_orig[@]}"} "$KC_ABS"
       kc_restore=1;;
  esac
fi
M=$B/Contents/MacOS
closure=$(ls "$M"/nvg-closure-*.manifest 2>/dev/null | head -1)
[ -n "$closure" ] || { echo "NVGMETAL_ELFSIGN NO_MANIFEST: $M"; exit 2; }
drv=$(nvgb_driver "$closure")
V=$B/Contents/vendor-local/$drv
[ -d "$V" ] || { echo "NVGMETAL_ELFSIGN NO_VENDOR: $V"; exit 2; }
T=$(mktemp -d "${TMPDIR:-/tmp}/nvgelfsign.XXXXXX")
trap 'rm -rf "$T"; [ -n "${kc_restore:-}" ] && security list-keychains -d user -s ${kc_orig[@]+"${kc_orig[@]}"}' EXIT
n=0
for f in "$V"/*; do
  [ -f "$f" ] || continue
  case "$f" in *.nvgx) continue ;; esac
  [ "$(head -c 4 "$f" | od -An -tx1 | tr -d ' \n')" = 7f454c46 ] || continue
  name=$(basename "$f")
  W=${NVG_MACHOWRAP:-$here/../../tools/nvg_machowrap}
  if [ -x "$W" ]; then   # a user's Mac: no clang nor otool; the tool writes the container itself (same layout)
    "$W" "$f" "$T/$name.nvgx"
    "${SIGN[@]}" "$T/$name.nvgx" > /dev/null
    cmp -s <(tail -c +16385 "$T/$name.nvgx" | head -c "$(stat -f %z "$f")") "$f" || { echo "NVGMETAL_ELFSIGN FAIL $name: bytes differ"; exit 1; }
  else
  # 16 KiB alignment: the section's file offset is then page aligned (the __TEXT segment starts at file offset 0)
  printf '.section __TEXT,__nvg_elf\n.p2align 14\n.incbin "%s"\n' "$f" > "$T/w.s"
  clang -arch x86_64 -dynamiclib -nostdlib -lSystem -Wl,-install_name,"@rpath/$name.nvgx" "$T/w.s" -o "$T/$name.nvgx"
  "${SIGN[@]}" "$T/$name.nvgx" > /dev/null
  # the section is the ELF exactly (size and bytes), at a page-aligned offset
  read -r off size < <(otool -l "$T/$name.nvgx" | awk '/sectname __nvg_elf/ { s = 1 } s && $1 == "size" { sz = $2 } s && $1 == "offset" { print $2, sz; exit }')
  size=$((size))   # otool gives it in hex
  [ $((off % 4096)) = 0 ] || { echo "NVGMETAL_ELFSIGN FAIL $name: section offset $off"; exit 1; }
  [ "$size" = "$(stat -f %z "$f")" ] || { echo "NVGMETAL_ELFSIGN FAIL $name: section $size bytes, ELF $(stat -f %z "$f")"; exit 1; }
  cmp -s <(tail -c +$((off + 1)) "$T/$name.nvgx" | head -c "$size") "$f" || { echo "NVGMETAL_ELFSIGN FAIL $name: bytes differ"; exit 1; }
  fi
  mv "$T/$name.nvgx" "$V/$name.nvgx"
  n=$((n + 1))
done
chmod -R u+rwX,go+rX,go-w "$V"
for f in "$M"/*; do
  if [ "$(basename "$f")" != NVGMetal ]; then "${SIGN[@]}" "$f" > /dev/null; fi
done
"${SIGN[@]}" "$B" > /dev/null
if probs=$(nvgb_verify "$B"); then echo "NVGMETAL_ELFSIGN PASS $B: $n twins, identity $ID"
else echo "NVGMETAL_ELFSIGN FAIL $B: $probs"; exit 1; fi
