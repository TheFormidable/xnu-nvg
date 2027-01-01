#!/bin/bash
# verificar_paquete.sh PKG [TANDA] (macOS, no sudo): opens the .pkg of a package WITH NVIDIA's files and runs on what it
# really holds what the installer checks. Ends with VERIFICAR PASS, or VERIFICAR FAIL and every reason.
# TANDA (what was packaged): every file must be there, and every signed one with the same CDHash.
pkg=${1:?usage: verificar_paquete.sh PKG [TANDA]}; T=${2:-}; [ -z "$T" ] || T=$(cd "$T" && pwd -P) || exit 1
UNSIGNED=" NVGFramebuffer.kext VoodooHDA.kext AnchorInjector.kext AMFIAnchor.kext "   # built unsigned; a new name here is a mistake
t=$(mktemp -d "${TMPDIR:-/tmp}/verificar.XXXXXX") || exit 1; trap 'rm -rf "$t"' EXIT
n=0; bad() { echo "VERIFICAR MAL $*"; n=$((n + 1)); }
pkgutil --expand-full "$pkg" "$t/x" >/dev/null || { echo "VERIFICAR FAIL no pude abrir $pkg"; exit 1; }
p=$(find "$t/x" -type d -name payload | head -1); [ -n "$p" ] || { echo "VERIFICAR FAIL sin payload"; exit 1; }
mkdir -p "$t/a b"; mv "$(dirname "$p")" "$t/a b/p"; P="$t/a b/p"; D=$P/payload   # a path with spaces, like the installed one
[ ! -f "$P/SHA256SUMS" ] || (cd "$P" && shasum -a 256 -c --quiet SHA256SUMS >/dev/null) || bad "SHA256SUMS del paquete"
[ ! -f "$D/SHA256SUMS" ] || (cd "$D" && shasum -a 256 -c --quiet SHA256SUMS >/dev/null) || bad "SHA256SUMS de payload"
bash "$P/tools/firmas.sh" poner "$D" || bad "no se reponen las firmas"
while IFS= read -r b; do
  e=$(codesign --verify --strict "$b" 2>&1) && continue
  case "$UNSIGNED" in *" ${b##*/} "*) case "$e" in *"not signed at all"*) continue ;; esac ;; esac
  bad "firma de ${b#"$D"/}: $(echo "$e" | head -1 | sed 's/.*: //')"
done < <(find "$D" -type d \( -name '*.kext' -o -name '*.bundle' \))
if [ -n "$T" ]; then
  cdh() { codesign -dvvv "$1" 2>&1 | sed -n 's/^CDHash=//p'; }
  while IFS= read -r f; do
    r=${f#"$T"/}; case "$r" in instalar.log|vuelta-atras*) continue ;; esac
    [ -e "$D/$r" ] || { bad "falta $r"; continue; }
    a=$(cdh "$f"); [ -z "$a" ] || [ "$a" = "$(cdh "$D/$r")" ] || bad "firma distinta de la compilada: $r"
  done < <(find "$T" -type f)
fi
bash "$P/tools/check_paquete.sh" "$D" > "$t/check.log" 2>&1 || bad "check_paquete: $(grep -m2 FAIL "$t/check.log" | tr '\n' ' ')"
if [ -d "$D/nvgmetal/NVGMetal.bundle" ]; then   # the installer's own script, into a throwaway root
  mkdir -p "$t/root/Library/GPUBundles"
  NVGMETAL_INSTALL_TEST_ROOT="$t/root" bash "$P/metal/install/nvgmetal_install.sh" install "$D/nvgmetal/NVGMetal.bundle" > "$t/metal.log" 2>&1 \
    && codesign --verify --strict "$t/root/Library/GPUBundles/NVGMetal.bundle" || bad "instalar NVGMetal: $(grep -m2 -E 'FAIL|BAD' "$t/metal.log" | tr '\n' ' ')"
fi
if [ -d "$D/nvggl/NVGGL.bundle" ]; then
  codesign -v "$D/nvggl/NVGGL.bundle" 2>/dev/null && file -b "$D/nvggl/NVGGL.bundle/Contents/MacOS/NVGGL" | grep -q x86_64 && [ -x "$D/nvggl/nvggl_publish" ] || bad "NVGGL"
fi
[ $n = 0 ] && { echo "VERIFICAR PASS $pkg"; exit 0; }
echo "VERIFICAR FAIL $n problemas en $pkg"; exit 1
