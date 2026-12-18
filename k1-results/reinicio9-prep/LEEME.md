# reinicio9-usb: arranque K1 desde la USB con NVGRM R6 (3fa88d2), NVGFB 0.1.12 (cambio de Hz), NVGA 0.6.50, final34 y B2

Preparado el 18-dic sin sudo y sin instalar nada, en wt-diario (punta ec5bdec7).
- XnuNvgRM --uvm desde f5b39fff, con R6 3fa88d2 (nvxnu_pin_admit presente): K1 BUILD PASS; exports para NVGDisplay 32/32.
  Desde f5b39fff el kernel solo cambia en kernel/nvgfb.
- NVGA 0.6.50: BUILD PASS y check_kpi limpio (0 no enlazables). Sale idéntica bit a bit a la de reinicio8.
  A1 page-off sin cerrojo queda APAGADO: no se pasa nvgapounlocked.
- NVGFB 0.1.12 desde 1806a331: espera el flip pendiente con vblanks antes del modeset (arreglo del Hz rechazado del 18-dic,
  k1-results/hz-reinicio8-20261218-021942). kmutil resuelve todo.
- NVGDisplay: el de reinicio8 (kernel/display no cambió).
- Bundle de usuario = final34 (a4c3c4b5: R6, M27 867a94d/0c62466, R12 570830d, CUDA d5c0e4a): test_abi_runtime 0 FAIL.
  Con el cerrojo (owner «cerrar-reinicio reinicio9»): compute 63/63, reflect 25/25, tanda 54 PASS / 0 FAIL / 3 SKIP
  y 0 NVG_*_REFUSED (k1-results/final34-20261218-021939). Firma B2 + b2_sign_extra: CHECK PASS.

## Contenido (sha256 del ejecutable)
| pieza | versión | sha256 |
|---|---|---|
| XnuNvgRM.kext | 620.70.06 (--uvm) | `04b3baca42cb784db9c624d7dad1b3eeb0d5f2b684db9768f1f0d335cc29545b` |
| NVGDisplay.kext | 620.70.06 | `332adf81e2780aa8b7631ffb7915c43e357ae5f6ab1c3caab3ecd9f9aa3282d7` |
| NVGAccelerator.kext | 0.6.50 | `cc8f9db59922236664461614a1328e6f606677253a2edb2238de86184b711a06` |
| NVGFramebuffer.kext | 0.1.12 | `ceb12fb2896336080fc770faefa50b5b683854cbc6e2592f09f79f208be62a28` |
| NVGMetal.bundle frontal (B2) | final34 | `a99a0e4f1120979738398af2988bd8eb18b3a45458ac9eb8e19b9ae5acfe0166` |

NVGGL, NVGGL.loader, libnvggl_nv, nvggl_publish, libnvg_vulkan y VT (todos B2): ../final34/SHA256SUMS.txt.
nvgrm y nvga enlazan a b/, nvgdisplay a ../reinicio8-usb/b/; nvgmetal, nvggl y vtplugin a ../final34/; nvgfb/NVGFramebuffer.kext es una copia.

## boot-args
Deben quedar `-nvkmsnosmooth ipc_control_port_options=0 -v keepsyms=1 debug=0x100 xnvg=1 xnvgcrumb=1` (sin amfi y sin nvgapounlocked).
Son las del arranque actual y las de la config.plist de la USB (leído el 18-dic). b2_usb.sh las deja así.

## Comando único (Isaac)
```
cd ~/xnu-nvg-work/wt-diario && git pull -q && diskutil info disk3s1 | grep -q 'Volume Read-Only: *No' && sudo tools/tanda_final.sh instalar build/reinicio9-usb && sudo tools/install/b2_usb.sh /Volumes/EFI
```
Salida esperada:
- NVGMETAL_INSTALL PASS ... frontal a99a0e4f11209797
- NVGGL_INSTALL PASS sin «replacing existing signature», y NVGGL_BOOT on
- NVGA 0.6.50 y NVGFB 0.1.12 en la aux KC
- XnuNvgRM y NVGDisplay con enabled=true en la USB
- TANDA INSTALADA y `B2_USB PASS` con las boot-args de arriba

Luego reinicia desde el menú Apple y elige la USB con F12.

Solo final34, sin reiniciar: `cd ~/xnu-nvg-work/wt-diario && git pull -q && sudo tools/tanda_final.sh instalar build/final34`

## Vuelta atrás
- B2: `sudo cp /Volumes/EFI/EFI/OC/config.plist.antes-b2 /Volumes/EFI/EFI/OC/config.plist`
- Si no arranca: F12 y elige el disco interno.
- Todo: `sudo tools/tanda_final.sh vuelta-atras build/reinicio9-usb`

## Pruebas tras el arranque
1. Yo: boot-args como arriba; kexts NVGRM, NVGDisplay, NVGA 0.6.50 y NVGFB 0.1.12; AMFI deny = 0; pánicos y Xid.
2. Isaac: cambiar la tasa de refresco (Ajustes > Pantallas) ida y vuelta. Después yo compruebo que no aparece
   «light refused» en `/usr/bin/log show --last 30m --predicate 'sender == "NVGFramebuffer"' | grep -E 'light|modeset'`.
3. Yo: ninguna «geometria rechazada» de NVGA (`... sender == "NVGAccelerator"' | grep -c "geometria rechazada"` = 0).
4. Yo, con el cerrojo: `tools/tanda_final.sh pruebas` (incluye 20-fbr, 37-acc-pitch y 70-cuda), nvgmetal_compute y nvgmetal_reflect
   sobre /Library/GPUBundles/NVGMetal.bundle.
5. R6: CUDA cuInit (`s148/k1-cuinit.sh`, docs/CUDA-UVM.md) sin pánico; un proceso no root no puede fijar más de 3/4 de la RAM.
