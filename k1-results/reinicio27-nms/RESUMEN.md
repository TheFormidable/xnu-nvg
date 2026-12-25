# No Man's Sky en reinicio27 (25-dic 02:17-02:24)

Isaac jugó con texturas Standard y MetalFX Spatial; configuración guardada: AntiAliasing=MetalFXSpatial, MetalFXQuality=Performance
(Isaac luego probó «ultra quality»). Dice que los fps bajan demasiado en ultra quality con Spatial.

- 0 Xid, 0 hash_mismatch, 0 GPUHang, ningún assert de NVRM, WindowServer 159 sin reinicio, sin informes de caída del juego.
- VRAM: 1,6-1,9 GB al cargar, **máxima 7152 MB** (de 8 GB) a las 02:21, 7130 MB a las 02:23 (vigila.out cada 30 s).
- NVGMetal: 624/624 recetas de pipeline listas en 32 s, 0 rechazadas. MetalFX: la fábrica temporal pasa por NVGMetal
  (+supportsDevice -> YES (DLSS)), pero el juego usa Spatial, que sigue siendo el de Apple: DLSS no interviene.
- Dos rechazos de la fachada al arrancar (02:19:19): NVG_SYSMEM_RESULT/ioctl 0xc0384627 con errno 95 (no soportado), sin efecto visible.
- Sin cifras de fps en los registros. Nota: el detector de "juego abierto" del guion fallaba a ratos (juego=-); la VRAM sí es fiable.
