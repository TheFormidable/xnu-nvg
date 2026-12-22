# reinicio16-usb (provisional): kexts para NVIDIA 620.85.02, sin bundle todavía

Compilado el 21-dic en wt-diario desde la punta 75b8f1f0 (contiene 9206ff7d PA4 OS_SGT_PTR {sgt,gem} y 29f9c789 NVGRM
"model" del IOPCIDevice), con NVG_DRIVER_VERSION=620.85.02 y OGKM f6913565. Sin GPU, sin instalar nada.

| kext | versión | sha256 del ejecutable | frente a reinicio15b |
|---|---|---|---|
| XnuNvgRM (--uvm) | 620.85.02 | `51dc227f2119723beaf8570f7a53c47c206a30d994fdf47e4a5d838e015c6f2f` | nuevo (era 8819679d) |
| NVGAccelerator | 620.85.02 | `8a1708eac1874b342b10498163fa27a1f3911554f5e86e9f2349b5c25d613e29` | nuevo (era 294913c6) |
| NVGDisplay | 620.85.02 | `34a7acba05e54ae250bffc9fe6433477056054c7938d3cf447a8ddf17e7c51e1` | igual |
| NVGFramebuffer | 0.1.13 | `c561a58367d994f0c078b8e7d18e9e7a5e61cf24ca43e3fd942433455be2ba29` | igual |

- K1 BUILD PASS, D2 BUILD PASS, NVGA A3m BUILD PASS, NVGFB compilado; OGKM sin cambios.
- `tools/check_paquete.sh build/reinicio16-usb`: PAQUETE PASS (scripts ejecutables, todo 620.85.02 según DRIVER,
  los 4 kexts resuelven todos sus símbolos). `tools/check_paquete.sh --fuente`: PAQUETE PASS.
- Falta: el bundle NVGMetal (final52), NVGGL/NVGVideo, la firma B2 y el comando de instalación.

## Audio HDMI (21-dic)

- NVGFramebuffer hay que recompilarlo (asociación de audio, `nvgfb_audio.inc`); el hash de la tabla queda viejo.
- OpenCore: añadir `NMHDA.kext` (`kernel/audio/nmhda`, después de Lilu y AppleALC) y desactivar `SimpleHDA.kext`
  (`MinKernel` 25: en Sequoia nunca cargó). NMHDA compilado sin avisos (Lilu 1.7.2 DEBUG, MacKernelSDK 3f75008) en
  `~/xnu-nvg-work/lilu-sdk/out/NMHDA.kext`, sha256 `5f0686a9f2deb29a9a1bf1c37f0c215dfb99da50bf0ba9c1e3d3b8a0a9f12bdd`. Sin instalar. Lilu cargado en el Mac: 1.7.3.
- Comprobar: `sysctl debug.nmhda` y `system_profiler SPAudioDataType` (salida HDMI).
