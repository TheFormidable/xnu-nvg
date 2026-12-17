# reinicio5-usb: arranque K1 desde la USB con XnuNvgRM de 1024 clientes, NVGA 0.6.45 con tablas grandes, final16 y B2

Preparado el 17-dic sin sudo y sin instalar nada. Kexts y bundle desde fc35e7a0 (dd52adf, 9e5dcd9, 657cc3e, e59dd72):
XnuNvgRM con 1024 clientes y UVM (build_kext.sh --uvm desde 909724d4, con dc9055a: /dev/nvidia-uvm, 137 objetos uvm, valla ISR; NVGDisplay reenlazado contra él), NVGA 0.6.45 con tablas grandes, NVGGL con 4096 contextos, vfd.c con 64 clientes por descriptor.
Bundle de usuario = final16: test_abi_runtime 0 FAIL; con el XnuNvgRM antiguo cargado (reinicio3/32 clientes) compute 63/63 y
tanda 52 PASS / 0 FAIL / 3 SKIP, así que también se puede instalar suelto (build/final16). Firmado B2 + b2_sign_extra; CHECK PASS.

## Contenido (sha256 del ejecutable)
| pieza | versión | sha256 |
|---|---|---|
| XnuNvgRM.kext | 620.70.06 (--uvm) | `13b8bf2fc3a0b4f2b1c3af9f96f47358522f3f3b07b347d4e5cb35fd476e489f` |
| NVGDisplay.kext | 620.70.06 | `332adf81e2780aa8b7631ffb7915c43e357ae5f6ab1c3caab3ecd9f9aa3282d7` |
| NVGAccelerator.kext | 0.6.45 | `129ec2753f390e5ea1b951866cf71f6526bc689533e5d051ad495f0fb1c3eedf` |
| NVGFramebuffer.kext | 0.1.11 | `b201466eb47d87da2a6c580955c4399fae5a87412bd556cad2a9ce17cb57981a` |
| NVGMetal.bundle frontal (B2) | final16 | `b1ffa7a135550291cf95662477d5f1fa9361b055a5c917f5edd7c2778a927ac6` |

NVGGL, NVGGL.loader, libnvggl_nv, nvggl_publish, libnvg_vulkan y VT (todos B2): user/SHA256SUMS.txt.
nvgrm, nvgdisplay y nvga son enlaces a b/; nvgmetal, nvggl y vtplugin enlaces a user/ (salida completa de build_kext.sh); nvgfb/NVGFramebuffer.kext es copia.

## boot-args
Deben quedar: `-nvkmsnosmooth ipc_control_port_options=0 -v keepsyms=1 debug=0x100 xnvg=1 xnvgcrumb=1` (sin amfi).
Comprobado simulando profile_args de k1_usb.sh con el xnvg-profile.txt actual de la USB: k1_usb quita nvfb=1, nvaccel=1,
nvfbheads=4 (LEGACY_DROP) y amfi=0x80, pero deja amfi_get_out_of_my_way=0x1; b2_usb.sh lo quita. No sobra nada más.

## Comando único (Isaac)
```
cd ~/xnu-nvg-work/wt-diario && git pull -q && diskutil info disk3s1 | grep -q 'Volume Read-Only: *No' && sudo tools/tanda_final.sh instalar build/reinicio5-usb && sudo tools/install/b2_usb.sh /Volumes/EFI
```
Salida esperada: NVGMETAL_INSTALL PASS ... frontal b1ffa7a135550291, NVGGL_INSTALL PASS sin "replacing existing signature",
NVGGL_BOOT on, NVGA 0.6.45 (tablas grandes) en la aux KC, XnuNvgRM y NVGDisplay enabled=true en la USB, TANDA INSTALADA y
`B2_USB PASS` con las boot-args de arriba. Luego reinicia y elige la USB con F12.

Solo final16 (sin reiniciar): `cd ~/xnu-nvg-work/wt-diario && sudo tools/tanda_final.sh instalar build/final16`

## Vuelta atrás
- B2: `sudo cp /Volumes/EFI/EFI/OC/config.plist.antes-b2 /Volumes/EFI/EFI/OC/config.plist`
- No arranca: F12 al disco interno.
- Todo: `sudo tools/tanda_final.sh vuelta-atras build/reinicio5-usb`

## Pruebas tras el arranque
1. Yo: boot-args como arriba; kexts NVGRM, NVGDisplay, NVGA 0.6.45, NVGFB; AMFI deny = 0; pánicos y Xid.
2. Yo: ninguna "geometria rechazada" de NVGA: `/usr/bin/log show --last boot --predicate 'sender == "NVGAccelerator"' | grep -c "geometria rechazada"` = 0.
3. Yo, con el cerrojo: `tools/tanda/37-acc-pitch.sh k1-results/reinicio5-post/37-acc-pitch` (y nvgmetal_compute).
4. Isaac: Angry Birds, salir y volver con Cmd+Tab; después yo compruebo que no hay NVG_CONTROL_REFUSED cmd=0x3d06 en el log.
