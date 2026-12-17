# reinicio3-usb: segundo arranque K1 desde la USB, con B2 (AMFI sin amfi_get_out_of_my_way)

Preparado el 17-dic sin sudo y sin instalar nada. Kexts compilados desde 4c5e019c; HEAD 3bdc95d9 no cambia kernel/.
Bundle de usuario = final13 (Metal desde 3b5f22c5, tanda 52 PASS / 0 FAIL / 3 SKIP, firmado B2).

## Contenido (sha256 del ejecutable)
| pieza | versión | sha256 |
|---|---|---|
| XnuNvgRM.kext | 620.70.06 | `e8b944fdfb98ddd216eb0a80807a83906504a19db109f534efd008c2aeb895f2` |
| NVGDisplay.kext | 620.70.06 | `dac968c2cea7eadd23f460d01c0ee4c9b8f3094fd1a0a2792cb10149be96fe66` |
| NVGAccelerator.kext | 0.6.44 | `dd05bb77f0ef45983f826e80406cf5eb2f9057993d0a27b890f10e34838f10e6` |
| NVGFramebuffer.kext | 0.1.11 | `907a6ed7a9d2f5656f3d781c2cb1e05f1f1c8d76ee8717954844f347baedbfc1` |
| NVGMetal.bundle frontal (firmado B2) | final13 | `0294af4f5578a0d2dd04715aeb286c1c21aa79e9f11b39bdd207b10cf5f1ef75` |
| NVGGL (firmado B2) | final13 | `1dba8ed162ea4411619d3115df45c2d74ce7cadea229d54f55da36215ebfa2ba` |
| NVGGL.loader (copia suelta, firmada B2) | final13 | `578022e5e9d489d624d93d9934bf462cc8acffa007d8787e53f0c215dc45e057` |
| libnvggl_nv.dylib (B2) | final13 | `32d3495284c8b5cecee1ad8c6d949e8a57dcdec9ad82ec48583425b946d14d74` |
| libnvg_vulkan.dylib de nvggl/ (B2) | final13 | `15a723cc16d3147fa8a66f625dd411b0009efd055a2ef3142a107923b5299ef5` |
| nvggl_publish (B2) | final13 | `570b1df69fd8e1ab2d2d029a71b38061717f8ecfef64d0581bba2fe8e8658334` |
| VT plugin NVGVideoDecoder (B2; código = final12) | final13 | `dc0ba52ab964aac80669279a3844924213bfe219ac556c86e43173ceedbd57d8` |

nvgrm, nvgdisplay y nvga son enlaces a b/ (salida completa de build_kext.sh); nvgfb/NVGFramebuffer.kext es una copia.

## B2 en la USB
`tanda_final.sh instalar` llama a `k1_usb.sh k1`, que vuelve a escribir boot-args desde el perfil guardado en la USB
(xnvg-profile.txt, que lleva amfi_get_out_of_my_way=0x1). Por eso B2 va **después**, con `tools/install/b2_usb.sh`:
deja `config.plist.antes-b2` (la anterior pasa a config.plist.antes-b2.<fecha>), pone Lilu → AMFIAnchor → AnchorInjector
activados, AMFIPass desactivado y quita amfi_get_out_of_my_way y amfi= de boot-args. k1_usb no toca esas entradas de Kernel>Add.
Comprueba lo escrito (PlistBuddy puede devolver 0 en un volumen de solo lectura) y es idempotente.
b2/config-usb-b2.plist es el resultado de aplicarlo a una copia del config.plist actual de la USB (b2/config-usb-actual.plist);
plutil OK; diff en b2/diff.txt:

```
boot-args antes:   -nvkmsnosmooth amfi_get_out_of_my_way=0x1 ipc_control_port_options=0 -v keepsyms=1 debug=0x100 xnvg=1 xnvgcrumb=1 nvgace=1 nvgfbgamma=1 nvgaspm=1 nvgfbhdr=1 nvgfbxform=1
boot-args después: -nvkmsnosmooth ipc_control_port_options=0 -v keepsyms=1 debug=0x100 xnvg=1 xnvgcrumb=1 nvgace=1 nvgfbgamma=1 nvgaspm=1 nvgfbhdr=1 nvgfbxform=1
Kernel>Add después:
 0 Lilu.kext True
 1 AMFIAnchor.kext True   (nuevo)
 2 AnchorInjector.kext True   (nuevo)
 3 AMFIPass.kext False   (nuevo)   (cambia)
 4 AppleALC.kext True
 5 AppleMCEReporterDisabler.kext True
 6 CtlnaAHCIPort.kext True
 7 NVMeFix.kext True
 8 RealtekRTL8111.kext True
 9 RestrictEvents.kext True
10 SimpleHDA.kext True
11 USBToolBox.kext True
12 UTBMap.kext True
13 VirtualSMC.kext True
14 XnuNvgRM.kext True
15 NVGDisplay.kext True
16 NVGFramebuffer.kext False
17 NVGAControl.kext False
resto NVRAM igual: True
resto Kernel igual: True
```

## Comando único (Isaac)
```
cd ~/xnu-nvg-work/wt-diario && diskutil info disk3s1 | grep -q 'Volume Read-Only: *No' && sudo tools/tanda_final.sh instalar build/reinicio3-usb && sudo tools/install/b2_usb.sh /Volumes/EFI
```
Salida esperada: `NVGMETAL_INSTALL PASS ... frontal 0294af4f5578a0d2`, `NVGGL_INSTALL PASS`, `NVGGL_BOOT` activado (esta vez lleva nvggl_publish),
NVGA 0.6.44 en la aux KC, en la USB XnuNvgRM y NVGDisplay enabled=true, `TANDA INSTALADA`, y al final
`B2_USB PASS /Volumes/EFI/EFI/OC/config.plist` con boot-args sin amfi_get_out_of_my_way ni amfi=. Luego reinicia y elige la USB con F12.
Si el grep falla, la EFI de la USB no está montada en escritura: `sudo diskutil unmount disk3s1 && sudo diskutil mount disk3s1` y repite.

Solo final13 (sin reiniciar, sin B2): `cd ~/xnu-nvg-work/wt-diario && sudo tools/tanda_final.sh instalar build/final13`

## Vuelta atrás
- Solo B2: `sudo cp /Volumes/EFI/EFI/OC/config.plist.antes-b2 /Volumes/EFI/EFI/OC/config.plist` (o desde otro arranque).
- Si no arranca o WindowServer se queda sin Metal: F12 → disco interno (sin USB arranca como siempre), y desde allí la línea anterior.
- Todo: `sudo tools/tanda_final.sh vuelta-atras build/reinicio3-usb`.
- Si AMFI rechaza algo, sale en el log de abajo y la vuelta atrás es config.plist.antes-b2.

## Firma B2 de todo lo que carga con AMFI activo
NVGMetal.bundle lo firma nvgmetal_elfsign.sh (55 gemelos). El resto lo firma \`tools/install/b2_sign_extra.sh DIR 02ae4327… ~/xnu-nvg-signing/signing.keychain-db\`:
NVGGL.bundle, NVGGL.loader (el ejecutable firmado aparte para la ruta del cargador, porque la firma del bundle no vale fuera de él),
libnvggl_nv.dylib, nvggl_publish, libnvg_vulkan.dylib y NVGVideoDecoder.bundle. Conserva los entitlements y flags que tuvieran
(todos tenían flags=0x0, sin runtime endurecido). Todos pasan \`codesign --verify --deep --strict\` y la cadena llega a
xnu-nvg Software Signing > Code Signing CA > Root CA. NVGGL_CHECK PASS y NVGMETAL_CHECK PASS (en reinicio3-usb y en final13).
nvggl_install.sh ya no vuelve a firmar ad hoc al instalar: respeta una firma que no sea ad hoc (keep_sig) y, si existe,
copia NVGGL.loader a la ruta del cargador. El plugin VT se copia con cp -R, que conserva la firma. Los kexts no cambian.

## Pruebas tras arrancar (las lanzo yo con el cerrojo)
1. `nvram boot-args` sin amfi_get_out_of_my_way; kmutil showloaded con XnuNvgRM, NVGDisplay, NVGAccelerator 0.6.44 y NVGFramebuffer.
2. AMFI: `/usr/bin/log show --last boot --predicate 'sender == "AppleMobileFileIntegrity"' | grep -ci deny` → 0.
3. Tanda: 40-air, 46-mtl-rechazos, 60-gl, 50-mtl-sondas (+ el resto de tools/tanda).
4. `tools/tanda/37-acc-pitch.sh k1-results/reinicio3-post/37-acc-pitch`.
