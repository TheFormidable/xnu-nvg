# reinicio4-usb: arranque K1 desde la USB con NVGA 0.6.45, final15 y B2

Preparado el 17-dic sin sudo y sin instalar nada. Kexts compilados desde 1697e008 (incluye 4e018a5 NVGA 0.6.45 y 1697e00:
nvgace, nvgfbgamma, nvgfbhdr, nvgfbxform y nvgaspm activados por defecto; tanda_final ya no los pasa como boot-args).
Bundle de usuario = final15 (cc27494, tabla sparse dinámica en libnvg_abi; test_abi_runtime 0 FAIL, compute 63/63,
tanda 52 PASS / 0 FAIL / 3 SKIP; firmado B2 con nvgmetal_elfsign y b2_sign_extra; NVGMETAL_CHECK y NVGGL_CHECK PASS).

## Contenido (sha256 del ejecutable)
| pieza | versión | sha256 |
|---|---|---|
| XnuNvgRM.kext | 620.70.06 | `03773190716d9faa71f8ff523e89080f25f3457527d65c8dc5f2d8d2cafd0133` |
| NVGDisplay.kext | 620.70.06 | `dac968c2cea7eadd23f460d01c0ee4c9b8f3094fd1a0a2792cb10149be96fe66` |
| NVGAccelerator.kext | 0.6.45 | `48df24baada185054eacacbc43f8c1d7cdb59f48d7334a078af487ecc0717592` |
| NVGFramebuffer.kext | 0.1.11 | `b201466eb47d87da2a6c580955c4399fae5a87412bd556cad2a9ce17cb57981a` |
| NVGMetal.bundle frontal (B2) | final15 | `a6400805e656e45540b45545aa406a1c76c1f885ad42145b59122bff9f599648` |

NVGGL, NVGGL.loader, libnvggl_nv, nvggl_publish, libnvg_vulkan y VT (todos B2): SHA256SUMS-usuario.txt.
nvgrm, nvgdisplay y nvga son enlaces a b/ (salida completa de build_kext.sh); nvgfb/NVGFramebuffer.kext es copia.

## boot-args
Deben quedar: `-nvkmsnosmooth ipc_control_port_options=0 -v keepsyms=1 debug=0x100 xnvg=1 xnvgcrumb=1` (sin amfi).
Comprobado simulando profile_args de k1_usb.sh con el xnvg-profile.txt actual de la USB: k1_usb quita nvfb=1, nvaccel=1,
nvfbheads=4 (LEGACY_DROP) y amfi=0x80, pero deja amfi_get_out_of_my_way=0x1; b2_usb.sh lo quita. No sobra nada más.

## Comando único (Isaac)
```
cd ~/xnu-nvg-work/wt-diario && git pull -q && diskutil info disk3s1 | grep -q 'Volume Read-Only: *No' && sudo tools/tanda_final.sh instalar build/reinicio4-usb && sudo tools/install/b2_usb.sh /Volumes/EFI
```
Salida esperada: NVGMETAL_INSTALL PASS ... frontal a6400805e656e455, NVGGL_INSTALL PASS sin "replacing existing signature",
NVGGL_BOOT on, NVGA 0.6.45 en la aux KC, XnuNvgRM y NVGDisplay enabled=true en la USB, TANDA INSTALADA y
`B2_USB PASS` con las boot-args de arriba. Luego reinicia y elige la USB con F12.

Solo final15 (sin reiniciar): `cd ~/xnu-nvg-work/wt-diario && sudo tools/tanda_final.sh instalar build/final15`

## Vuelta atrás
- B2: `sudo cp /Volumes/EFI/EFI/OC/config.plist.antes-b2 /Volumes/EFI/EFI/OC/config.plist`
- No arranca: F12 al disco interno.
- Todo: `sudo tools/tanda_final.sh vuelta-atras build/reinicio4-usb`

## Pruebas tras el arranque
1. Yo: boot-args como arriba; kexts NVGRM, NVGDisplay, NVGA 0.6.45, NVGFB; AMFI deny = 0; pánicos y Xid.
2. Yo: ninguna "geometria rechazada" de NVGA: `/usr/bin/log show --last boot --predicate 'sender == "NVGAccelerator"' | grep -c "geometria rechazada"` = 0.
3. Yo, con el cerrojo: `tools/tanda/37-acc-pitch.sh k1-results/reinicio4-post/37-acc-pitch` (y nvgmetal_compute).
4. Isaac: Angry Birds, salir y volver con Cmd+Tab; después yo compruebo que no hay NVG_CONTROL_REFUSED cmd=0x3d06 en el log.
