# reinicio11-usb: un reinicio con todo (CUDA 591d0bb, VRAM b2d601a, NMS 4925600, DLSS, Vulkan para apps, UVM managed)

Preparado el 18-dic sin sudo y sin instalar nada, en wt-diario desde 591d0bb4. Contiene 591d0bb, b2d601a, 4925600, 8a45cfa,
bf2d75cc, c91cc49, f36ffbc, c4f9c36 y 01733cc (este último solo cambia tools/cuda-llama.sh).
- Kexts recompilados desde HEAD: XnuNvgRM --uvm (K1 BUILD PASS, XnuNvgUVMFault) y NVGA 0.6.51 (BUILD PASS, check_kpi limpio).
  Salen idénticos bit a bit a los de reinicio10, porque el kernel no cambió desde bd1116b6. NVGFB 0.1.12 y NVGDisplay, los de reinicio10.
- Bundle de usuario = final40 (908427f3, sustituye a final39: NVML de NVIDIA con GPU_DETACH_IDS 0x216 ya no se rechaza).
  test_abi_runtime 0 FAIL. Con el cerrojo («cerrar-reinicio reinicio11b»): compute 63/63, reflect 25/25, tanda 55 PASS / 0 FAIL / 3 SKIP.
  REFUSED en el log: solo los 16 FREE 0x5c000002 de libcuda; 0 CONTROL 0x216. Firma B2 + b2_sign_extra: CHECK PASS.
  AVISO NGX/DLSS: con el libnvidia-ml.so de NVIDIA, NGX sigue sin iniciarse (14 de 18 sondas NVSDK_NGX_VULKAN_Init -> 0xbad00001,
  «unsupported hw detected»; en final38, con el NVML propio, 0x1). Con NVG_NVML=own va bien (0x1). k1-results/final40-20261218-211345/REFUSED-NGX.txt.
- Vulkan para apps (en build/): libnvg_vkapps dd33d2dac8a303b1 (c91cc49), vkredirect c218c86cf40879b6, loader 78790e16aa1717d8.
- CUDA para programas nativos: dylib, ptxas y fatbinary regenerados en ~/xnu-nvg-work/cuda/build (CUDA_DYLIB BUILD PASS,
  libcuda.dylib 97a3a584dde3165e). No se mueve esa carpeta: llama.cpp la busca por rpath.

## Contenido (sha256 del ejecutable)
| pieza | versión | sha256 |
|---|---|---|
| XnuNvgRM.kext | 620.70.06 (--uvm) | `940ca4e0e0ca0e0347a4eab37e5b32c8f557e24ce682595e394d5566780cb156` |
| NVGDisplay.kext | 620.70.06 | `332adf81e2780aa8b7631ffb7915c43e357ae5f6ab1c3caab3ecd9f9aa3282d7` |
| NVGAccelerator.kext | 0.6.51 | `40b53f4f94822b01f2ba4b27c5b2de2704f3babac1883c5b8a67bd27b5858b59` |
| NVGFramebuffer.kext | 0.1.12 | `ceb12fb2896336080fc770faefa50b5b683854cbc6e2592f09f79f208be62a28` |
| NVGMetal.bundle frontal (B2) | final40 | `3f6a3363a1e31c1ad7fd3feae2944f5364ad2524730e9c845e36d5a5c375646a` |

El resto (NVGGL y VT): ../final40/SHA256SUMS.txt.

## boot-args
Las de reinicio10, ya en la USB: `-nvkmsnosmooth ipc_control_port_options=0 -v keepsyms=1 debug=0x100 xnvg=1 xnvgcrumb=1`.

## Comando único (Isaac)
```
cd ~/xnu-nvg-work/wt-diario && diskutil info disk3s1 | grep -q 'Volume Read-Only: *No' && sudo tools/tanda_final.sh instalar build/reinicio11-usb && sudo tools/install/b2_usb.sh /Volumes/EFI && sudo tools/vulkan-apps.sh --install
```
Salida esperada: NVGMETAL_INSTALL PASS ... frontal 3f6a3363a1e31c1a, NVGGL_INSTALL PASS, NVGA 0.6.51 y NVGFB 0.1.12 en la
aux KC, XnuNvgRM y NVGDisplay con enabled=true, TANDA INSTALADA, `B2_USB PASS` y vulkan-apps instalado.
Luego reinicia desde el menú Apple y elige la USB con F12.

Solo final40, sin reiniciar: `cd ~/xnu-nvg-work/wt-diario && sudo tools/tanda_final.sh instalar build/final40`

## Vuelta atrás
- B2: `sudo cp /Volumes/EFI/EFI/OC/config.plist.antes-b2 /Volumes/EFI/EFI/OC/config.plist`
- Si no arranca: F12 y elige el disco interno.
- Todo: `sudo tools/tanda_final.sh vuelta-atras build/reinicio11-usb`
- Vulkan para apps: `sudo tools/vulkan-apps.sh --remove`

## Pruebas tras el arranque (sin pasos que esperen un Enter: </dev/null)
1. Yo: estado (boot-args, 4 kexts, XnuNvgUVMFault, UVM, AMFI, Xid, pánicos, frontal 3f6a3363, `tools/vulkan-apps.sh --status`).
2. Yo, con el cerrojo: `tools/tanda_final.sh pruebas </dev/null` (incluye 20-fbr y 37-acc-pitch), compute y reflect, REFUSED por tipo.
3. VRAM (b2d601a): recommendedMaxWorkingSetSize = heapBudget (sin el margen del 10 %);
   `/usr/bin/log show --last 30m | grep 'NVGMetal: idle'` debe salir con «given back»;
   `tools/nvg-smi` en reposo, comparando con lo de antes (3082/7759 MiB).
4. Isaac: No Man's Sky (hilo NMS): arranca sin SIGILL (pila de 16 MiB).
5. Isaac: Minecraft con Vulkan: sin el aviso «contents on CAMetalLayer» en el log.
6. Al final, con el OK de Isaac en el hilo CUDA y con el cerrojo:
   - `tools/cuda-llama.sh build` (unos 8 min, por 01733cc);
   - `tools/tanda/70-cuda.sh DIR api,dylib,vk,optix,managed` (managed puede dar pánico);
   - `tools/cuda-llama.sh run` con el Qwen.
