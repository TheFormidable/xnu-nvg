#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# tools/test_check_paquete.sh: tools/check_paquete.sh on fake packages (any OS; the kext symbol check is SKIP off macOS).
set -u
X=$(cd "$(dirname "$0")/.." && pwd -P); C=$X/tools/check_paquete.sh
T=$(mktemp -d); trap 'rm -rf "$T"' EXIT
n=0; f=0
want() { exp=$1; shift; n=$((n+1)); out=$(bash "$C" "$@" 2>&1); rc=$?
  case "$exp:$rc" in pass:0|fail:1) ;; *) f=$((f+1)); echo "FAIL $exp $*: rc=$rc"; echo "$out";; esac; }
mk() { rm -rf "$T/p"; mkdir -p "$T/p/nvgmetal/B.bundle/Contents/MacOS" "$T/p/tools"; echo 620.85.02 > "$T/p/DRIVER"
  printf '\177ELF....NVIDIA 620.85.02....' > "$T/p/nvgmetal/B.bundle/Contents/MacOS/lib.so"
  printf '#!/bin/sh\necho 620.70.06 is the baseline\n' > "$T/p/tools/x.sh"; chmod +x "$T/p/tools/x.sh"; }
mk; want pass "$T/p"
mk; printf '\177ELF..620.70.06..' > "$T/p/nvgmetal/B.bundle/Contents/MacOS/libcuda.so.1"; want fail "$T/p"
mk; : > "$T/p/nvgmetal/libnvidia-glcore.so.620.70.06"; want fail "$T/p"
mk; chmod -x "$T/p/tools/x.sh"; want fail "$T/p"
mk; mkdir -p "$T/p/payload"; mv "$T/p/DRIVER" "$T/p/payload/"; echo 620.70.06 > "$T/p/payload/DRIVER"; want fail "$T/p"
mk; mkdir -p "$T/q"; ln -s "$T/p/nvgmetal" "$T/q/m"; printf '\177ELF 620.70.06' > "$T/p/nvgmetal/z.so"; echo 620.85.02 > "$T/q/DRIVER"; want fail "$T/q"; rm -rf "$T/q"
mk; mkdir -p "$T/p/nvgrm"; want fail "$T/p"
want pass --fuente
# a kext with a dependency outside the package (a Lilu plugin), given in NVG_TEST_PLUGIN, macOS with Command Line Tools only
NM=${NVG_TEST_PLUGIN:-}; LI=${NVG_TEST_LILU:-$HOME/xnu-nvg-work/lilu-sdk/efi/Lilu.kext}
if [ -n "$NM" ] && [ -d "$NM" ] && [ -d "$LI" ] && command -v kmutil >/dev/null; then
  mk; mkdir -p "$T/p/plugin" "$T/lilu" "$T/old"; cp -R "$NM" "$T/p/plugin/"; cp -R "$LI" "$T/lilu/"; cp -R "$LI" "$T/old/"
  /usr/libexec/PlistBuddy -c 'Set :CFBundleVersion 1.1.0' "$T/old/Lilu.kext/Contents/Info.plist"
  NVG_EXTRA_KEXTS=$T/lilu want pass "$T/p"
  NVG_EXTRA_KEXTS=$T/nada want fail "$T/p"
  NVG_EXTRA_KEXTS=$T/old want fail "$T/p"
  mkdir -p "$T/oc/Kexts"; cp -R "$LI" "$T/oc/Kexts/"; printf '<?xml version="1.0"?><plist version="1.0"><dict><key>Kernel</key><dict><key>Add</key><array><dict><key>BundlePath</key><string>Lilu.kext</string><key>Enabled</key><false/></dict></array></dict></dict></plist>' > "$T/oc/config.plist"
  NVG_EXTRA_KEXTS=$T/oc/Kexts want fail "$T/p"
  /usr/libexec/PlistBuddy -c 'Set :Kernel:Add:0:Enabled true' "$T/oc/config.plist"; NVG_EXTRA_KEXTS=$T/oc/Kexts want pass "$T/p"
fi
# a published package holds nothing of NVIDIA's, whatever the file is called
limpio() { rm -rf "$T/s"; mkdir -p "$T/s/payload"; echo 620.85.02 > "$T/s/payload/DRIVER"; printf 'nvidia-data' > "$T/ref"
  printf '%s  firmware/x\n' "$( (command -v shasum >/dev/null 2>&1 && shasum -a 256 "$T/ref" || sha256sum "$T/ref") | awk '{print $1}')" > "$T/s/payload/NVIDIA.sha256"; }
limpio; XNVG_SIN_NVIDIA=1 want pass "$T/s"
limpio; cp "$T/ref" "$T/s/payload/renombrado.dat"; XNVG_SIN_NVIDIA=1 want fail "$T/s"
limpio; printf '\317\372\355\376........__nvg_elf.......' > "$T/s/payload/gemelo.bin"; XNVG_SIN_NVIDIA=1 want fail "$T/s"
limpio; : > "$T/s/payload/nvoptix.bin"; XNVG_SIN_NVIDIA=1 want fail "$T/s"
limpio; : > "$T/s/payload/libnvg_ngx_probe.so"; XNVG_SIN_NVIDIA=1 want fail "$T/s"
# compiled CUDA: our Mach-O re-exports are named like NVIDIA's libraries; only there, only Mach-O, and never a twin or a listed file
R=$T/s/cuda/runtime; stub() { mkdir -p "$R"; printf '\317\372\355\376 reexport' > "$1"; }
limpio; stub "$R/libcuda.so.1"; XNVG_SIN_NVIDIA=1 want pass "$T/s"
limpio; stub "$T/s/payload/libcuda.so.1"; XNVG_SIN_NVIDIA=1 want fail "$T/s"
limpio; mkdir -p "$R"; printf '\177ELF' > "$R/libcuda.so.1"; XNVG_SIN_NVIDIA=1 want fail "$T/s"
limpio; mkdir -p "$R"; printf '\317\372\355\376....__nvg_elf' > "$R/libcuda.so.1"; XNVG_SIN_NVIDIA=1 want fail "$T/s"
limpio; stub "$R/libcuda.so.1"; echo cosa > "$R/otro.dat"; printf '%s  vendor-local/x\n' "$( (command -v shasum >/dev/null 2>&1 && shasum -a 256 "$R/otro.dat" || sha256sum "$R/otro.dat") | awk '{print $1}')" > "$T/s/cuda/NVIDIA.sha256"; XNVG_SIN_NVIDIA=1 want fail "$T/s"
# a crafted VERSION (path or shell syntax) is refused by paquete.sh and compilar.sh before they write anything
mkdir -p "$T/v"
for v in '../x' 'a/b' 'a;id' '$(id)' 'a b' '"q' '-x' 'a..b'; do
  for c in "paquete.sh $T/v" compilar.sh; do
    n=$((n+1)); if bash "$X/tools/${c%% *}" $([ "$c" = compilar.sh ] || echo "$T/v") "$v" 2>&1 | grep -q 'versión no válida'; then :; else f=$((f+1)); echo "FAIL ${c%% *} aceptó la versión $v"; fi
  done
done
[ $f = 0 ] && echo "TEST_CHECK_PAQUETE PASS $n/$n" || { echo "TEST_CHECK_PAQUETE FAIL $f/$n"; exit 1; }
