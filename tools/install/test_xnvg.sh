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
out=$(FAKE_BUILD=25A1 run); chk "build" "solo se admiten 25G450 y 24H241"
out=$(FAKE_BUILD=25G450 run); chk "build 26" "26.7.5 25G450, versión probada"
out=$(PATH=$F:/usr/bin:/bin bash "$X/tools/xnvg" nada 2>&1); chk "orden desconocida" "orden desconocida"
# compatible: the supported Mac passes; each unsupported thing is refused with its reason
V=$T/usb; mkdir -p "$V/EFI/OC/Kexts/Lilu.kext"; : > "$V/EFI/OC/config.plist"
mk uname 'echo ${FAKE_ARCH:-x86_64}'
mk ioreg 'for g in ${FAKE_GPUS-832d0000}; do printf "+-o GFX@0  <class IOPCIDevice>\n    {\n      \"vendor-id\" = <de100000>\n      \"device-id\" = <$g>\n      \"class-code\" = <00000300>\n    }\n"; done
printf "+-o HDA@0  <class IOPCIDevice>\n      \"vendor-id\" = <de100000>\n      \"device-id\" = <be220000>\n      \"class-code\" = <00030400>\n"'
mk diskutil 'case "$1" in list) echo "   1:  EFI EFI  200 MB  disk2s1";; info) echo "   Mount Point:  '"$V"'"; echo "   Protocol:  ${FAKE_PROTO:-USB}";; esac'
mk PlistBuddy 'case "$2" in *NVRAM:Delete*) echo "${FAKE_DEL-boot-args}";; *) echo "  BundlePath = ${FAKE_KADD-Lilu.kext}";; esac'
# bash 3.2 (macOS) brace-expands a sed address nested in "$(...)": the functions go to a variable first
comp() { PATH=$F:/usr/bin:/bin XNVG_PLISTBUDDY=$F/PlistBuddy bash -c 'die() { echo "$*"; exit 1; }; R= N=; f=$(sed -n "/^usb_efi() {/,/^}/p;/^interno_efi() {/,/^}/p;/^efi_oc() /p;/^marcar_efi() {/,/^}/p;/^nvidia_gpus() {/,/^}/p;/^compatible() {/,/^}/p" "$0"); eval "$f"; compatible usb && echo SI' "$X/tools/xnvg" 2>&1; }
out=$(comp); chk "compatible: RTX 5050" "^SI$"
out=$(FAKE_BUILD=25A1 comp); chk "rechaza otro macOS" "vale 26.7.5 (25G450)"
out=$(FAKE_BUILD=25G450 comp); chk "compatible: macOS 26.7.5" "^SI$"
out=$(FAKE_ARCH=arm64 comp); chk "rechaza arm64" "no es x86_64"
out=$(FAKE_GPUS=841f0000 comp); chk "rechaza GPU no RTX 50" "0x1f84: solo se admite"
out=$(FAKE_GPUS= comp); chk "rechaza sin NVIDIA" "no hay ninguna tarjeta"
out=$(FAKE_GPUS="832d0000 852b0000" comp); chk "rechaza dos GPU" "hay 2 tarjetas"
out=$(FAKE_PROTO=SATA comp); chk "OpenCore en disco interno se admite" "^SI$"
out=$(PATH=$F:/usr/bin:/bin bash -c 'f=$(sed -n "/^marcar_efi() {/,/^}/p" "$0"); eval "$f"; marcar_efi /x; echo "I=${NVG_K1_INTERNO:-no}"' "$X/tools/xnvg"); chk "USB: no marca interno" "^I=no$"
out=$(FAKE_PROTO=SATA PATH=$F:/usr/bin:/bin bash -c 'f=$(sed -n "/^marcar_efi() {/,/^}/p" "$0"); eval "$f"; marcar_efi /x; echo "I=${NVG_K1_INTERNO:-no}"' "$X/tools/xnvg"); chk "disco: marca interno" "^I=1$"
out=$(FAKE_DEL=csr-active-config comp); chk "rechaza sin NVRAM Delete" "NVRAM > Delete"
out=$(FAKE_KADD=Otro.kext comp); chk "rechaza sin Lilu" "falta Lilu"

# CUDA, part of every install: the same commands as the engine packages, as the user, pinned to the package's commit
C=$T/cu; mkdir -p "$C/pkg" "$C/home"; echo abc123 > "$C/pkg/COMMIT"
mk xcrun 'exit ${FAKE_NOCLT:-0}'; mk xcode-select 'echo CLT'; mk df 'printf "h\nd 1 1 ${FAKE_FREE:-100}\n"'
mk git 'echo "git $*" >> '"$C"'/log; case "$1 $2" in "init -q") mkdir -p "$3/.git" "$3/tools"; printf "#!/bin/sh\necho setup \$* \$NVG_TOOLKIT_NO_EXTRAS >> '"$C"'/log\n" > "$3/tools/xnvg-cuda"; chmod +x "$3/tools/xnvg-cuda";; esac'
cu() { rm -rf "$C/home/xnu-nvg-motores" "$C/home/.xnvg-licencias" "$C/log"; PATH=$F:/usr/bin:/bin XNVG_LIBDIR=$C/lib X=$C/pkg H=$C/home S=$C/state XNVG_ACEPTO=${ACEPTO-si} bash -c 'id() { echo me; }; como_usuario() { "$@"; }; persona() { echo me; }; f=$(sed -n "/^cuda() {/,/^}/p;/^acepta() {/,/^}/p;/^licencias() /,/^}/p;/^LIBL=/p;/^CUDA_LIBS=/p;/^enlazar_cuda() {/,/^}/p" "$0" | sed "s#home=\$(eval echo \"~\$CU\")#home=\$H#;s#h=\$(eval echo \"~\${SUDO_USER:-\$(id -un)}\")#h=\$H#"); eval "$f"; cuda' "$X/tools/xnvg" 2>&1; }
out=$(cu; cat "$C/log"); chk "cuda: baja la versión del paquete" "fetch -q --depth 1 origin abc123"; chk "cuda: ejecuta setup completo, con extras" "^setup setup *$"
E=$C/enl; mkdir -p "$E/xnu-nvg/build" "$E/lib"; : > "$E/xnu-nvg/build/libcuda.dylib"; ln -s /otro/libz.dylib "$E/lib/libz.so.1"
XNVG_LIBDIR=$E/lib bash -c 'f=$(sed -n "/^LIBL=/p;/^CUDA_LIBS=/p;/^enlazar_cuda() {/,/^}/p;/^desenlazar_cuda() {/,/^}/p" "$0"); eval "$f"; enlazar_cuda "$1" && [ -L "$LIBL/libcuda.so.1" ] && desenlazar_cuda && [ ! -L "$LIBL/libcuda.so.1" ] && [ -L "$LIBL/libz.so.1" ]' "$X/tools/xnvg" "$E/xnu-nvg/build" && echo "PASS cuda: enlaza y quita solo lo suyo" || { echo "FAIL cuda: enlaces"; fail=1; }
out=$(FAKE_NOCLT=1 cu); chk "cuda: sin Command Line Tools avisa" "faltan las Command Line Tools"
out=$(FAKE_FREE=3 cu); chk "cuda: sin disco avisa" "hacen falta 20 GB"
out=$(ACEPTO= cu </dev/null); chk "licencias: sin aceptar no se baja nada" "Faltan por aceptar"
[ ! -e "$C/log" ] && echo "PASS licencias: sin git ni setup" || { echo "FAIL licencias: bajó sin aceptar"; fail=1; }

# the double-click apps: a failed order must not end as a success
if "$(cd "$(dirname "$0")/.." && pwd)/xnvg" app orden-que-no-existe >/dev/null 2>&1; then echo "FAIL app: un fallo sale como éxito"; fail=1; else echo "PASS app: el fallo se ve"; fi

L=$(mktemp -d); mkdir -p "$L/bin"; ln -s "$(cd "$(dirname "$0")/.." && pwd)/xnvg" "$L/bin/xnvg"
if bash -x "$L/bin/xnvg" ayuda 2>&1 | grep -q "^+* *X=$(cd "$(dirname "$0")/../.." && pwd)$"; then echo "PASS el enlace /usr/local/bin/xnvg halla su paquete"; else echo "TEST_XNVG FAIL enlace"; exit 1; fi
rm -rf "$L"
[ $fail = 0 ] && echo "TEST_XNVG PASS" || { echo "TEST_XNVG FAIL"; exit 1; }
