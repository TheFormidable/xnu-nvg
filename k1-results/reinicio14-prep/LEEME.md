# reinicio14-usb: un reinicio con todo (final49, NVGA 0.6.53, NVGFB 0.1.13, NVGRM con DDC/CI)

Preparado el 19-dic en wt-diario, sin sudo y sin instalar nada, desde la punta 4b3b73d6. Lleva, entre otros:
- ff606aca: NVGMetal abre el VkDevice con el primer trabajo de GPU (dispositivo perezoso, opción A de Isaac: menos VRAM en reposo).
- 60d9907a: el asignador crece en bloques de 8, 16, 32 y luego 64 MiB por tipo de memoria.
- be38d305 PB13: DDC/CI por el RM (NVGRM con adaptadores I2C, NVGFB 0.1.13 doI2CRequest).
- 07960ee1 / c0ffb56f PA4: el copy engine lee y escribe las páginas de la IOSurface sin staging (NVGA 0.6.53 + NVGRM).
- 21ed5c39 PB14: atributos de color de la conexión como la referencia (NVGFB).
- 529d09ca PA7: NVGVideo escribe cada fotograma directamente en las páginas de la IOSurface.
- bf9112ac: NVGVideo acepta H.264 Main (screencapture -v lo pide; antes -12900 y A4 colgado).
- d472ab8b: NVG_CRASH_LOG también captura SIGTRAP (GPU process de Claude, exit code 5).
- 4b3b73d6: chat-qwen.command usa CUDA Unified Memory por defecto.

Kexts desde HEAD (b/kexts-build.out):
- XnuNvgRM --uvm: K1 BUILD PASS. NVGA 0.6.53: A3m BUILD PASS, check_kpi 0 no enlazables (compilado en /private/tmp).
- NVGDisplay: D2 BUILD PASS (idéntico bit a bit a reinicio13). NVGFB 0.1.13: kmutil resolvió todo.
Bundle de usuario final49 (en build/final49):
- test_abi_runtime 0 FAIL; NVGVideoDecoder.bundle recompilado desde HEAD.
- Con el cerrojo: compute 63/63, reflect 0 fallos, 56 PASS / 1 FAIL / 2 SKIP en 125 s; NGX 16/16 Init 0x1; REFUSED solo los conocidos.
- El FAIL es M27 (pretrans, A 684 ms / B 541 ms; pide B 1,5 veces más rápida). final48 da lo mismo en este arranque
  (A 867 / B 550), así que es del arranque o la carga, no de final49 (k1-results/final49-*/50-mtl-sondas/pretrans-repeticion.txt).
- A4 (screencapture -v) no se puede probar sin instalar: el codificador sale del bundle instalado (final48). Probar tras el arranque.
- Firma B2 + b2_sign_extra: CHECK PASS. Resultados en k1-results/final49-20261219-211840.
- Vulkan para apps: sin cambios (vkapps 751f1f3c, vkredirect c218c86c, ya instalados); `vulkan-apps.sh --install` es opcional.

## Contenido (sha256 del ejecutable)
| pieza | versión | sha256 |
|---|---|---|
| XnuNvgRM.kext | 620.70.06 (--uvm) | `e731009e996d0d15cc7fe7849e52c6f64752a0f3852d7984008d0440f8112dc6` |
| NVGDisplay.kext | 620.70.06 | `e94ce7c0a60bf97a33462d2b6ab642f121853673d8755db6c42f1884fadeed37` |
| NVGAccelerator.kext | 0.6.53 | `d8f79fa4a281aaa187f2387059bc770b67eeb10d600deeff9a5da31a68e931ca` |
| NVGFramebuffer.kext | 0.1.13 | `3fa8d23d73fa2f3d58b6e47470d8c711f2b7f65832ab074227cdf8ba81c3edb8` |
| NVGMetal.bundle frontal (B2) | final49 | `5f1e07f633283764fbffb83cc296281a2eb6192d8c17da5cd8a9304c5efce50a` |

El resto (NVGGL y VT) está en ../final49/SHA256SUMS.txt.

## boot-args
Las mismas de antes: `-nvkmsnosmooth ipc_control_port_options=0 -v keepsyms=1 debug=0x100 xnvg=1 xnvgcrumb=1`.

## Comando único (Isaac)
```
cd ~/xnu-nvg-work/wt-diario && diskutil info disk3s1 | grep -q 'Volume Read-Only: *No' && sudo tools/tanda_final.sh instalar build/reinicio14-usb && sudo tools/install/b2_usb.sh /Volumes/EFI && sudo tools/vulkan-apps.sh --install
```
Salida esperada:
- NVGMETAL_INSTALL PASS ... frontal 5f1e07f633283764, y NVGGL_INSTALL PASS;
- NVGA 0.6.53 y NVGFB 0.1.13 en la aux KC, y XnuNvgRM y NVGDisplay con enabled=true;
- TANDA INSTALADA, `B2_USB PASS` y vulkan-apps instalado.

Luego reinicia desde el menú Apple y elige la USB con F12.

## env.txt
/Users/Shared/xnu-nvg/env.txt tiene hoy `NVG_CRASH_LOG=1` y `NVG_HANG_TRACE=Claude Helper` (vigilante del GPU process de
Claude). `NVG_RECOVER` ya no está (alguien la quitó a las 17:06), así que WindowServer arrancará sin recuperación.
Para activarla: añade `NVG_RECOVER=1` antes de reiniciar.

## Vuelta atrás
- B2: `sudo cp /Volumes/EFI/EFI/OC/config.plist.antes-b2 /Volumes/EFI/EFI/OC/config.plist`
- Si no arranca: F12 y elige el disco interno.
- Todo: `sudo tools/tanda_final.sh vuelta-atras build/reinicio14-usb`
- Vulkan para apps: `sudo tools/vulkan-apps.sh --remove`

## Pruebas tras el arranque (sin pasos que esperen un Enter: </dev/null; nunca con un juego abierto)
1. Yo: el estado (boot-args, 4 kexts, XnuNvgUVMFault, AMFI, Xid, pánicos, frontal 5f1e07f6, vulkan-apps --status).
2. Yo, con el cerrojo: `tools/tanda_final.sh pruebas </dev/null`, compute, reflect, REFUSED y NGX X/Y.
   A4 debe pasar ahora (bf9112ac); M27 a vigilar.
3. VRAM en reposo con el dispositivo perezoso: `tools/nvg-smi` (reinicio13: 1232/7759 MiB) y «NVGMetal: idle … given back».
4. DDC/CI (PB13): brillo del monitor por DDC.
5. Qwen 33/33 capas con CUDA Unified Memory (chat-qwen.command).
6. Isaac: No Man's Sky y Minecraft con Vulkan; vigilar la ventana de Claude (GPU process).
