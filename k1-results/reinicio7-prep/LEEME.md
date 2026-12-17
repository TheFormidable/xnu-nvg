# reinicio7-usb: arranque K1 desde la USB con NVGA 0.6.49 (gamma del pipe arreglada tras el negro de reinicio6), final21 y B2

Preparado el 17-dic sin sudo y sin instalar nada, desde 24bf2a56. Solo cambia NVGA: 0.6.49 (incluye 0.6.47/0.6.48; BUILD PASS,
check_kpi limpio). XnuNvgRM --uvm, NVGDisplay y NVGFB son los de reinicio6 (sin cambios en sus fuentes desde b41ab5a8).
Motivo: en reinicio6 la única LUT de la sesión fue la tabla del pipe de NVGA 0.6.46 (gamma-pipe-applied 1) y la pantalla quedó negra
con WindowServer componiendo bien (k1-results/negro-reinicio6-20261217-183157).
Bundle de usuario = final21 (24bf2a56, con lo de NMS 2715c4f/e5fea10): test_abi_runtime 0 FAIL; con el cerrojo compute 63/63,
reflect 25/25, tanda 52 PASS / 0 FAIL / 3 SKIP, 0 NVG_*_REFUSED. Firmado B2 + b2_sign_extra; CHECK PASS.

## Contenido (sha256 del ejecutable)
| pieza | versión | sha256 |
|---|---|---|
| XnuNvgRM.kext | 620.70.06 (--uvm) | `13b8bf2fc3a0b4f2b1c3af9f96f47358522f3f3b07b347d4e5cb35fd476e489f` |
| NVGDisplay.kext | 620.70.06 | `332adf81e2780aa8b7631ffb7915c43e357ae5f6ab1c3caab3ecd9f9aa3282d7` |
| NVGAccelerator.kext | 0.6.49 | `3f64a67d6d9380565c5113caaa4dd27f4da68784849c11e33390d9c17da9292e` |
| NVGFramebuffer.kext | 0.1.11 | `73e51cc4422d57574cf569cb099627a276159d17df308c40b88fed21ae0a0c66` |
| NVGMetal.bundle frontal (B2) | final21 | `b9d4883cc3a6c8eb6bc308d648a91fcc0b19c0ac8a009d4e072188f6ddf9dad9` |

NVGGL, NVGGL.loader, libnvggl_nv, nvggl_publish, libnvg_vulkan y VT (todos B2): ../final21/SHA256SUMS.txt.
nvgrm y nvgdisplay enlazan a ../reinicio6-usb/b/, nvga a b/; nvgmetal, nvggl y vtplugin enlaces a ../final21/ (salida completa de build_kext.sh); nvgfb/NVGFramebuffer.kext es copia.

## boot-args
Deben quedar: `-nvkmsnosmooth ipc_control_port_options=0 -v keepsyms=1 debug=0x100 xnvg=1 xnvgcrumb=1` (sin amfi).
Comprobado simulando profile_args de k1_usb.sh con el xnvg-profile.txt actual de la USB: k1_usb quita nvfb=1, nvaccel=1,
nvfbheads=4 (LEGACY_DROP) y amfi=0x80, pero deja amfi_get_out_of_my_way=0x1; b2_usb.sh lo quita. No sobra nada más.

## Comando único (Isaac)
```
cd ~/xnu-nvg-work/wt-diario && git pull -q && diskutil info disk3s1 | grep -q 'Volume Read-Only: *No' && sudo tools/tanda_final.sh instalar build/reinicio7-usb && sudo tools/install/b2_usb.sh /Volumes/EFI
```
Salida esperada: NVGMETAL_INSTALL PASS ... frontal b9d4883cc3a6c8eb, NVGGL_INSTALL PASS sin "replacing existing signature",
NVGGL_BOOT on, NVGA 0.6.49 en la aux KC, XnuNvgRM y NVGDisplay enabled=true en la USB, TANDA INSTALADA y
`B2_USB PASS` con las boot-args de arriba. Luego reinicia y elige la USB con F12.

Solo final21 (sin reiniciar): `cd ~/xnu-nvg-work/wt-diario && sudo tools/tanda_final.sh instalar build/final21`

## Vuelta atrás
- B2: `sudo cp /Volumes/EFI/EFI/OC/config.plist.antes-b2 /Volumes/EFI/EFI/OC/config.plist`
- No arranca: F12 al disco interno.
- Todo: `sudo tools/tanda_final.sh vuelta-atras build/reinicio7-usb`

## Pruebas tras el arranque
1. Yo: boot-args como arriba; kexts NVGRM, NVGDisplay, NVGA 0.6.49, NVGFB; AMFI deny = 0; pánicos y Xid.
2. Yo: ninguna "geometria rechazada" de NVGA: `/usr/bin/log show --last boot --predicate 'sender == "NVGAccelerator"' | grep -c "geometria rechazada"` = 0.
3. Yo, con el cerrojo: `tools/tanda/37-acc-pitch.sh k1-results/reinicio7-post/37-acc-pitch` (y nvgmetal_compute).
4. Isaac: Angry Birds, salir y volver con Cmd+Tab; después yo compruebo que no hay NVG_CONTROL_REFUSED cmd=0x3d06 en el log.

## Tras arrancar, además
- Que la imagen siga tras un DPMS off/on (dejar que la pantalla duerma y despertarla): ioreg de nvga-present, gamma-pipe-applied/bad.
- 20-fbr y gamma_probe vuelven a estar permitidos con 0.6.49.
