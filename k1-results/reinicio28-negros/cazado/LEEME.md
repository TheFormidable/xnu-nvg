# Cuadro negro cazado en reinicio28 (25-dic 03:20)

- negro.jpg: zona negra x 241, y 66, 1438x512 (pantalla 1920x1080): la primera fila de teselas de 512 px de la ventana
  de Strata (1438x920). despues.jpg: misma zona, sigue negra (solo se repintó el botón «Nuevo chat»).
- Teselas de la rejilla de 1440x892 (512x512, 416x512, 512x380, 416x380): su memoria de sistema es negra (176-256 de 256
  puntos), subidas por WindowServer (U, G), valid 3, sin D. La única 512x512 con contenido es la de mediaanalysis (1/256).
- Lectura: lo negro ya está en la IOSurface que NVGA sube; no lo pone la presentación. Falta saber quién deja la memoria
  así (el pintor de WebKit o algo anterior). sys-black cuenta como negro también lo transparente, y en planos valid 1
  (solo VRAM) no dice nada. Lista completa: sys_black.txt. Capturas solo en el Mac.
