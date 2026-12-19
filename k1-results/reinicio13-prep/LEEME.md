# reinicio13-usb: un reinicio con todo (final48, NVGA PA10, NVGDisplay PB18)

Preparado el 19-dic en wt-diario, sin sudo y sin instalar nada, desde la punta 9d1436c1 (después de final46/reinicio12:
rendimiento PA1-3/PA9/PA10, MoltenVK sin copia por CPU, caps SAMPLES_2/8, VERTEX_AMPLIFICATION, SAMPLE_POSITIONS,
DYNAMIC_LIBRARIES, ARGBUF_TIER2 y FAMILY_METAL3, compilación de pipelines en paralelo por defecto, PC4/PC7, umbral de M27).
- Kexts desde HEAD:
  - NVGA (f613ff7c PA10: ps_setup duerme en un IOLock): A3m BUILD PASS y check_kpi limpio (0 no enlazables).
    Sigue diciendo 0.6.52, pero el binario es nuevo (b2739b2e frente a d78c9dd7 de reinicio12).
  - NVGDisplay (f2dfa52e PB18: temporizadores como Linux): D2 BUILD PASS, 300 símbolos resueltos y 0 sin resolver.
  - XnuNvgRM --uvm (K1 BUILD PASS) y NVGFB 0.1.12: recompilados, idénticos bit a bit a reinicio12
    (eba4703f solo mueve nvg_rm_ptrs.h).
- Bundle de usuario: final48 (9d1436c1).
  - test_abi_runtime: 0 FAIL.
  - Con el cerrojo («cerrar-reinicio final48»): compute 63/63, reflect 25/25 y 55 PASS / 0 FAIL / 3 SKIP en 125 s
    (final47: 122 s; esta vez los kexts se compilaban a la vez).
  - M27: A 343 ms, B 214 ms (PASS con el umbral nuevo).
  - NGX: 16 de 16 sondas dan Init 0x1. REFUSED: solo los conocidos.
  - Firma B2 + b2_sign_extra: CHECK PASS. Resultados en k1-results/final48-20261219-161629.
- Vulkan para apps (en build/):
  - libnvg_vkapps 751f1f3ce8f19429 (9b93e12: presentación sin copia por CPU);
  - vkredirect c218c86cf40879b6;
  - loader 78790e16aa1717d8.

## Contenido (sha256 del ejecutable)
| pieza | versión | sha256 |
|---|---|---|
| XnuNvgRM.kext | 620.70.06 (--uvm) | `940ca4e0e0ca0e0347a4eab37e5b32c8f557e24ce682595e394d5566780cb156` |
| NVGDisplay.kext | 620.70.06 | `e94ce7c0a60bf97a33462d2b6ab642f121853673d8755db6c42f1884fadeed37` |
| NVGAccelerator.kext | 0.6.52 (PA10) | `b2739b2e95c2ffef3d9d34f84eceb1e14918eda69a1febe279569c06685fc2a3` |
| NVGFramebuffer.kext | 0.1.12 | `ceb12fb2896336080fc770faefa50b5b683854cbc6e2592f09f79f208be62a28` |
| NVGMetal.bundle frontal (B2) | final48 | `d28bb84353072356dfad08d50adabc515cc1a3936a4a516cb1da8c9e4d6c4f63` |

El resto (NVGGL y VT) está en ../final48/SHA256SUMS.txt.

## boot-args
Las mismas de antes: `-nvkmsnosmooth ipc_control_port_options=0 -v keepsyms=1 debug=0x100 xnvg=1 xnvgcrumb=1`.

## Comando único (Isaac)
```
cd ~/xnu-nvg-work/wt-diario && diskutil info disk3s1 | grep -q 'Volume Read-Only: *No' && sudo tools/tanda_final.sh instalar build/reinicio13-usb && sudo tools/install/b2_usb.sh /Volumes/EFI && sudo tools/vulkan-apps.sh --install
```
Salida esperada:
- NVGMETAL_INSTALL PASS ... frontal d28bb84353072356, y NVGGL_INSTALL PASS;
- NVGA 0.6.52 y NVGFB 0.1.12 en la aux KC, y XnuNvgRM y NVGDisplay con enabled=true;
- TANDA INSTALADA, `B2_USB PASS` y vulkan-apps instalado.

Luego reinicia desde el menú Apple y elige la USB con F12.

## Recuperación tras Xid en WindowServer
Con ee2e803, la recuperación (NVG_RECOVER) y mesh (NVG_MESH) vienen por defecto en las apps. WindowServer no los toma por
defecto, solo con `=1`.
- /Users/Shared/xnu-nvg/env.txt ya tiene la línea `NVG_RECOVER=1` desde reinicio12, y WindowServer la tomó.
- Para quitarlo: borra esa línea y cierra sesión.

## Vuelta atrás
- B2: `sudo cp /Volumes/EFI/EFI/OC/config.plist.antes-b2 /Volumes/EFI/EFI/OC/config.plist`
- Si no arranca: F12 y elige el disco interno.
- Todo: `sudo tools/tanda_final.sh vuelta-atras build/reinicio13-usb`
- Vulkan para apps: `sudo tools/vulkan-apps.sh --remove`
- Solo la recuperación de WindowServer: quita `NVG_RECOVER=1` de env.txt.

## Pruebas tras el arranque (sin pasos que esperen un Enter: </dev/null; nunca con un juego abierto)
1. Yo: el estado.
   - boot-args, los 4 kexts, XnuNvgUVMFault, AMFI, Xid y pánicos;
   - frontal d28bb843 y `tools/vulkan-apps.sh --status` (vkapps 751f1f3c);
   - WindowServer con «env NVG_RECOVER=1 from env.txt» en el log.
2. Yo, con el cerrojo y comprobando antes que no hay ningún juego abierto: la tanda.
   - `tools/tanda_final.sh pruebas </dev/null`, compute y reflect;
   - REFUSED por tipo y NGX X/Y.
3. VRAM: `log show --last 30m | grep 'NVGMetal: idle'` debe salir con «given back», y `tools/nvg-smi` en reposo
   (reinicio12: 1773/7759 MiB).
4. Isaac: una captura con Shift+Cmd+3, para ver que no hay caída ni bajada de FPS. Antes, dale a Terminal el permiso de
   Grabación de pantalla, porque A4 falló por eso en reinicio12.
5. Isaac: No Man's Sky (hilo NMS) y Minecraft con Vulkan (presentación sin copia, 9b93e12).
