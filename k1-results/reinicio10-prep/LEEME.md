# reinicio10-usb: arranque K1 desde la USB con NVGRM UVM managed (f36ffbc), NVGA 0.6.51, NVGFB 0.1.12, final37 y B2

Preparado el 18-dic sin sudo y sin instalar nada, en wt-diario desde bd1116b6 (contiene f36ffbc, c4f9c36, 8a45cfa y 1806a33).
- XnuNvgRM --uvm desde HEAD: K1 BUILD PASS; exports para NVGDisplay 32/32; publica la propiedad XnuNvgUVMFault
  (fallos de CPU de cuMemAllocManaged). No es el kext de prueba del hilo CUDA.
- NVGA 0.6.51 (c4f9c36: deja de escribir en el log del kernel a cada flip): BUILD PASS y check_kpi limpio.
- NVGFB 0.1.12 y NVGDisplay: los de reinicio9 (sin cambios desde entonces).
- Bundle de usuario = final37 (bd1116b6, runtime recompilado): test_abi_runtime 0 FAIL.
  Con el cerrojo («cerrar-reinicio reinicio10»): compute 63/63, reflect 25/25 y tanda 55 PASS / 0 FAIL / 3 SKIP.
  REFUSED: 0 en la salida. En el log hay 12, todos NVG_FREE_REFUSED 0x5c000002 de libcuda (k1-results/bisect-free-refused-*).
  Firma B2 + b2_sign_extra: CHECK PASS. k1-results/final37-20261218-135759.

## Contenido (sha256 del ejecutable)
| pieza | versión | sha256 |
|---|---|---|
| XnuNvgRM.kext | 620.70.06 (--uvm) | `940ca4e0e0ca0e0347a4eab37e5b32c8f557e24ce682595e394d5566780cb156` |
| NVGDisplay.kext | 620.70.06 | `332adf81e2780aa8b7631ffb7915c43e357ae5f6ab1c3caab3ecd9f9aa3282d7` |
| NVGAccelerator.kext | 0.6.51 | `40b53f4f94822b01f2ba4b27c5b2de2704f3babac1883c5b8a67bd27b5858b59` |
| NVGFramebuffer.kext | 0.1.12 | `ceb12fb2896336080fc770faefa50b5b683854cbc6e2592f09f79f208be62a28` |
| NVGMetal.bundle frontal (B2) | final37 | `7f3a5723099a85c58749d68fe8300e1de63fba398618f3ecb8518989b5ab8524` |

NVGGL, NVGGL.loader, libnvggl_nv, nvggl_publish, libnvg_vulkan y VT (todos B2): ../final37/SHA256SUMS.txt.
nvgrm y nvga enlazan a b/, nvgdisplay a ../reinicio8-usb/b/; nvgmetal, nvggl y vtplugin a ../final37/; nvgfb es una copia de reinicio9.

## boot-args
`-nvkmsnosmooth ipc_control_port_options=0 -v keepsyms=1 debug=0x100 xnvg=1 xnvgcrumb=1`, sin amfi y sin nvgapounlocked
(las de reinicio9, ya en la USB).

## Comando único (Isaac)
```
cd ~/xnu-nvg-work/wt-diario && diskutil info disk3s1 | grep -q 'Volume Read-Only: *No' && sudo tools/tanda_final.sh instalar build/reinicio10-usb && sudo tools/install/b2_usb.sh /Volumes/EFI && sudo tools/vulkan-apps.sh --install
```
Salida esperada:
- NVGMETAL_INSTALL PASS ... frontal 7f3a5723099a85c5
- NVGGL_INSTALL PASS y NVGGL_BOOT on
- NVGA 0.6.51 y NVGFB 0.1.12 en la aux KC
- XnuNvgRM y NVGDisplay con enabled=true en la USB
- TANDA INSTALADA y `B2_USB PASS`
- vulkan-apps.sh --install: G5 libnvg_vkapps (dd33d2dac8a303b1, con c91cc49: los cuadros van a un CALayer hijo),
  G5b libnvg_vkredirect (c218c86cf40879b6, igual que el instalado) y el loader de Khronos (78790e16aa1717d8, igual que el
  instalado). Se copian de build/ en el momento de instalar; sin firma B2, como los instalados con los que funcionó Minecraft.
  Comprobar: `tools/vulkan-apps.sh --status`

Luego reinicia desde el menú Apple y elige la USB con F12.

Solo final37, sin reiniciar: `cd ~/xnu-nvg-work/wt-diario && sudo tools/tanda_final.sh instalar build/final37`

## Vuelta atrás
- B2: `sudo cp /Volumes/EFI/EFI/OC/config.plist.antes-b2 /Volumes/EFI/EFI/OC/config.plist`
- Si no arranca: F12 y elige el disco interno.
- Todo: `sudo tools/tanda_final.sh vuelta-atras build/reinicio10-usb`
- Vulkan para apps: `sudo tools/vulkan-apps.sh --remove`

## Pruebas tras el arranque (sin pasos manuales que esperen un Enter)
1. Yo: boot-args, kexts (NVGRM 940ca4e0, NVGDisplay, NVGA 0.6.51, NVGFB 0.1.12), `ioreg -l | grep XnuNvgUVMFault` = 1,
   AMFI deny, Xid, pánicos y UVM.
2. Yo: NVGA ya no llena el log a cada flip (contar «head scans a new plane» en 1 min: unas pocas, no ~50/s).
3. Isaac: cambiar los Hz ida y vuelta; yo compruebo «waited … (done)» y que no aparece «light refused».
4. Yo, con el cerrojo: tanda (40-air, 46-mtl-rechazos, 60-gl, 50-mtl-sondas, 20-fbr, 37-acc-pitch) + compute y reflect
   sobre /Library/GPUBundles/NVGMetal.bundle, con el recuento de REFUSED.
5. Yo, con el cerrojo: CUDA sin memoria gestionada: `tools/tanda/70-cuda.sh DIR optix`.
6. LA ÚLTIMA, y solo con el OK de Isaac (puede dar pánico): memoria gestionada:
   `tools/tanda/70-cuda.sh k1-results/reinicio10-post/70-managed optix,managed`.
