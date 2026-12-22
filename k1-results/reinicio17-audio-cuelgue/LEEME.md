# reinicio17: cuelgue al activar el audio HDMI (NMHDA), 22-dic 03:27

## Qué pasó
- Isaac ejecutó audio-hdmi/tools/pruebas/audio.sh (la versión que activaba NMHDA de una sola vez).
- A las 03:27:02 se ejecutó `debug.nmhda_on: 0 -> 1` (pasos.txt). El Mac se colgó en el acto: vivo.log no recoge nada después, y la última línea del núcleo es de las 03:26:57.
- Pánico (Kernel-2026-12-22-101112.panic, guardado al arrancar a las 10:11), con uptime de 2555 s, es decir, ~03:27:03:
  - «Local APIC error, ESR: 8» en la CPU 5. ESR bit 3 = Receive Accept Error: llega una interrupción que ninguna CPU acepta.
  - mp_kdp_enter: NMI pendiente en las CPUs 0-4 y 6-11; solo 1 de 12 responde.
  - Lectura: al encender el controlador HDAU de la GPU, todas las CPUs quedan bloqueadas con las interrupciones cortadas. Es coherente con una interrupción (MSI) mal dirigida o con una lectura PCI que nunca vuelve.
- En los minutos previos, ni Xid ni NVRM en el registro.

## Después, en el arranque nuevo (10:11, USB)
- Kexts cargados: NVGRM, NVGDisplay, NVGFB, NVGA y NMHDA. `debug.nmhda`: «probe HDAU held until debug.nmhda_on=1» (sin enganchar). 0 Xid.
- EFI de la USB: XnuNvgRM 51dc227f, NVGDisplay 0e55c356, NMHDA 2146870b; config.plist OK (plutil -lint); verifyVolume de la EFI sin errores (verify-efi.txt).
- Disco: el sistema (/) da exit 0. El volumen de datos da 3 avisos «Resource Fork xattr is missing or empty for compressed file» (inodos 3112602, 3138693 y 3138716) y fsck lo marca «corrupt and needs to be repaired», aunque termina «appears to be OK», exit 0 (verify-data.txt). Puede ser del apagado a botón; sin root no se puede ver qué archivos son.
- No quedó cerrojo de GPU.
