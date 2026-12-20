#!/bin/bash
# Host test of tools/xnvg (Linux or Mac, no root): fake macOS commands, then "estado" on a healthy and on a broken Mac.
set -u
X=$(cd "$(dirname "$0")/../.." && pwd); T=$(mktemp -d); trap 'rm -rf "$T"' EXIT; F=$T/bin; mkdir -p "$F"
mk() { printf '#!/bin/sh\n%s\n' "$2" > "$F/$1"; chmod +x "$F/$1"; }
mk sw_vers 'case "$1" in -buildVersion) echo "${FAKE_BUILD:-24H241}";; *) echo 15.8.3;; esac'
mk system_profiler 'printf "      VRAM (Total): 8 GB\n      Vendor: NVIDIA (0x10de)\n      Device ID: 0x2d83\n      Metal: Supported\n"'
mk kmutil '[ -n "${FAKE_NOKEXT:-}" ] && exit 0; for k in NVGRM NVGDisplay NVGFramebuffer NVGAccelerator; do echo "com.theformidable.xnu-nvg.$k (1)"; done'
mk kextstat 'exit 0'
mk ioreg 'case "$*" in *XnuNvgRM*) echo "  \"xnvg-xid\" = {\"count\"=${FAKE_XID:-0},\"last\"=0}";; *NVGAccelerator*) echo "  \"MetalPluginName\" = \"../../../Library/GPUBundles/NVGMetal\"";; esac'
mk sysctl 'echo "-v keepsyms=1 debug=0x100 xnvg=1 xnvgcrumb=1 ${FAKE_BA:-}"'
fail=0; run() { PATH=$F:/usr/bin:/bin bash -c "sed 's#^PATH=.*#PATH=$F:/usr/bin:/bin#' '$X/tools/xnvg' > '$T/xnvg'; bash '$T/xnvg' estado" 2>&1; }
chk() { if printf '%s\n' "$out" | grep -q "$2"; then echo "PASS $1"; else echo "FAIL $1"; printf '%s\n' "$out"; fail=1; fi; }
out=$(run); chk "todo bien: kexts" "OK     kext XnuNvgRM cargado"; chk "todo bien: xid" "0 errores de GPU"; chk "todo bien: plugin" "WindowServer usa NVGMetal"; chk "gpu" "NVIDIA 0x2d83 · 8 GB · Metal: Supported"
out=$(FAKE_NOKEXT=1 run); chk "sin kexts: fallo" "FALLO  kext NVGAccelerator no cargado"; chk "sin kexts: resumen" "fallos"
out=$(FAKE_XID=3 run); chk "xid" "3 errores de GPU"
out=$(FAKE_BA="amfi_get_out_of_my_way=1" run); chk "amfi" "AMFI apagado"
out=$(FAKE_BUILD=25A1 run); chk "build" "solo está validado 24H241"
out=$(PATH=$F:/usr/bin:/bin bash "$X/tools/xnvg" nada 2>&1); chk "orden desconocida" "orden desconocida"
[ $fail = 0 ] && echo "TEST_XNVG PASS" || { echo "TEST_XNVG FAIL"; exit 1; }
