# reinicio15-usb: primer reinicio con NVIDIA 620.85.02 (final51)

Preparado el 21-dic en wt-diario (rama claude/nvga-24H241, punta cae16628: lleva bb6eefbe, c288b8c2, 8c66579b, 486a6319 NVGVideo, 21556ba teselado y a24ed91c PA5), sin sudo, sin GPU y sin instalar nada.
Todo es 620.85.02: OGKM f6913565 (tag firmado 620.85.02), .run oficial (sha256 7e4d8a1e…, verificado), firmware GSP
extraído del .run (FIRMWARE_PROFILE PASS, 4 ficheros), cierre vendor-local/620.85.02 dentro del bundle.

## Qué se ha hecho
- `python3 prepare_driver.py --version 620.85.02 --download` y OGKM en vendor-local/ogkm-620.85.02 (doc docs/NVIDIA-620-85.02.md).
- vendor-local/620.85.02 completado con lo que no trae el .run (copiado de 620.70.06, independiente de la versión):
  libcudart.so.12, libnvrtc.so.12, libnvrtc-builtins.so.12.9, libcublas.so.12, libcublasLt.so.12, libnvJitLink.so.12,
  libnvfatbin.so.12 (toolkit CUDA 12.9), libnvidia-ngx-dlss.so.310.9.16, libnvidia-ngx-dlssd.so.310.9.16, libnvg_ngx_probe.so.
  nvoptix.bin sacado del .run 85.02 (sin ejecutarlo): fe7293e0…, igual byte a byte al de 70.06.
- `NVG_DRIVER_VERSION=620.85.02 tools/build-independent.sh all` con salida en b/. Arreglos que hicieron falta (bb6eefbe):
  native/prepare_inproc_inventory.sh, elf_first_exec.py, pending_diagnostic.py y native_bind.py fijaban 620.70.06;
  libnvidia-eglcore 85.02 importa sched_getscheduler (nuevo: nvg_sched_getscheduler en text_time_bridge.c + abi_support.py);
  make_bundle.sh cogía el primer nvg-closure-*.manifest de build/ (el de 70.06) en vez del de la versión que se compila.
- Resultado: K1 BUILD PASS (XnuNvgRM --uvm), D2 BUILD PASS, NVGA A3m BUILD PASS (check_kpi 0 no enlazables),
  NVGAControl A3a BUILD PASS, NVGFB (kmutil todo resuelto), NVGMETAL_BUILD/PACK PASS (driver 620.85.02),
  NVGGL y NVGVideo desde HEAD (74882c1a, bc7e9388, 0b9bd0b7 dentro), test_abi_runtime 0 FAIL,
  pruebas host `build-independent.sh test`: NVG_TEST PASS (abi-runtime-load, abi-unit, tls, rmt-abi, s3-host, nvml-fixture,
  ngi-refusal, air2nvvm-fixtures). Firma B2 + b2_sign_extra: CHECK PASS.
- Ninguna pieza tiene cadenas 620.70.06; todas llevan 620.85.02.
- 21-dic 22:3x: rehecho a la punta cae16628 como final51 (runtime, NVGMetal, NVGGL, NVGVideo); los kexts salen idénticos
  bit a bit (sus carpetas no tienen commits nuevos desde 4736c73a). test_abi_runtime 0 FAIL, firma B2 PASS.
- La tanda en GPU NO se ha hecho: el RM cargado es 70.06 y NVGA rechaza versiones distintas. Va después del arranque.
- Vulkan para apps sin cambios (vkapps 751f1f3c, vkredirect c218c86c).

## Contenido (sha256 del ejecutable)
| pieza | versión | sha256 |
|---|---|---|
| XnuNvgRM.kext (--uvm) | 620.85.02 | `8819679d3a82a12ae1fc6dc319e8c944ebef605b93b661fa81b78d87584416c6` |
| NVGDisplay.kext | 620.85.02 | `4600d9e86e37bd92fae48f3b7a91c4760174bed221e3cf57ec07b2ad8a18a86e` |
| NVGAccelerator.kext | 620.85.02 | `294913c679d843c3508848397195ea1c529e4e4351b2ece61580e50a7dd99720` |
| NVGFramebuffer.kext | 0.1.13 (KAPI 620.85.02) | `c561a58367d994f0c078b8e7d18e9e7a5e61cf24ca43e3fd942433455be2ba29` |
| NVGAControl.kext (compilado, no se instala) | 0.3.0 | `1e643c1117b1cefc5f6da63f156f2c60d222e0ad262ea01a77a93174e7bea477` |
| NVGMetal.bundle frontal (B2) | final51 | `1640c29e897db124ba3a520949930ce694232d6b26e87ee11a882ee9b34e424e` |
| NVGGL | final51 | `fee53f336e60c132ad4ea1768c3c05ac8ef9e2fc325b468355c6259b723a2fef` |
| NVGVideoDecoder | final51 | `cd27f98fb435ee4fa5da334e0c966785bf8a43e4541684bad00ce726c96f6dcd` |

## Firmware
tanda_final.sh instalar NO instala el firmware: XnuNvgRM 85.02 lo lee de
/Library/Application Support/xnu-nvg/firmware/620.85.02/ (NVXNU_FW_DIR). Por eso el comando lleva antes
`sudo kernel/k1/install_firmware.sh 620.85.02` (copia vendor-local/620.85.02/firmware validado; el de 620.70.06 se queda).
El cierre vendor-local/620.85.02 va dentro de NVGMetal.bundle (Contents/vendor-local/620.85.02), así que lo instala nvgmetal_install.

## Comando único (Isaac)
```
cd ~/xnu-nvg-work/wt-diario && diskutil info disk3s1 | grep -q 'Volume Read-Only: *No' && sudo kernel/k1/install_firmware.sh 620.85.02 && sudo tools/tanda_final.sh instalar build/reinicio15-usb && sudo tools/install/b2_usb.sh /Volumes/EFI && sudo tools/vulkan-apps.sh --install
```
Salida esperada: firmware 620.85.02 instalado; NVGMETAL_INSTALL PASS ... frontal 1640c29e897db124, NVGGL_INSTALL PASS;
NVGA 620.85.02 y NVGFB 0.1.13 en la aux KC; XnuNvgRM y NVGDisplay 620.85.02 en la USB con enabled=true; TANDA INSTALADA,
`B2_USB PASS`. Luego reinicia desde el menú Apple y elige la USB con F12.

## env.txt
/Users/Shared/xnu-nvg/env.txt: NVG_CRASH_LOG=1, NVG_HANG_TRACE=Claude Helper, NVGVIDEO_HOST=0 (el vídeo de Angry Birds no parpadea).

## Vuelta atrás (a reinicio14 / 620.70.06)
- B2: `sudo cp /Volumes/EFI/EFI/OC/config.plist.antes-b2 /Volumes/EFI/EFI/OC/config.plist`
- Si no arranca: F12 y elige el disco interno.
- Todo: `sudo tools/tanda_final.sh vuelta-atras build/reinicio15-usb` (el firmware 620.70.06 sigue en su carpeta).
- O reinstalar reinicio14: `sudo tools/tanda_final.sh instalar build/reinicio14-usb && sudo tools/install/b2_usb.sh /Volumes/EFI`.

## Pruebas tras el arranque (sin Enter: </dev/null; nunca con un juego abierto)
1. Yo: versión RM/GSP 620.85.02 en ioreg y log de XnuNvgRM, los 4 kexts, XnuNvgUVMFault, AMFI, Xid, pánicos, frontal 1640c29e.
2. Yo, con el cerrojo: `tools/tanda_final.sh pruebas </dev/null`, compute, reflect, REFUSED, NGX X/Y, vídeo y A4.
3. VRAM en reposo (`tools/nvg-smi`), NVML general (arquitectura: NOT_SUPPORTED hasta auditar 85.02, según el doc).
4. CUDA/UVM y Qwen 33/33; DDC/CI.
5. Isaac: Ajedrez, Angry Birds, Minecraft, No Man's Sky; ventana de Claude.
