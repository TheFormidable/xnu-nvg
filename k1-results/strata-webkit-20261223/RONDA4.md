# Ronda 4 (23-dic ~04:07-04:20): Strata v0.2.39, modelo cargado con el boton

- Reproducido. 04:15:28 (antes de cargar, VRAM ~1.9 GB): negro en la barra lateral desde y=512 del contenido
  (tesela 512x512 (0,1) recortada). Durante la carga aparecen ademas franjas negras de ~6 px arriba en las
  columnas x>=512. Siempre alineado a la rejilla de teselas de WebKit.
- Sale en la captura de la ventana y en la pantalla. Persistio >4 min, con el modelo cargado y tras descargarlo.
- Window > Zoom NO lo quita (la franja aparece en varias columnas). Se quita solo cuando WebKit repinta la zona.
- Modelo cargado bien: VRAM hasta 7.1 GB usada, motor 10.5 GB RSS, "Listo"; descarga bien.
- Registros durante la carga: 0 rmt refused, 0 MAP_BIG_PAGE, 0 Xid, 0 page-on/off fallidos, 0 errores de
  command buffer. host-evicted 652 sin cambios. No hay correlacion con 0x1f.
- page-off-calls sube durante el uso (1861 -> 1925) aunque la GPU no deberia escribir teselas de WebKit.
- No se pudo volcar la IOSurface (no global): sigue sin saberse si el negro esta en memoria de sistema o en la
  copia de VRAM.
- Hipotesis (SIN confirmar): un page-off escribe VRAM antigua/vacia sobre la memoria de la tesela (el grant de
  escritura marca el video como mas nuevo aunque WindowServer solo lea), y la copia "hacia delante" de WebKit
  propaga el negro. Siguiente paso: registrar por superficie cada page-off (id, tamano) en nvga_surf/nvga_cache
  y ver si hay alguno de teselas de 1048576/778240 B; si lo hay, no marcar escritura para importaciones que
  solo leen. Requiere instalar la kext: proximo reinicio.
