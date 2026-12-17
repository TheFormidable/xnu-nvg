# reinicio6-usb: arranque K1 desde la USB con XnuNvgRM --uvm, NVGA 0.6.46 (gamma por el display pipe), NVGFB con C-144/161/163/170/047/154, final20 y B2

Preparado el 17-dic sin sudo y sin instalar nada. Kexts desde b41ab5a8 (NVGA 0.6.46 con 794c22e y b41ab5a; check_kpi PASS,
getTableCount/getTableEntry resueltos por kmutil desde com.apple.iokit.IOAcceleratorFamily2), XnuNvgRM --uvm (1024 clientes, valla ISR),
NVGDisplay reenlazado, NVGFB desde HEAD. Bundle de usuario = final20 (desde 4e54c549; lo posterior solo toca kernel): test_abi_runtime 0 FAIL;
con el cerrojo y el kext antiguo cargado compute 63/63, reflect 25/25, tanda 52 PASS / 0 FAIL / 3 SKIP, 0 NVG_*_REFUSED.
Firmado B2 + b2_sign_extra; CHECK PASS.

## Contenido (sha256 del ejecutable)
| pieza | versión | sha256 |
|---|---|---|
| XnuNvgRM.kext | 620.70.06 (--uvm) | `13b8bf2fc3a0b4f2b1c3af9f96f47358522f3f3b07b347d4e5cb35fd476e489f` |
| NVGDisplay.kext | 620.70.06 | `332adf81e2780aa8b7631ffb7915c43e357ae5f6ab1c3caab3ecd9f9aa3282d7` |
| NVGAccelerator.kext | 0.6.46 | `2501ae45c09f434bb2d4c7e702ee98e7a28fede3f3be696e87deae95a0114daf` |
| NVGFramebuffer.kext | 0.1.11 | `73e51cc4422d57574cf569cb099627a276159d17df308c40b88fed21ae0a0c66` |
| NVGMetal.bundle frontal (B2) | final20 | `820712a95ee211c2ac1cc22d6ce75df67a61f0eedef9a5ff742036cb2e9fc181` |

NVGGL, NVGGL.loader, libnvggl_nv, nvggl_publish, libnvg_vulkan y VT (todos B2): ../final20/SHA256SUMS.txt.
nvgrm, nvgdisplay y nvga son enlaces a b/; nvgmetal, nvggl y vtplugin enlaces a ../final20/ (salida completa de build_kext.sh); nvgfb/NVGFramebuffer.kext es copia.

## boot-args
Deben quedar: `-nvkmsnosmooth ipc_control_port_options=0 -v keepsyms=1 debug=0x100 xnvg=1 xnvgcrumb=1` (sin amfi).
Comprobado simulando profile_args de k1_usb.sh con el xnvg-profile.txt actual de la USB: k1_usb quita nvfb=1, nvaccel=1,
nvfbheads=4 (LEGACY_DROP) y amfi=0x80, pero deja amfi_get_out_of_my_way=0x1; b2_usb.sh lo quita. No sobra nada más.

## Comando único (Isaac)
```
cd ~/xnu-nvg-work/wt-diario && git pull -q && diskutil info disk3s1 | grep -q 'Volume Read-Only: *No' && sudo tools/tanda_final.sh instalar build/reinicio6-usb && sudo tools/install/b2_usb.sh /Volumes/EFI
```
Salida esperada: NVGMETAL_INSTALL PASS ... frontal 820712a95ee211c2, NVGGL_INSTALL PASS sin "replacing existing signature",
NVGGL_BOOT on, NVGA 0.6.46 en la aux KC, XnuNvgRM y NVGDisplay enabled=true en la USB, TANDA INSTALADA y
`B2_USB PASS` con las boot-args de arriba. Luego reinicia y elige la USB con F12.

Solo final20 (sin reiniciar): `cd ~/xnu-nvg-work/wt-diario && sudo tools/tanda_final.sh instalar build/final20`

## Vuelta atrás
- B2: `sudo cp /Volumes/EFI/EFI/OC/config.plist.antes-b2 /Volumes/EFI/EFI/OC/config.plist`
- No arranca: F12 al disco interno.
- Todo: `sudo tools/tanda_final.sh vuelta-atras build/reinicio6-usb`

## Pruebas tras el arranque
1. Yo: boot-args como arriba; kexts NVGRM, NVGDisplay, NVGA 0.6.46, NVGFB; AMFI deny = 0; pánicos y Xid.
2. Yo: ninguna "geometria rechazada" de NVGA: `/usr/bin/log show --last boot --predicate 'sender == "NVGAccelerator"' | grep -c "geometria rechazada"` = 0.
3. Yo, con el cerrojo: `tools/tanda/37-acc-pitch.sh k1-results/reinicio6-post/37-acc-pitch` (y nvgmetal_compute).
4. Isaac: Angry Birds, salir y volver con Cmd+Tab; después yo compruebo que no hay NVG_CONTROL_REFUSED cmd=0x3d06 en el log.
