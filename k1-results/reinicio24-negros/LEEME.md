# reinicio24: fondo negro en Strata (23-dic 19:34, sin modelo cargado)

- Kext NVGA cargado: UUID 57903D40-9755-3765-A852-10D9F933534C (= build/reinicio24-usb). debug.nvga_seedorder=0. 0 Xid, sin pánico nuevo.
- Captura de Isaac 19:34:40: todo el fondo del panel derecho negro; barra lateral y controles bien. La captura de la ventana a las 19:35:29 ya salía bien (se repintó, o la captura de ventana no ve lo mismo que la pantalla: no se puede distinguir).
- swap-presented=0, swap-refused=0 (la vía de swap no interviene).
- kernel-nvga.log (desde 19:33:30) y resumen.py -> resumen.txt:
  - DIRTY en teselas: solo por «Claude Helper» (205 líneas), nunca por Strata/WebKit/WindowServer.
  - Las 1734 «CPU write of a tile not uploaded again» caen en superficies marcadas por Claude Helper.
  - Las 18 superficies de tesela subidas por WindowServer: 0 escrituras rechazadas, 0 DIRTY.
- Conclusión: en este caso el negro NO se explica con las teselas rechazadas. El fondo es una capa grande y el registro no traza planos que no sean de 1048576/778240 B (la línea 0.6.38 sale 1 de cada 1024), así que no se puede decir qué superficie es ni si se subió.
- Falta: traza para planos grandes (tamaño, superficie, pid dueño, DIRTY/subida/rechazo), sin muestreo al menos tras abrir la app.

## sonda/ (19:38-19:42, kext 57903D40, sin instalar)

- 19:38 la Strata que había quedado abierta ya se veía bien en pantalla (no se redimensionó ni tapó).
- Strata abierta sin modelo: aperturas 1, 3 y 4 bien; la 2 quedó tapada por Claude y no se pudo ver (por eso la 4).
- tools/pixeles/webkit_fondo.m, 3 veces: nunca negro.
- Sin ninguna apertura negra, no hay nada que comparar. Conteos en sonda/resumen.txt.
