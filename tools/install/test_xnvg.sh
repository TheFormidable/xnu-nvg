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
out=$(FAKE_BUILD=25A1 run); chk "build" "25A1: no verificado"
out=$(FAKE_BUILD=25G450 run); chk "build 26" "26.7.5 25G450, versión probada"
out=$(PATH=$F:/usr/bin:/bin bash "$X/tools/xnvg" nada 2>&1); chk "orden desconocida" "orden desconocida"
# the report says whether CUDA starts, and at which step it does not
smi() { printf '#!/bin/sh\n%s\n' "$1" > "$T/smi"; chmod +x "$T/smi"; NVG_SMI=$T/smi CU=$(id -un) bash -c 'f=$(sed -n "/^prueba_cuda() {/,/^}/p" "$0"); eval "${f//alarm 30/alarm 1}"; prueba_cuda' "$X/tools/xnvg" 2>&1; }
out=$(smi 'echo "CUDA_CHECK PASS $1"'); chk "informe: CUDA arranca" "CUDA_CHECK PASS --cuda-check"
out=$(smi 'echo "CUDA_CHECK FAIL cuInit, CUDA error 304"; exit 1'); chk "informe: CUDA no arranca, y por qué" "FAIL cuInit, CUDA error 304"
out=$(smi 'echo "CUDA_CHECK cuInit 0"; exec sleep 5'); chk "informe: CUDA se queda parado" "no terminó"
out=$(NVG_SMI=/no/hay CU=x bash -c 'f=$(sed -n "/^prueba_cuda() {/,/^}/p" "$0"); eval "$f"; prueba_cuda' "$X/tools/xnvg"); chk "informe: sin CUDA" "no está instalada"
# compatible: the supported Mac passes; each unsupported thing is refused with its reason
V=$T/usb; mkdir -p "$V/EFI/OC/Kexts/Lilu.kext"; : > "$V/EFI/OC/config.plist"
mk uname 'echo ${FAKE_ARCH:-x86_64}'
mk ioreg 'for g in ${FAKE_GPUS-832d0000}; do printf "+-o GFX@0  <class IOPCIDevice>\n    {\n      \"vendor-id\" = <de100000>\n      \"device-id\" = <$g>\n      \"class-code\" = <00000300>\n    }\n"; done
printf "+-o HDA@0  <class IOPCIDevice>\n      \"vendor-id\" = <de100000>\n      \"device-id\" = <be220000>\n      \"class-code\" = <00030400>\n"'
mk diskutil 'case "$1" in list) echo "   1:  EFI EFI  200 MB  disk2s1";; info) echo "   Mount Point:  '"$V"'"; echo "   Protocol:  ${FAKE_PROTO:-USB}";; esac'
mk PlistBuddy 'case "$2" in *NVRAM:Delete*) echo "${FAKE_DEL-boot-args csr-active-config}";; *:boot-args*) echo "${FAKE_ARGS--v}";; *csr-active-config*) printf "${FAKE_CSR-\\103\\012\\000\\000}\n";; *DeviceProperties*) printf "%b" "${FAKE_DP-}";; *SecureBootModel*) echo "${FAKE_SBM-Disabled}";; *ResizeApple*) echo -1;; *) echo "  BundlePath = ${FAKE_KADD-Lilu.kext}";; esac'
# bash 3.2 (macOS) brace-expands a sed address nested in "$(...)": the functions go to a variable first
comp() { PATH=$F:/usr/bin:/bin X=$X XNVG_PLISTBUDDY=$F/PlistBuddy bash -c 'die() { echo "$*"; exit 1; }; R= N=; f=$(sed -n "/^usb_efi() {/,/^}/p;/^interno_efi() {/,/^}/p;/^efi_oc() /p;/^marcar_efi() {/,/^}/p;/^nvidia_gpus() {/,/^}/p;/^csr_hex() {/,/^}/p;/^efi_revisar() {/,/^}/p;/^compatible() {/,/^}/p;/^gpu_nombre() /p;/^gpu_serie50() /p;/^VOLVER_NEGRO=/p" "$0"); eval "$f"; compatible usb && echo SI' "$X/tools/xnvg" 2>&1; }
out=$(comp); chk "compatible: RTX 5050" "^SI$"
out=$(FAKE_BUILD=25A1 comp); chk "otro macOS 26: avisa" "(25A1): no verificado"; chk "otro macOS 26: y sigue" "^SI$"
out=$(FAKE_BUILD=23H1 comp); chk "rechaza macOS 14" "compilado para macOS 15 y 26"
out=$(FAKE_BUILD=25G450 comp); chk "compatible: macOS 26.7.5" "^SI$"
out=$(FAKE_BUILD=24H350 comp); chk "15.8.5: se admite como no verificado" "(24H350): no verificado"
out=$(FAKE_BUILD=24H350 comp); chk "15.8.5: y sigue" "^SI$"
out=$(FAKE_ARCH=arm64 comp); chk "rechaza arm64" "no es x86_64"
out=$(FAKE_GPUS=82280000 comp); chk "RTX 4060: se admite como no verificada" "RTX 4060 (0x2882): no verificada"
out=$(FAKE_GPUS=82280000 comp); chk "RTX 4060: y sigue" "^SI$"
# every series the driver takes, on both systems (Isaac 1-ene: every candidate): GTX 16, RTX 20, 30, 40 and 50
for g in 1f82 1f08 2503 2882 2d83 2b85; do for b in 24H350 25G450; do
  out=$(FAKE_BUILD=$b FAKE_GPUS=${g#??}${g%??}0000 comp); chk "serie: 0x$g en $b" "^SI$"
done; done
out=$(FAKE_GPUS=84130000 comp); chk "rechaza lo que 620.85.02 no lleva" "0x1384: el driver de NVIDIA 620.85.02 no la admite"
gpu() { X=$X G=$1 bash -c 'f=$(sed -n "/^gpu_nombre() /p;/^gpu_serie50() /p;/^gpu_arquitectura() /p;/^VOLVER_NEGRO=/p;/^acepta_gpu() {/,/^}/p" "$0"); eval "$f"; nvidia_gpus() { echo "$G"; }; persona() { echo root; }; aviso() { echo "$*"; }; acepta_gpu && echo SIGUE' "$X/tools/xnvg" </dev/null 2>&1; }
out=$(gpu 2d83); chk "aceptar: la 5050 no pregunta" "^SIGUE$"
out=$(gpu 2882); chk "aceptar: fuera de la serie 50 sin respuesta no sigue" "sin aceptar"
out=$(XNVG_SIN_VERIFICAR=si gpu 2882); chk "aceptar: con XNVG_SIN_VERIFICAR=si sigue" "^SIGUE$"
out=$(FAKE_GPUS= comp); chk "rechaza sin NVIDIA" "no hay ninguna tarjeta"
out=$(FAKE_GPUS="832d0000 852b0000" comp); chk "dos GPU: avisa" "AVISO hay 2 tarjetas"; chk "dos GPU: y sigue" "^SI$"
out=$(gpu "2d83
2b85"); chk "dos GPU: pregunta" "sin aceptar"
out=$(FAKE_PROTO=SATA comp); chk "OpenCore en disco interno se admite" "^SI$"
out=$(PATH=$F:/usr/bin:/bin bash -c 'f=$(sed -n "/^marcar_efi() {/,/^}/p" "$0"); eval "$f"; marcar_efi /x; echo "I=${NVG_K1_INTERNO:-no}"' "$X/tools/xnvg"); chk "USB: no marca interno" "^I=no$"
out=$(FAKE_PROTO=SATA PATH=$F:/usr/bin:/bin bash -c 'f=$(sed -n "/^marcar_efi() {/,/^}/p" "$0"); eval "$f"; marcar_efi /x; echo "I=${NVG_K1_INTERNO:-no}"' "$X/tools/xnvg"); chk "disco: marca interno" "^I=1$"
out=$(FAKE_DEL=csr-active-config comp); chk "rechaza sin NVRAM Delete" "NVRAM > Delete"
out=$(FAKE_KADD=Otro.kext comp); chk "sin Lilu: avisa" "sin Lilu.kext"; chk "sin Lilu: y sigue" "^SI$"
out=$(FAKE_ARGS="-v -wegnoegpu" comp); chk "EFI: -wegnoegpu se quita al instalar" "boot-args: -wegnoegpu apaga"; chk "EFI: -wegnoegpu no impide instalar" "^SI$"
out=$(FAKE_GPUS= FAKE_BA="-v -wegnoegpu" comp); chk "tarjeta oculta por -wegnoegpu: sigue" "^SI$"
out=$(FAKE_ARGS="-v nvgfb=0" comp); chk "EFI: nvgfb=0 se quita al instalar" "nvgfb=0 apaga"
out=$(FAKE_CSR="\\000\\000\\000\\000" comp); chk "EFI: rechaza SIP entero" "no rebaja SIP"
out=$(FAKE_DEL=boot-args comp); chk "EFI: rechaza csr fuera de Delete" "csr-active-config falta en NVRAM > Delete"
out=$(FAKE_DP="Dict {\n    PciRoot(0x0)/Pci(0x1,0x0)/Pci(0x0,0x0) = Dict {\n        disable-gpu = 1\n    }\n}\n" comp); chk "EFI: rechaza disable-gpu en la tarjeta" "desactiva o disfraza"
out=$(FAKE_DP="Dict {\n    PciRoot(0x0)/Pci(0x2,0x0) = Dict {\n        disable-gpu = 1\n    }\n}\n" comp); chk "EFI: la integrada puede estar apagada" "^SI$"
out=$(FAKE_SBM=Default comp); chk "EFI: SecureBootModel solo avisa" "AVISO SecureBootModel Default"

# CUDA, part of every install: the same commands as the engine packages, as the user, pinned to the package's commit
C=$T/cu; mkdir -p "$C/pkg" "$C/home"; echo abc123 > "$C/pkg/COMMIT"
mk xcrun 'exit ${FAKE_NOCLT:-0}'; mk xcode-select 'echo CLT'; mk df 'printf "h\nd 1 1 ${FAKE_FREE:-100}\n"'
mkdir -p "$C/pkg/tools"; for p in xnvg-cuda cuda-sistema.sh; do printf '#!/bin/sh\necho "%s $*" >> %s/log\n[ "%s $1" != "${FALLA:-}" ]\n' "$p" "$C" "$p" > "$C/pkg/tools/$p"; chmod +x "$C/pkg/tools/$p"; done
mk git 'echo "git $*" >> '"$C"'/log; case "$1 $2" in "init -q") mkdir -p "$3/.git" "$3/tools"; cp '"$C"'/pkg/tools/* "$3/tools/";; esac'
cu() { rm -rf "$C/home/xnu-nvg-motores" "$C/home/.xnvg-licencias" "$C/log"; cuq "$@"; }
cuq() { PATH=$F:/usr/bin:/bin X=$C/pkg H=$C/home S=$C/state ST=$C/instalado XNVG_ACEPTO=${ACEPTO-si} bash -c 'id() { echo me; }; como_usuario() { "$@"; }; persona() { echo me; }; f=$(sed -n "/^cuda() {/,/^}/p;/^cuda_hecha() {/,/^}/p;/^cuda_compilar() {/,/^}/p;/^con_clt() /p;/^cuda_fuera() {/,/^}/p;/^acepta() {/,/^}/p;/^licencias() /,/^}/p" "$0" | sed "s#\$(eval echo \"~\$CU\")#\$H#;s#h=\$(eval echo \"~\${SUDO_USER:-\$(id -un)}\")#h=\$H#"); eval "$f"; "$@"' "$X/tools/xnvg" "${@:-cuda}" 2>&1; }
out=$(cu; cat "$C/log"); chk "cuda: baja la versión del paquete" "fetch -q --depth 1 origin abc123"; chk "cuda: ejecuta setup completo, con extras" "^xnvg-cuda setup$"
R=$C/home/xnu-nvg-motores/xnu-nvg
out=$(grep -v '^git' "$C/log" | tr '\n' ';'); chk "cuda: la prepara y la pone a la vista de cualquier programa, en ese orden" "^xnvg-cuda setup;cuda-sistema.sh poner $R/vendor-local/cuda-sdk;$"
out=$(FALLA="xnvg-cuda setup" cu; echo "rc=$?"; cat "$C/log"); chk "cuda: si no se prepara, falla" "^rc=1$"; if grep -q sistema "$C/log"; then echo "FAIL cuda: puso los enlaces sin prepararla"; fail=1; else echo "PASS cuda: y no pone nada"; fi
out=$(FALLA="cuda-sistema.sh poner" cu; echo "rc=$?"; cat "$C/log"); chk "cuda: con otro CUDA en su sitio, falla y lo dice el resumen" "^rc=1$"
cu > /dev/null; rm "$C/log"
out=$(cuq cuda_fuera volver; cat "$C/log" | tr '\n' ';'); chk "cuda: la vuelta atrás la quita del sistema" "^cuda-sistema.sh volver;$"
rm -rf "$R" "$C/log"; out=$(cuq cuda_fuera quitar; echo "rc=$?"; cat "$C/log"); chk "cuda: quitar, sin el árbol" "^cuda-sistema.sh quitar$"; chk "cuda: y sin error" "^rc=0$"
out=$(FAKE_NOCLT=1 cu); chk "cuda: sin Command Line Tools avisa" "faltan las Command Line Tools"
# without them and with CUDA compiled in the package: NVIDIA's files are fetched and it is put, with no git and no setup
mkdir -p "$C/pkg/cuda/runtime"; : > "$C/pkg/cuda/NVIDIA.links"
printf '%s  vendor-local/1.2.3/libx.so\n' "$(echo nv | shasum -a 256 | awk '{print $1}')" > "$C/pkg/cuda/NVIDIA.sha256"
printf '#!/bin/sh\necho nv > "$1/libx.so"\n' > "$C/pkg/tools/cuda-toolkit.sh"
out=$(FAKE_NOCLT=1 cu; cat "$C/log"); chk "cuda ya compilada: se pone sin compilar" "^cuda-sistema.sh poner-hecho $C/pkg/cuda "
if grep -qE "^git|xnvg-cuda" "$C/log"; then echo "FAIL cuda ya compilada: no usa git ni setup"; fail=1; else echo "PASS cuda ya compilada: no usa git ni setup"; fi
printf '#!/bin/sh\necho otra > "$1/libx.so"\n' > "$C/pkg/tools/cuda-toolkit.sh"
out=$(FAKE_NOCLT=1 cu; echo "rc=$?"); chk "cuda ya compilada: un archivo distinto no se pone" "falta NVIDIA-Linux"
# the driver's own files come out of the .run; the decompressor's path has a space ("Application Support")
Z="$C/Application Support"; mkdir -p "$Z" "$C/run" "$C/home/Downloads"; printf '#!/bin/sh\nexec cat\n' > "$Z/nvg_unzstd"; chmod +x "$Z/nvg_unzstd"
echo drv > "$C/run/liby.so"; { printf '#!/bin/sh\nskip=3\n'; tar -cf - -C "$C/run" liby.so; } > "$C/home/Downloads/NVIDIA-Linux-x86_64-1.2.3.run"
printf '%s  vendor-local/1.2.3/liby.so\n' "$(echo drv | shasum -a 256 | awk '{print $1}')" > "$C/pkg/cuda/NVIDIA.sha256"
rm -rf "$C/home/Library"; out=$(NVG_UNZSTD="$Z/nvg_unzstd" FAKE_NOCLT=1 cu; cat "$C/log"); chk "cuda ya compilada: saca del .run con espacios en la ruta" "^cuda-sistema.sh poner-hecho $C/pkg/cuda "
# complete package: one file beside it, the other in the payload under another name; neither the network nor the toolkit script
rm -rf "$C/home/Downloads"; printf '#!/bin/sh\necho toolkit >> %s/log; exit 1\n' "$C" > "$C/pkg/tools/cuda-toolkit.sh"
mkdir -p "$C/pkg/cuda/vendor-local/1.2.3" "$C/pkg/payload/b"; echo nv > "$C/pkg/cuda/vendor-local/1.2.3/libx.so"; echo drv > "$C/pkg/payload/b/liby.so"
hs() { shasum -a 256 | awk '{print $1}'; }; printf '%s  b/liby.so\n' "$(echo drv | hs)" > "$C/pkg/payload/SHA256SUMS"
printf '%s  vendor-local/1.2.3/libx.so\n%s  vendor-local/1.2.3/liby.so\n' "$(echo nv | hs)" "$(echo drv | hs)" > "$C/pkg/cuda/NVIDIA.sha256"
out=$(FAKE_NOCLT=1 cu; echo "rc=$?"; cat "$C/log"); chk "paquete completo: CUDA sin red" "^cuda-sistema.sh poner-hecho $C/pkg/cuda "; chk "paquete completo: y bien" "^rc=0$"
if grep -qE "^git|xnvg-cuda|toolkit" "$C/log"; then echo "FAIL paquete completo: usó la red"; fail=1; else echo "PASS paquete completo: no baja nada"; fi
out=$(NVG_CUDA_PREFIX=$C/no FALLA="xnvg-cuda setup" cu; echo "rc=$?"; cat "$C/log"); chk "paquete completo: si no se puede compilar, pone la del paquete" "^cuda-sistema.sh poner-hecho"
echo mal > "$C/pkg/payload/b/liby.so"; out=$(FAKE_NOCLT=1 cu; echo "rc=$?"); chk "paquete completo: un archivo dañado no se pone" "^rc=1$"
rm -rf "$C/pkg/cuda"
out=$(FAKE_FREE=3 cu); chk "cuda: sin disco avisa" "hacen falta 20 GB"
out=$(ACEPTO= cu </dev/null); chk "licencias: sin aceptar no se baja nada" "Faltan por aceptar"
[ ! -e "$C/log" ] && echo "PASS licencias: sin git ni setup" || { echo "FAIL licencias: bajó sin aceptar"; fail=1; }

# the double-click apps: a failed order must not end as a success
if "$(cd "$(dirname "$0")/.." && pwd)/xnvg" app orden-que-no-existe >/dev/null 2>&1; then echo "FAIL app: un fallo sale como éxito"; fail=1; else echo "PASS app: el fallo se ve"; fi

# old copies: only what neither the installed version nor "volver" needs
Z=$T/lim; for x in tandas/vieja tandas/actual paquete/cand13 paquete/cand14 nvgmetal-backups/20260101T000000Z nvgmetal-backups/20260102T000000Z nvgmetal-backups/20260103T000000Z nvggl-previo-1 nvggl-previo-2 usb-previo-1 usb-previo-2 firmware descargas; do mkdir -p "$Z/$x"; done
printf 'dir=%s\nusbbak=%s\n' "$Z/tandas/actual" "$Z/usb-previo-2" > "$Z/instalado.txt"
printf '%s\n%s\n' "$Z/nvgmetal-backups/20260102T000000Z/restore.sh" "sudo \"$Z/nvggl-previo-2/restore.sh\"" > "$Z/tandas/actual/vuelta-atras.txt"
echo "$Z/nvgmetal-backups/20260103T000000Z" > "$Z/nvgmetal-backups/LAST"
out=$(S=$Z ST=$Z/instalado.txt X=$Z/paquete/cand14 bash -c 'f=$(sed -n "/^sobrantes() {/,/^}/p" "$0"); eval "$f"; sobrantes' "$X/tools/xnvg" | sed "s#^$Z/##" | tr '\n' ' ')
chk "limpieza: solo lo que sobra" "^tandas/vieja paquete/cand13 nvgmetal-backups/20260101T000000Z nvggl-previo-1 usb-previo-1 $"

L=$(mktemp -d); mkdir -p "$L/bin"; ln -s "$(cd "$(dirname "$0")/.." && pwd)/xnvg" "$L/bin/xnvg"
if bash -x "$L/bin/xnvg" ayuda 2>&1 | grep -q "^+* *X=$(cd "$(dirname "$0")/../.." && pwd)$"; then echo "PASS el enlace /usr/local/bin/xnvg halla su paquete"; else echo "TEST_XNVG FAIL enlace"; exit 1; fi
rm -rf "$L"
# an update over an installed version: "volver" leaves that version's record as the installed one
V=$T/vp; mkdir -p "$V/old/tools"; : > "$V/old/tools/xnvg"; chmod +x "$V/old/tools/xnvg"
prev() { ST=$V/instalado X=$X L=$V/old/tools/xnvg bash -c 'f=$(sed -n "/^guardar_previo() {/,/^}/p;/^reponer_previo() {/,/^}/p" "$0"); eval "$f"; readlink() { echo "$L"; }; ln() { echo "ln $*"; }; aviso() { :; }; guardar_previo "$1"; printf "dir=/nueva\nversion=c15\n" > "$ST"; rm "$ST"; reponer_previo /nada; cat "$ST"' "$X/tools/xnvg" "$1" 2>&1; }
printf 'dir=/vieja\nversion=c14\n' > "$V/instalado"; out=$(prev /nueva)
chk "actualizar y volver: vuelve el registro de la anterior" "^version=c14$"; chk "actualizar y volver: y su comando" "ln -sf $V/old/tools/xnvg"
[ $fail = 0 ] && echo "TEST_XNVG PASS" || { echo "TEST_XNVG FAIL"; exit 1; }
