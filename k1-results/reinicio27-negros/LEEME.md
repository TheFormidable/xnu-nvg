# reinicio27 (74bfd6e0): cuadros negros en Strata sin modelo (solo lectura)

- Strata (PID 17131) registra líneas de 02:33:11 a 02:35:46; al mirar (02:36) ya no estaba abierta. No la abrí ni la cerré.
- Isaac: sale negro cuando parece que va a crear una tarjeta nueva. No hay hora exacta del cuadro negro.
- No existe ~/xnu-nvg-work/dumpsurf.log: no hay estado de planos, así que la superficie no está identificada.
- kernel-nvga.log desde 02:33:11: sin refused, sin Xid. "el id es de otra IOSurface ahora; plano viejo retirado" 938 veces;
  "diag tile upload" 912; "escrita por CPU sin page-off ... se vuelve a subir" 11 (se suben, no se pierden).
- nvgmetal.log: WindowServer repite "another texture on the memory this process imported already" (IOSurface 48, 262, 117...).
  Ninguna de las dos cosas está probada como causa.
- Falta: con el negro en pantalla, `sudo sysctl debug.nvga_dumpsurf=1` y guardar las líneas NVGA en ~/xnu-nvg-work/dumpsurf.log.

## Volcado de planos (02:41:40, Strata PID 19636 abierta desde 02:38:53)

- dumpsurf.log: 274 planos de 512 KiB o más; estados de evento todos 0. Resumen: `python3 -I dumpsurf_resumen.py dumpsurf.log`.
- No hay captura del cuadro negro (la más reciente del Escritorio es de las 5:36 p. m. del 24).
- Planos de WindowServer del tamaño de la ventana (1546x943/971) y teselas 512x431/512x512: subidas (U) seguidas de G, salvo
  526.0 (1546x971, valid 1, R G H D). Ningún evento lleva nombre de Strata ni de WebKit.
- Eventos R repetidos (seed se mueve y no se vuelve a subir, valid 1 = solo VRAM): sobre todo Brave, Claude Helper y
  WindowServer. R no distingue una escritura de CPU de un avance del seed por la GPU.
- Conclusión: el volcado no identifica ningún plano de Strata perdido. No cubre planos de menos de 512 KiB y guarda 8 eventos.
