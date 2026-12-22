# reinicio16-usb (provisional): kexts para NVIDIA 620.85.02, sin bundle todavía

Compilado el 21-dic en wt-diario desde la punta 75b8f1f0 (contiene 9206ff7d PA4 OS_SGT_PTR {sgt,gem} y 29f9c789 NVGRM
"model" del IOPCIDevice), con NVG_DRIVER_VERSION=620.85.02 y OGKM f6913565. Sin GPU, sin instalar nada.

| kext | versión | sha256 del ejecutable | frente a reinicio15b |
|---|---|---|---|
| XnuNvgRM (--uvm) | 620.85.02 | `51dc227f2119723beaf8570f7a53c47c206a30d994fdf47e4a5d838e015c6f2f` | nuevo (era 8819679d) |
| NVGAccelerator | 620.85.02 | `8a1708eac1874b342b10498163fa27a1f3911554f5e86e9f2349b5c25d613e29` | nuevo (era 294913c6) |
| NVGDisplay | 620.85.02 | `34a7acba05e54ae250bffc9fe6433477056054c7938d3cf447a8ddf17e7c51e1` | igual |
| NVGFramebuffer | 0.1.13 | `65a5cc3c8be9c60bed5d8a1821d5ca430f4f981ba454f4f8672cba0c0bdc535f` | nuevo, con audio (era c561a583) |
| NMHDA (audio HDMI, Lilu) | 1.0.0 | `5f0686a9f2deb29a9a1bf1c37f0c215dfb99da50bf0ba9c1e3d3b8a0a9f12bdd` | nuevo (GPL-3.0, referencia) |

- K1 BUILD PASS, D2 BUILD PASS, NVGA A3m BUILD PASS, NVGFB compilado; OGKM sin cambios.
- `tools/check_paquete.sh build/reinicio16-usb`: PAQUETE PASS (scripts ejecutables, todo 620.85.02 según DRIVER,
  los kexts resuelven todos sus símbolos). `tools/check_paquete.sh --fuente`: PAQUETE PASS.
- Falta: el bundle NVGMetal (final52), NVGGL/NVGVideo, la firma B2 y el comando de instalación.

## Audio HDMI (21-dic)

- NVGFramebuffer hay que recompilarlo (asociación de audio, `nvgfb_audio.inc`); el hash de la tabla queda viejo.
- OpenCore: añadir `NMHDA.kext` (`kernel/audio/nmhda`, después de Lilu y AppleALC) y desactivar `SimpleHDA.kext`
  (`MinKernel` 25: en Sequoia nunca cargó). NMHDA compilado sin avisos (Lilu 1.7.2 DEBUG, MacKernelSDK 3f75008) en
  `~/xnu-nvg-work/lilu-sdk/out/NMHDA.kext`, sha256 `5f0686a9f2deb29a9a1bf1c37f0c215dfb99da50bf0ba9c1e3d3b8a0a9f12bdd`. Sin instalar. Lilu cargado en el Mac: 1.7.3.
- Comprobar: `sysctl debug.nmhda` y `system_profiler SPAudioDataType` (salida HDMI).

## NMHDA en el paquete (22-dic, punta 3f2f4142)

- NVGFramebuffer recompilado desde la punta con `nvgfb_audio.inc` (620.85.02, kmutil resuelve todo): `65a5cc3c`.
- `build/reinicio16-usb/nmhda/NMHDA.kext` + `SHA256SUMS`: copia de `lilu-sdk/out` (el fuente no cambió desde ec779ff4,
  Info.plist idéntico). Pide `as.vit9696.Lilu` 1.2.0; la EFI lleva Lilu 1.7.3 (compatible desde 1.2.0): enlaza.
- `kernel/k1/k1_usb.sh k1 ... --nmhda DIR`: copia NMHDA, lo pone en Kernel > Add después de Lilu y AppleALC (STOP si
  Lilu falta, está apagado o es más viejo de lo que pide NMHDA; nada cambia), y apaga SimpleHDA.kext anotándolo en
  `disabled=` de xnvg-profile.txt. `uvm`, o `k1` sin `--nmhda`, apagan NMHDA y vuelven a encender SimpleHDA.
  Apagarlo un arranque: `--with -nmhdaoff`, o el config.plist anterior que queda junto al nuevo en la EFI.
- `tools/tanda_final.sh instalar DIR` pasa `--nmhda DIR/nmhda` si existe.
- `tools/check_paquete.sh`: la dependencia fuera del paquete se busca en `NVG_EXTRA_KEXTS` (por defecto
  `/Volumes/EFI/EFI/OC/Kexts`, luego `~/xnu-nvg-work/lilu-sdk/efi`, copia de Lilu 1.7.3 de la EFI). Si no está, es
  más vieja o OpenCore no la carga: FAIL. Arreglado de paso: el chequeo 4 no seguía enlaces con el grep de macOS.
- Pruebas: `tools/test_k1_usb_nmhda.sh build/reinicio16-usb` 12/12 sobre una copia del config.plist (la EFI real sin
  tocar, md5 igual); `tools/check_paquete.sh build/reinicio16-usb` PAQUETE PASS (NMHDA: 341 símbolos, 330 en KPIs, 11
  de Lilu 1.7.3 de OpenCore); `--fuente` PAQUETE PASS; `tools/test_check_paquete.sh` 13/13.
- Falta: el bundle NVGMetal (final52), NVGGL/NVGVideo, la firma B2 y el comando de instalación.

## Audio HDMI (21-dic)

- NVGFramebuffer hay que recompilarlo (asociación de audio, `nvgfb_audio.inc`); el hash de la tabla queda viejo.
- OpenCore: añadir `NMHDA.kext` (`kernel/audio/nmhda`, después de Lilu y AppleALC) y desactivar `SimpleHDA.kext`
  (`MinKernel` 25: en Sequoia nunca cargó). NMHDA compilado sin avisos (Lilu 1.7.2 DEBUG, MacKernelSDK 3f75008) en
  `~/xnu-nvg-work/lilu-sdk/out/NMHDA.kext`, sha256 `5f0686a9f2deb29a9a1bf1c37f0c215dfb99da50bf0ba9c1e3d3b8a0a9f12bdd`. Sin instalar. Lilu cargado en el Mac: 1.7.3.
- Comprobar: `sysctl debug.nmhda` y `system_profiler SPAudioDataType` (salida HDMI).
