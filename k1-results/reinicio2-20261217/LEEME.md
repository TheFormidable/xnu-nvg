# reinicio2: pasada del reinicio único con instalación en el disco interno (17-dic)

Lo preparé sin sudo, sin instalar nada y sin reiniciar. Todo se compiló desde HEAD 1416edee (claude/nvga-24H241).
HEAD incluye f1398c1 (b1-interno), 8da6b47 (valla ISR), R7/R8/R11 (d0d44582, 8efa4692, 7b02713d, aa891dff),
811e152, 53a8091, 49105be, 369b3dbd, 694adb86, e9bfed1e, 37c7e56b y 1416ede (NVGA 0.6.43).

## Contenido
- kexts/: los 4 kexts para `xnvg_interno.sh`. Todos dan BUILD PASS; los logs están en b/*.out. sha256 de cada ejecutable:
  - NVGAccelerator.kext 0.6.43 a30561cbbd437384402bb4a17df85c9ba8f87b5294b34b7dd7ee97f5d9d6925e
  - NVGDisplay.kext 620.70.06 dac968c2cea7eadd23f460d01c0ee4c9b8f3094fd1a0a2792cb10149be96fe66
  - NVGFramebuffer.kext 0.1.11 907a6ed7a9d2f5656f3d781c2cb1e05f1f1c8d76ee8717954844f347baedbfc1
  - XnuNvgRM.kext 620.70.06 e8b944fdfb98ddd216eb0a80807a83906504a19db109f534efd008c2aeb895f2
  - XnuNvgRM: kernel/k1/build_kext.sh, con el k0c reutilizado de build/reinicio.
  - NVGDisplay: kernel/display/build_kext.sh, enlazado contra ese NVGRM.
  - NVGAccelerator 0.6.43: kernel/accel/kext/build_kext.sh. Lo compilé desde HEAD y no hizo falta usar wt-pitch64.
  - NVGFramebuffer: kernel/nvgfb/build_kext.sh target.
- nvgmetal/NVGMetal.bundle: receta de final11, firmado con B2 (identidad 02ae4327…, 55 twins). NVGMETAL_CHECK PASS.
  - sha256 del frontal firmado: a64864b85dcd0e00ecc72aaa8151906c48d12a63b75bde3046f03aaf4759f536
  - La tanda corrió sobre el bundle SIN firmar (frontal 83b500d0…): PASS 52, FAIL 0, SKIP 3 (k1-results/reinicio2-*/tanda).
- nvggl/ y vtplugin/: copiados de final11, porque sus fuentes no han cambiado.
- plan.out: salida de `tools/install/xnvg_interno.sh plan build/reinicio2/kexts`. No cambia nada. La EFI interna ya estaba montada en /Volumes/NO NAME.
  La test collection no se construyó porque necesita sudo; con sudo la construye el propio plan o instalar.
- b2-interno/: el B2 adaptado al disco interno, solo preparado.
  - config-xnvg-b2.plist: es config-xnvg.plist del plan con estos cambios:
    - Lilu → AMFIAnchor → AnchorInjector, copiados de la config-b2.plist del USB.
    - AMFIPass queda Enabled=false.
    - boot-args sin amfi_get_out_of_my_way=0x1 ni amfi=0x80 (el objetivo de docs/B2-AMFI.md).
    - plutil OK.
  - Kexts/: AMFIAnchor.kext y AnchorInjector.kext copiados de /Volumes/EFI/EFI/OC/Kexts (el USB). La EFI interna no los tiene.

## Orden de comandos para Isaac
Todo desde ~/xnu-nvg-work/wt-diario, con git en 1416edee o posterior.

1. Bundle de usuario: NVGMetal firmado, NVGGL y VT. En build/reinicio2 no hay nvga/, nvgfb/ ni nvgrm/ en la raíz, así que tanda_final no toca kexts:
   sudo tools/tanda_final.sh instalar build/reinicio2
2. Kexts y config del disco interno:
   sudo tools/install/xnvg_interno.sh plan build/reinicio2/kexts      (opcional: ahora sí construye la test collection; tiene que salir PASS)
   sudo tools/install/xnvg_interno.sh instalar build/reinicio2/kexts --confirmo-disco-interno
3. B2 en la EFI interna (/Volumes/NO NAME; montarla si no lo está). Hazlo DESPUÉS del paso 2, que reescribe config.plist:
   sudo cp -R build/reinicio2/b2-interno/Kexts/AMFIAnchor.kext build/reinicio2/b2-interno/Kexts/AnchorInjector.kext "/Volumes/NO NAME/EFI/OC/Kexts/"
   sudo cp "/Volumes/NO NAME/EFI/OC/config.plist" "/Volumes/NO NAME/EFI/OC/config.plist.antes-b2"
   sudo cp build/reinicio2/b2-interno/config-xnvg-b2.plist "/Volumes/NO NAME/EFI/OC/config.plist"
   (config-xnvg-b2.plist ya lleva las boot-args xnvg=1 xnvgguard=1 que pone el paso 2.)
4. Reiniciar desde el disco interno (sin USB).
5. Tras el reinicio:
   tools/tanda_final.sh pruebas
   tools/tanda/37-acc-pitch.sh k1-results/reinicio2-post/37-acc-pitch   (NVGA 0.6.43: ioreg nvga-pitch-rows = driver y 0 texturas de WindowServer por P3)
   log show --last boot --predicate 'sender == "AppleMobileFileIntegrity"' | grep -ci deny   (B2: tiene que dar 0 rechazos)

## Vueltas atrás
- Si tras el reinicio WindowServer queda sin Metal: vuelve a config.plist.antes-b2 (comando abajo), o elige -xnvgoff en el picker de OpenCore.
- Solo las filas de 128 B (NVGA 0.6.43): añade el boot-arg nvgapitch=0 en el picker de OpenCore, o en boot-args. Vuelve al comportamiento anterior (P3) sin desinstalar nada.
- Solo B2: sudo cp "/Volumes/NO NAME/EFI/OC/config.plist.antes-b2" "/Volumes/NO NAME/EFI/OC/config.plist". Los kexts AMFIAnchor y AnchorInjector se pueden quedar en Kexts/, porque no se cargan si no están en la config.
- Un arranque sin el driver: -xnvgoff en el picker de OpenCore.
- Kexts y config interna: sudo tools/install/xnvg_interno.sh vuelta-atras. Restaura la collection y el config.plist de antes del paso 2, lo que también quita B2. El boot guard lo hace solo tras 2 arranques sin escritorio estable.
- Bundle de usuario: sudo tools/tanda_final.sh vuelta-atras build/reinicio2
