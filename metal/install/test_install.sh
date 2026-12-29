#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-only
# Host test of NVGMetal package 8 (Linux or macOS, no root): make_bundle.sh and every way through nvgmetal_install.sh
# (check, install over nothing, install over a bundle, restore, uninstall, a backup's own restore.sh, restore to
# "nothing", a broken bundle refused) under a scratch folder (NVGMETAL_INSTALL_TEST_ROOT). otool and codesign are
# shims: otool prints the "DEP <path>" lines a fake Mach-O carries; codesign seals a bundle with the digest of its
# files and --verify recomputes it, so any change after signing is caught the way codesign catches it.
set -euo pipefail
here=$(cd "$(dirname "$0")" && pwd)
# the shims and the tampering use GNU tools (sha256sum, xargs -d, sed -i): the host test runs where they are (CI, the
# cloud); on the Mac the real check is make_bundle.sh + nvgmetal_install.sh check on a build
if ! command -v sha256sum > /dev/null || ! xargs -d '\n' true < /dev/null 2> /dev/null; then
  echo "test_install: skipped, it needs GNU coreutils (sha256sum, xargs -d); NVGMETAL_INSTALL_TEST SKIP"; exit 0
fi
T=$(mktemp -d); trap 'rm -rf "$T"' EXIT
pass=0; fail=0
ok() { if eval "$2"; then pass=$((pass + 1)); else fail=$((fail + 1)); echo "FAIL $1: $2"; fi; }

# ---- shims ----------------------------------------------------------------------------------------------------------
mkdir -p "$T/bin"
cat > "$T/bin/otool" <<'EOF'
#!/bin/bash
[ "$1" = -L ] || exit 2
echo "$2:"; grep -a '^DEP ' "$2" | sed 's/^DEP /\t/; s/$/ (compatibility version 1.0.0)/'
EOF
cat > "$T/bin/codesign" <<'EOF'
#!/bin/bash
seal() { (cd "$1" && find . -type f ! -path './Contents/_CodeSignature/*' | LC_ALL=C sort | xargs -d '\n' sha256sum | sha256sum | cut -c1-64); }
if [ "$1" = -s ]; then x=${!#}; [ -d "$x" ] || exit 0; mkdir -p "$x/Contents/_CodeSignature"; seal "$x" > "$x/Contents/_CodeSignature/CodeResources"; exit 0; fi
if [ "$1" = --verify ]; then x=${!#}; [ -f "$x/Contents/_CodeSignature/CodeResources" ] || { echo "$x: code object is not signed at all" >&2; exit 1; }
  [ "$(seal "$x")" = "$(cat "$x/Contents/_CodeSignature/CodeResources")" ] || { echo "$x: a sealed resource is missing or invalid" >&2; exit 1; }; exit 0; fi
exit 2
EOF
# nm -U / lipo -archs / ioreg: what the fake Mach-O carries ("SYM", "ARCH" lines), and what NVGAccelerator publishes
cat > "$T/bin/nm" <<'EOF2'
#!/bin/bash
grep -a '^SYM ' "${!#}" | sed 's/^SYM /0000000000000000 S /'
seq -f '0000000000000000 t _filler%g' 1 200000   # the real one lists ~80,000 symbols after the class: a reader that stops early must not fail
EOF2
cat > "$T/bin/lipo" <<'EOF2'
#!/bin/bash
[ "$1" = -archs ] || exit 2; grep -a '^ARCH ' "$2" | awk '{print $2}' | tr '\n' ' ' | sed 's/ $//'; echo
EOF2
cat > "$T/bin/ioreg" <<EOF2
#!/bin/bash
[ -f "$T/ioreg.out" ] && cat "$T/ioreg.out"; exit 0
EOF2
chmod +x "$T/bin/otool" "$T/bin/codesign" "$T/bin/nm" "$T/bin/lipo" "$T/bin/ioreg"
export PATH="$T/bin:$PATH"

# ---- a runtime build and a vendor closure, as native/build_inproc.sh leaves them -----------------------------------
R=$T/repo; D=620.70.06
mkdir -p "$R/build" "$R/vendor-local/$D" "$T/elsewhere"
printf 'ELF glcore\n' > "$R/vendor-local/$D/libnvidia-glcore.so.$D"
printf 'ELF icd\n' > "$R/vendor-local/$D/libnvidia-vulkan.so.$D"
printf 'ELF cuda\n' > "$T/elsewhere/libcuda.so.$D"
ln -s "$T/elsewhere/libcuda.so.$D" "$R/vendor-local/$D/libcuda.so.$D"        # a link in the closure: copied as a file
mkdir -p "$R/vendor-local/$D/32"; printf 'ELF 32\n' > "$R/vendor-local/$D/32/libGL.so.1"
printf 'snippet\n' > "$R/vendor-local/$D/nvngx_dlss.bin"                       # a file no manifest names: copied too
sha() { sha256sum "$1" | cut -c1-64; }
manifest() {   # manifest FILE HEADER MODULE...  (M lines with the modules' real SHA-256, END = digest of the lines)
  local f=$1 h=$2; shift 2
  { echo "$h"; local i=1; for m in "$@"; do echo "M $i $m $m $(sha "$R/vendor-local/$D/$m") 4096 0 0 1 0 0 0 0"; i=$((i + 1)); done
    echo "ICD 1 0 0"; } > "$f.body"
  { cat "$f.body"; echo "END $(sha "$f.body")"; } > "$f"; rm "$f.body"
}
chmod 700 "$R/vendor-local/$D"; chmod 600 "$R/vendor-local/$D/libnvidia-glcore.so.$D"   # private, as on the Mac
manifest "$R/build/nvg-closure-$D.manifest" "NVGM 1 $D 2" "libnvidia-glcore.so.$D" "libnvidia-vulkan.so.$D"
manifest "$R/build/nvg-optional-libcuda.manifest" "NVGO 1 $D base 32" "libcuda.so.$D"
printf 'MACHO facade\nDEP @loader_path/libnvg_abi.dylib\nDEP @loader_path/libnvg_tls.dylib\nDEP /usr/lib/libSystem.B.dylib\n' > "$R/build/libnvg_vulkan.dylib"
printf 'MACHO abi\nDEP /usr/lib/libSystem.B.dylib\n' > "$R/build/libnvg_abi.dylib"
printf 'MACHO tls\nDEP /usr/lib/libSystem.B.dylib\n' > "$R/build/libnvg_tls.dylib"
printf 'MACHO nvml\nDEP /usr/lib/libSystem.B.dylib\n' > "$R/build/libnvg_nvml.dylib"
# the Mac's checkout links build/libnvg_vulkan.dylib to another build folder: a link to a link
mkdir -p "$T/checkout/build"; ln -s "$R/build/libnvg_vulkan.dylib" "$T/checkout/build/libnvg_vulkan.dylib"

# ---- what build_macos.sh leaves in OUT ---------------------------------------------------------------------------
frontal() {   # frontal OUT VERSION
  local B=$1/NVGMetal.bundle
  mkdir -p "$B/Contents/MacOS" "$B/Contents/Resources/templates"
  cp "$here/../frontal/Info.plist" "$B/Contents/Info.plist"
  printf 'MACHO NVGMetal %s\nDEP /System/Library/Frameworks/Metal.framework/Versions/A/Metal\nDEP /usr/lib/libc++.1.dylib\nSYM _OBJC_CLASS_$_NVGMTLDevice\nARCH x86_64\n' "$2" > "$B/Contents/MacOS/NVGMetal"
  cp -R "$here/../frontal/compute-layout" "$here/../frontal/graphics-layout" "$B/Contents/Resources/"
  printf 'template\n' > "$B/Contents/Resources/templates/t.glvc"
  ln -s "$T/checkout/build/libnvg_vulkan.dylib" "$B/Contents/MacOS/libnvg_vulkan.dylib"
}
O1=$T/out1; O2=$T/out2; frontal "$O1" v1; frontal "$O2" v2

# ---- make_bundle.sh ---------------------------------------------------------------------------------------------
out=$("$here/make_bundle.sh" "$O1" 2>&1) || true
B1=$O1/install/NVGMetal.bundle
ok "pack v1" '[[ $out == *"NVGMETAL_PACK PASS"*"driver $D"* ]]'
ok "no links" '[ -z "$(find "$B1" -type l)" ]'
ok "facade copied" '[ -f "$B1/Contents/MacOS/libnvg_vulkan.dylib" ] && grep -q "MACHO facade" "$B1/Contents/MacOS/libnvg_vulkan.dylib"'
ok "bridges, nvml, manifests" '[ -f "$B1/Contents/MacOS/libnvg_abi.dylib" ] && [ -f "$B1/Contents/MacOS/libnvg_nvml.dylib" ] && [ -f "$B1/Contents/MacOS/nvg-closure-$D.manifest" ] && [ -f "$B1/Contents/MacOS/nvg-optional-libcuda.manifest" ]'
ok "closure where the facade looks" '[ -f "$B1/Contents/vendor-local/$D/libnvidia-glcore.so.$D" ] && [ -f "$B1/Contents/vendor-local/$D/nvngx_dlss.bin" ]'
ok "linked closure file copied as a file" '[ -f "$B1/Contents/vendor-local/$D/libcuda.so.$D" ] && [ ! -L "$B1/Contents/vendor-local/$D/libcuda.so.$D" ]'
ok "packed bundle readable by every process" '[ -z "$(find "$B1" ! -perm -004 -type f)" ] && [ -z "$(find "$B1" -type d ! -perm -005)" ] && [ -f "$B1/Contents/vendor-local/$D/32/libGL.so.1" ]'
ok "pack record" 'grep -q "^driver $D" "$B1/Contents/Resources/nvgmetal-install.txt" && grep -q "^runtime $R/build" "$B1/Contents/Resources/nvgmetal-install.txt"'
ok "build output untouched" '[ -L "$O1/NVGMetal.bundle/Contents/MacOS/libnvg_vulkan.dylib" ]'
ok "layouts in Resources" '[ -s "$B1/Contents/Resources/compute-layout/layout.txt" ] && [ -s "$B1/Contents/Resources/graphics-layout/fragment.txt" ] && grep -q "^graphics_layout_sha256 " "$B1/Contents/Resources/nvgmetal-install.txt"'
ok "normal variant: no probe claims" '[ ! -e "$B1/Contents/Resources/probe-claims.txt" ] && [[ $out == *"PASS"*" normal driver"* ]]'
. "$here/nvgmetal_bundle.sh"
# D7: the validation variant, next to the normal one
out=$("$here/make_bundle.sh" --validation "$O1" 2>&1) || true
BV=$O1/install-validation/NVGMetal.bundle
ok "pack validation" '[[ $out == *"NVGMETAL_PACK PASS $BV validation (FAMILY_COMMON1 FAMILY_COMMON2 ICB ICB_GPU FAMILY_COMMON3 BC FAMILY_MAC2)"* ]]'
ok "probe-claims.txt: ids only, one per line" '[ "$(cat "$BV/Contents/Resources/probe-claims.txt")" = "$(printf "FAMILY_COMMON1\nFAMILY_COMMON2\nICB\nICB_GPU\nFAMILY_COMMON3\nBC\nFAMILY_MAC2")" ]'
ok "validation sealed and recorded" 'nvgb_verify "$BV" > /dev/null && grep -q "^variant validation" "$BV/Contents/Resources/nvgmetal-install.txt"'
ok "normal pack untouched by the validation one" '[ ! -e "$B1/Contents/Resources/probe-claims.txt" ] && [ -f "$B1/Contents/MacOS/NVGMetal" ]'
# a claim the table does not have, or one that is off, is refused before anything is packed (a copy of the scripts)
mkdir -p "$T/alt/install" "$T/alt/core"; cp "$here"/*.sh "$T/alt/install/"; cp "$here/../core/nvg_caps_claims.h" "$T/alt/core/"
printf 'FAMILY_MAC2\nFAMILY_MAC9\n' > "$T/alt/install/probe-claims-validation.txt"
out=$("$T/alt/install/make_bundle.sh" --validation "$O1" 2>&1) && rc=0 || rc=$?
ok "unknown claim refused" '[ $rc -ne 0 ] && [[ $out == *"BAD_CLAIM: FAMILY_MAC9 is not in the claim table"* ]]'
off=$(grep -oE '\{ "[A-Z0-9_]+",.*NVG_CLAIM_OFF' "$here/../core/nvg_caps_claims.h" | head -1 | sed -E 's/^\{ "([A-Z0-9_]+)".*/\1/')
printf '%s\n' "$off" > "$T/alt/install/probe-claims-validation.txt"
out=$("$T/alt/install/make_bundle.sh" --validation "$O1" 2>&1) && rc=0 || rc=$?
ok "off claim refused ($off)" '[ -n "$off" ] && [ $rc -ne 0 ] && [[ $out == *"BAD_CLAIM: $off is off"* ]]'
rm -rf "$T/nolayout"; mkdir -p "$T/nolayout"; cp -R "$O1/NVGMetal.bundle" "$T/nolayout/"; rm -rf "$T/nolayout/NVGMetal.bundle/Contents/Resources/graphics-layout"
out=$("$here/make_bundle.sh" "$T/nolayout" 2>&1) && rc=0 || rc=$?
ok "pack refuses a build without graphics-layout" '[ $rc -ne 0 ] && [[ $out == *"NO_LAYOUT"*"graphics-layout/rules.txt"* ]]'
"$here/make_bundle.sh" "$O2" > /dev/null; B2=$O2/install/NVGMetal.bundle
. "$here/nvgmetal_bundle.sh"

# ---- what nvgb_verify refuses (each on a copy) ---------------------------------------------------------------------
bad() {   # bad NAME 'change on $X' 'expected text'
  local X=$T/bad-$1; rm -rf "$X"; cp -R "$B1" "$X"; eval "$2"; local p; p=$(nvgb_verify "$X") && p=""
  want=$3; got=$p
  ok "refuses: $1" '[[ $got == *"$want"* ]]'
}
bad vendor 'printf x >> "$X/Contents/vendor-local/$D/libnvidia-vulkan.so.$D"' "SHA-256 differs"
bad missing 'rm "$X/Contents/vendor-local/$D/libnvidia-glcore.so.$D"' "missing from vendor-local"
bad link 'ln -s /tmp "$X/Contents/Resources/outside"' "symbolic links"
bad dep 'printf "DEP /opt/local/lib/libzstd.1.dylib\n" >> "$X/Contents/MacOS/NVGMetal"' "loads /opt/local/lib/libzstd.1.dylib"
bad sibling 'rm "$X/Contents/MacOS/libnvg_tls.dylib"' "no Contents/MacOS/libnvg_tls.dylib"
bad digest 'sed -i "s/^ICD 1 0 0/ICD 1 0 1/" "$X/Contents/MacOS/nvg-closure-$D.manifest"' "digest (END line)"
bad plist 'sed -i "s/NVGMTLDevice/NVMTLDevice/" "$X/Contents/Info.plist"' "NSPrincipalClass"
bad private 'chmod 700 "$X/Contents/vendor-local/$D"' "not readable by every process"
bad writable 'chmod o+w "$X/Contents/Resources/templates/t.glvc"' "writable by others"
bad seal 'printf x >> "$X/Contents/Resources/templates/t.glvc"' "codesign --verify --strict fails"
bad layout 'rm "$X/Contents/Resources/compute-layout/layout.txt"' "no Contents/Resources/compute-layout/layout.txt"
bad claims 'printf "FAMILY_MAC2 # yes\n" > "$X/Contents/Resources/probe-claims.txt"' "not a claim id"
ok "good bundle passes" 'nvgb_verify "$B1" > /dev/null'

# ---- install, restore, uninstall under a scratch root -----------------------------------------------------------
export NVGMETAL_INSTALL_TEST_ROOT=$T/root NVGMETAL_BACKUPS_KEEP=99   # pruning has its own checks at the end
I=$here/nvgmetal_install.sh
TG=$T/root/Library/GPUBundles/NVGMetal.bundle
BKD="$T/root/Library/Application Support/xnu-nvg/nvgmetal-backups"
mkdir -p "$T/root/Library/GPUBundles/NVMTLDriver.bundle"; echo reference > "$T/root/Library/GPUBundles/NVMTLDriver.bundle/x"
v() { grep -ao 'MACHO NVGMetal v[0-9]' "$TG/Contents/MacOS/NVGMetal" 2>/dev/null | awk '{print $3}'; }
out=$("$I" check "$B1"); ok "check" '[[ $out == *"NVGMETAL_CHECK PASS"* && $out == *"would create"* ]]'
out=$("$I" install "$B1"); ok "install over nothing" '[[ $out == *"NVGMETAL_INSTALL PASS"*"before: absent"* ]] && [ "$(v)" = v1 ]'
first=$(cat "$BKD/LAST")
ok "installed copy equals the bundle" '[ "$(nvgb_tree "$B1")" = "$(nvgb_tree "$TG")" ] && nvgb_verify "$TG" > /dev/null'
ok "no staging left" '[ ! -e "$T/root/Library/GPUBundles/.NVGMetal.bundle.new" ]'
out=$("$I" check "$B2"); ok "check sees the installed one" '[[ $out == *"would replace"* ]]'
out=$("$I" install "$B2"); ok "install over v1" '[[ $out == *"before: bundle"* ]] && [ "$(v)" = v2 ]'
second=$(cat "$BKD/LAST")
ok "v1 saved" 'grep -q "MACHO NVGMetal v1" "$second/NVGMetal.bundle/Contents/MacOS/NVGMetal" && [ "$(cat "$second/state")" = bundle ]'
out=$("$I" restore); ok "restore last -> v1" '[[ $out == *"NVGMETAL_RESTORE PASS"* ]] && [ "$(v)" = v1 ]'
ok "restore keeps its backup" '[ -d "$second/NVGMetal.bundle" ]'
third=$(cat "$BKD/LAST")
ok "restore saved v2 first" 'grep -q "MACHO NVGMetal v2" "$third/NVGMetal.bundle/Contents/MacOS/NVGMetal"'
out=$("$I" uninstall); ok "uninstall" '[[ $out == *"NVGMETAL_UNINSTALL PASS"* ]] && [ ! -e "$TG" ]'
fourth=$(cat "$BKD/LAST")
out=$("$fourth/restore.sh"); ok "the backup's restore.sh brings v1 back" '[[ $out == *"NVGMETAL_RESTORE PASS"* ]] && [ "$(v)" = v1 ]'
out=$("$I" restore "$first"); ok "restore to nothing" '[[ $out == *"is now: absent"* ]] && [ ! -e "$TG" ]'
out=$("$I" restore "$third"); ok "restore v2" '[ "$(v)" = v2 ] && nvgb_verify "$TG" > /dev/null'
rm -rf "$T/broken"; cp -R "$B1" "$T/broken"; printf x >> "$T/broken/Contents/vendor-local/$D/libnvidia-vulkan.so.$D"
out=$("$I" install "$T/broken" 2>&1) && rc=0 || rc=$?
ok "a broken bundle is refused, nothing changes" '[ $rc -ne 0 ] && [[ $out == *"nothing changed"* ]] && [ "$(v)" = v2 ]'
ok "the reference driver bundle untouched" '[ "$(cat "$T/root/Library/GPUBundles/NVMTLDriver.bundle/x")" = reference ]'
out=$("$I" status); ok "status" '[[ $out == *"installed"*"normal"*"check: PASS"*"backups"* ]]'

# ---- ws: will WindowServer load it (D7) -----------------------------------------------------------------------------
mkdir -p "$T/root/System/Library/Extensions"
out=$("$I" ws "$BV"); ok "ws on a bundle, nothing published: READY" '[[ $out == *"PASS  MetalPluginName ../../../Library/GPUBundles/NVGMetal -> "*"/Library/GPUBundles/NVGMetal.bundle"* && $out == *"PASS  NVGMetal defines NVGMTLDevice"* && $out == *"PASS  arch x86_64"* && $out == *"INFO  variant validation"* && $out == *"publishes no Metal plugin yet"* && $out == *"NVGMETAL_WS READY"* ]]'
out=$("$I" install "$BV"); ok "install the validation variant" '[[ $out == *"NVGMETAL_INSTALL PASS"* ]] && [ -f "$TG/Contents/Resources/probe-claims.txt" ]'
printf '+-o NVGAccelerator  <class NVGAccelerator>\n    {\n      "MetalPluginName" = "../../../Library/GPUBundles/NVGMetal"\n      "MetalPluginClassName" = "NVGMTLDevice"\n      "IOGLBundleName" = "AppleMetalOpenGLRenderer"\n    }\n' > "$T/ioreg.out"
out=$("$I" ws); ok "ws on the installed one, published: PASS" '[[ $out == *"PASS  NVGAccelerator publishes MetalPluginName"* && $out == *"NVGMETAL_WS PASS"* ]]'
sed -i 's/NVGMetal"$/NVMTLDriver"/; s/"NVGMTLDevice"/"NVMTLDevice"/' "$T/ioreg.out"
out=$("$I" ws) && rc=0 || rc=$?; ok "ws: the reference driver's plugin published is a FAIL" '[ $rc -ne 0 ] && [[ $out == *"nvga_ctl publish nvgmetal"* && $out == *"NVGMETAL_WS FAIL"* ]]'
rm "$T/ioreg.out"
rm -rf "$T/arm"; cp -R "$BV" "$T/arm"; sed -i 's/^ARCH x86_64/ARCH arm64/; s/^SYM .*/SYM _OBJC_CLASS_$_Other/' "$T/arm/Contents/MacOS/NVGMetal"
out=$("$I" ws "$T/arm") && rc=0 || rc=$?; ok "ws: wrong class and arch" '[ $rc -ne 0 ] && [[ $out == *"does not define _OBJC_CLASS_\$_NVGMTLDevice"* && $out == *"arch '"'"'arm64'"'"'"* ]]'
out=$("$I" restore) ; ok "restore back to v2 after the validation install" '[ "$(v)" = v2 ] && [ ! -e "$TG/Contents/Resources/probe-claims.txt" ]'
ok "nothing was deleted: every backup still there" '[ $(ls -d "$BKD"/*/ | wc -l) -ge 6 ]'

# ---- only the newest 3 backups are kept ------------------------------------------------------------------------------
unset NVGMETAL_BACKUPS_KEEP
n=$(ls -d "$BKD"/*/ | wc -l)
out=$("$I" install "$B2"); ok "the same bundle again: no new backup" '[[ $out == *"already installed"* ]] && [ $(ls -d "$BKD"/*/ | wc -l) -eq $n ]'
out=$("$I" install "$B1"); ok "install keeps 3 backups" '[ $(ls -d "$BKD"/*/ | wc -l) -eq 3 ] && [ -d "$(cat "$BKD/LAST")/NVGMetal.bundle" ]'
out=$("$I" restore); ok "restore after pruning -> v2" '[ "$(v)" = v2 ] && nvgb_verify "$TG" > /dev/null'
ok "restore deletes nothing" '[ $(ls -d "$BKD"/*/ | wc -l) -eq 4 ]'
out=$("$I" uninstall); ok "uninstall keeps 3 backups" '[ $(ls -d "$BKD"/*/ | wc -l) -eq 3 ]'
out=$("$(cat "$BKD/LAST")/restore.sh"); ok "the newest backup still restores" '[ "$(v)" = v2 ]'

echo "test_install: $pass checks, $fail failures"
[ $fail -eq 0 ] && echo "NVGMETAL_INSTALL_TEST PASS" || { echo "NVGMETAL_INSTALL_TEST FAIL"; exit 1; }
