# reinicio8-usb: arranque K1 desde la USB con NVGRM CUDA (0bd874b), NVGA 0.6.50, final26 y B2

Preparado el 17-dic sin sudo y sin instalar nada, desde 94c8e5bf (bundle de usuario final26 desde 8c4d0b2a, con /proc/meminfo real). XnuNvgRM --uvm con 0bd874b (K1 BUILD PASS),
NVGDisplay reenlazado (D2 PASS), NVGA 0.6.50 con a08d625 y 6a4c627 (BUILD PASS, check_kpi limpio; A1 page-off sin cerrojo queda
APAGADO: no se pasa nvgapounlocked), NVGFB el de reinicio7 (sin cambios en kernel/nvgfb).
Bundle de usuario = final26: test_abi_runtime 0 FAIL; con el cerrojo compute 63/63, reflect 25/25, tanda 53 PASS / 0 FAIL / 2 SKIP (final26),
0 NVG_*_REFUSED; NVGGL recompilado con 0d58a2c7/ff09bd21 (NVGGL_APPLE, /usr/local) y 60-gl repetido: 6 PASS.
Firmado B2 + b2_sign_extra; CHECK PASS.

## Contenido (sha256 del ejecutable)
| pieza | versión | sha256 |
|---|---|---|
| XnuNvgRM.kext | 620.70.06 (--uvm) | `98992c68a101703a53af95306f8bc5d7e37caf551f5b79ca0e5de79c0c21b500` |
| NVGDisplay.kext | 620.70.06 | `332adf81e2780aa8b7631ffb7915c43e357ae5f6ab1c3caab3ecd9f9aa3282d7` |
| NVGAccelerator.kext | 0.6.50 | `cc8f9db59922236664461614a1328e6f606677253a2edb2238de86184b711a06` |
| NVGFramebuffer.kext | 0.1.11 | `73e51cc4422d57574cf569cb099627a276159d17df308c40b88fed21ae0a0c66` |
| NVGMetal.bundle frontal (B2) | final26 | `5d32b912de401e8f5f69ab1539b3eedd094f93d324d3aa8cbf76bf329fb6e970` |

NVGGL, NVGGL.loader, libnvggl_nv, nvggl_publish, libnvg_vulkan y VT (todos B2): ../final26/SHA256SUMS.txt.
nvgrm y nvgdisplay enlazan a ../reinicio6-usb/b/, nvga a b/; nvgmetal, nvggl y vtplugin enlaces a ../final26/ (salida completa de build_kext.sh); nvgfb/NVGFramebuffer.kext es copia.

## boot-args
Deben quedar: `-nvkmsnosmooth ipc_control_port_options=0 -v keepsyms=1 debug=0x100 xnvg=1 xnvgcrumb=1` (sin amfi).
Comprobado simulando profile_args de k1_usb.sh con el xnvg-profile.txt actual de la USB: k1_usb quita nvfb=1, nvaccel=1,
nvfbheads=4 (LEGACY_DROP) y amfi=0x80, pero deja amfi_get_out_of_my_way=0x1; b2_usb.sh lo quita. No sobra nada más.

## Comando único (Isaac)
```
cd ~/xnu-nvg-work/wt-diario && git pull -q && diskutil info disk3s1 | grep -q 'Volume Read-Only: *No' && sudo tools/tanda_final.sh instalar build/reinicio8-usb && sudo tools/install/b2_usb.sh /Volumes/EFI
```
Salida esperada: NVGMETAL_INSTALL PASS ... frontal 5d32b912de401e8f, NVGGL_INSTALL PASS sin "replacing existing signature",
NVGGL_BOOT on, NVGA 0.6.50 en la aux KC, XnuNvgRM y NVGDisplay enabled=true en la USB, TANDA INSTALADA y
`B2_USB PASS` con las boot-args de arriba. Luego reinicia y elige la USB con F12.

Solo final26 (sin reiniciar): `cd ~/xnu-nvg-work/wt-diario && sudo tools/tanda_final.sh instalar build/final26`

## Vuelta atrás
- B2: `sudo cp /Volumes/EFI/EFI/OC/config.plist.antes-b2 /Volumes/EFI/EFI/OC/config.plist`
- No arranca: F12 al disco interno.
- Todo: `sudo tools/tanda_final.sh vuelta-atras build/reinicio8-usb`

## Pruebas tras el arranque
1. Yo: boot-args como arriba; kexts NVGRM, NVGDisplay, NVGA 0.6.50, NVGFB; AMFI deny = 0; pánicos y Xid.
2. Yo: ninguna "geometria rechazada" de NVGA: `/usr/bin/log show --last boot --predicate 'sender == "NVGAccelerator"' | grep -c "geometria rechazada"` = 0.
3. Yo, con el cerrojo: `tools/tanda/37-acc-pitch.sh k1-results/reinicio8-post/37-acc-pitch` (y nvgmetal_compute).
4. Isaac: Angry Birds, salir y volver con Cmd+Tab; después yo compruebo que no hay NVG_CONTROL_REFUSED cmd=0x3d06 en el log.

## Tras arrancar, además (con el cerrojo)
1. `tools/tanda/38-acc-captura.sh k1-results/reinicio8-post/38` — antes, abrir el Centro de control (lo hace Isaac).
2. `tools/tanda/37-acc-pitch.sh k1-results/reinicio8-post/37`
3. `tools/tanda/20-fbr.sh k1-results/reinicio8-post/20` — gamma con DPMS: gamma-pipe-applied sube, gamma-pipe-bad 0, imagen tras DPMS off/on.
4. CUDA cuc13: `s148/k1-cuinit.sh cuc13` (docs/CUDA-UVM.md) — cuInit PASS sobre XnuNvgUVM, sin pánico.
