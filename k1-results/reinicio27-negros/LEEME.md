# reinicio27 (74bfd6e0): cuadros negros en Strata sin modelo (solo lectura)

- Strata (PID 17131) registra líneas de 02:33:11 a 02:35:46; al mirar (02:36) ya no estaba abierta. No la abrí ni la cerré.
- Isaac: sale negro cuando parece que va a crear una tarjeta nueva. No hay hora exacta del cuadro negro.
- No existe ~/xnu-nvg-work/dumpsurf.log: no hay estado de planos, así que la superficie no está identificada.
- kernel-nvga.log desde 02:33:11: sin refused, sin Xid. "el id es de otra IOSurface ahora; plano viejo retirado" 938 veces;
  "diag tile upload" 912; "escrita por CPU sin page-off ... se vuelve a subir" 11 (se suben, no se pierden).
- nvgmetal.log: WindowServer repite "another texture on the memory this process imported already" (IOSurface 48, 262, 117...).
  Ninguna de las dos cosas está probada como causa.
- Falta: con el negro en pantalla, `sudo sysctl debug.nvga_dumpsurf=1` y guardar las líneas NVGA en ~/xnu-nvg-work/dumpsurf.log.
