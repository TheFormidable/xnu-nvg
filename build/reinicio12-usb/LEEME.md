# reinicio12-usb: mesh y recuperación tras Xid por defecto, NVGA 0.6.52 y air2nvvm para NMS

Preparado el 19-dic en wt-diario, sin sudo y sin instalar nada. Contiene ee2e803 (mesh y recuperación por defecto en las apps),
74dd1df, 6763e3b (NVGA 0.6.52), 10b22738 (NVG_PASS_DUMP), ae9ee497, 9664e9f6 y c00f76c1 (air2nvvm para NMS).
- Kexts recompilados desde HEAD:
  - NVGA 0.6.52: BUILD PASS y check_kpi limpio (0 no enlazables).
  - XnuNvgRM --uvm: K1 BUILD PASS y XnuNvgUVMFault. Sale idéntico bit a bit al de reinicio11.
- NVGFB 0.1.12 y NVGDisplay son los de reinicio11: sus fuentes no cambiaron desde que se compilaron, y el único commit del
  kernel posterior a 591d0bb4 es 6763e3b (NVGA).
- Bundle de usuario: final45 (aef9da56).
  - test_abi_runtime: 0 FAIL.
  - Tanda con el cerrojo («cerrar-reinicio reinicio12»): compute 63/63, reflect 25/25 y 55 PASS / 0 FAIL / 3 SKIP
    (S6 rog, M36 RT y Firefox).
  - NGX/DLSS: 16 de 16 sondas dan Init 0x1, sin «unsupported hw».
  - REFUSED: solo los conocidos, 16 FREE 0x5c000002 de libcuda y FORK_EXEC del LaunchNGXUpdater.
  - Firma B2 + b2_sign_extra: CHECK PASS. Resultados en k1-results/final45-20261219-014114.
- Vulkan para apps (en build/), compilado desde HEAD:
  - libnvg_vkapps 58a951fd3f249478, con el CALayer hijo;
  - vkredirect c218c86cf40879b6, sin cambios;
  - loader 78790e16aa1717d8.

## Contenido (sha256 del ejecutable)
| pieza | versión | sha256 |
|---|---|---|
| XnuNvgRM.kext | 620.70.06 (--uvm) | `940ca4e0e0ca0e0347a4eab37e5b32c8f557e24ce682595e394d5566780cb156` |
| NVGDisplay.kext | 620.70.06 | `332adf81e2780aa8b7631ffb7915c43e357ae5f6ab1c3caab3ecd9f9aa3282d7` |
| NVGAccelerator.kext | 0.6.52 | `d78c9dd7fcab5cf8707ad396681a5314a4d72fd4da6e6f5aed3d9adea9645c1b` |
| NVGFramebuffer.kext | 0.1.12 | `ceb12fb2896336080fc770faefa50b5b683854cbc6e2592f09f79f208be62a28` |
| NVGMetal.bundle frontal (B2) | final45 | `39ad740ac841ed9a1ba000543f4f45abc1be8b4a1355cbcc1f320891c4163cac` |

El resto (NVGGL y VT) está en ../final45/SHA256SUMS.txt.

## boot-args
Las mismas de antes: `-nvkmsnosmooth ipc_control_port_options=0 -v keepsyms=1 debug=0x100 xnvg=1 xnvgcrumb=1`.

## Comando único (Isaac)
```
cd ~/xnu-nvg-work/wt-diario && diskutil info disk3s1 | grep -q 'Volume Read-Only: *No' && sudo tools/tanda_final.sh instalar build/reinicio12-usb && sudo tools/install/b2_usb.sh /Volumes/EFI && sudo tools/vulkan-apps.sh --install
```
Salida esperada:
- NVGMETAL_INSTALL PASS ... frontal 39ad740ac841ed9a, y NVGGL_INSTALL PASS;
- NVGA 0.6.52 y NVGFB 0.1.12 en la aux KC, y XnuNvgRM y NVGDisplay con enabled=true;
- TANDA INSTALADA, `B2_USB PASS` y vulkan-apps instalado.

Luego reinicia desde el menú Apple y elige la USB con F12.

Solo final45, sin reiniciar: `cd ~/xnu-nvg-work/wt-diario && sudo tools/tanda_final.sh instalar build/final45`

## Recuperación tras Xid en WindowServer
Con ee2e803, la recuperación (NVG_RECOVER) y mesh (NVG_MESH) vienen por defecto en las apps. WindowServer no los toma por
defecto, solo con `=1`.
- Para probarlo en WindowServer: añade la línea `NVG_RECOVER=1` a /Users/Shared/xnu-nvg/env.txt (no hace falta sudo) y
  cierra sesión o reinicia. El frontal lee ese fichero al cargar en cada proceso y deja la variable en el log.
- Para quitarlo: borra esa línea y vuelve a cerrar sesión.

## Vuelta atrás
- B2: `sudo cp /Volumes/EFI/EFI/OC/config.plist.antes-b2 /Volumes/EFI/EFI/OC/config.plist`
- Si no arranca: F12 y elige el disco interno.
- Todo: `sudo tools/tanda_final.sh vuelta-atras build/reinicio12-usb`
- Vulkan para apps: `sudo tools/vulkan-apps.sh --remove`
- Solo la recuperación de WindowServer: quita `NVG_RECOVER=1` de env.txt.

## Pruebas tras el arranque (sin pasos que esperen un Enter: </dev/null)
1. Yo: el estado.
   - boot-args, los 4 kexts (NVGA 0.6.52), XnuNvgUVMFault, AMFI, Xid y pánicos;
   - frontal 39ad740a y `tools/vulkan-apps.sh --status`.
2. Yo, con el cerrojo: la tanda.
   - `tools/tanda_final.sh pruebas </dev/null`, compute y reflect;
   - REFUSED por tipo;
   - NGX X/Y.
3. VRAM: `/usr/bin/log show --last 30m | grep 'NVGMetal: idle'` debe salir con «given back», y `tools/nvg-smi` en reposo
   (reinicio11: 1202/7759 MiB).
4. WindowServer con NVG_RECOVER=1 (ver arriba): que arranque y que la sesión vaya normal. En el log debe salir la línea de
   env.txt con NVG_RECOVER=1.
5. Isaac: una captura con Shift+Cmd+3, para ver que no hay caída ni bajada de FPS.
6. Isaac: No Man's Sky (hilo NMS), con los pipelines de argument buffer de 9664e9f6 y c00f76c1, y Minecraft con Vulkan.
