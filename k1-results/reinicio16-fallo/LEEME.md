# reinicio16: arranque desde la USB sin escritorio (21-dic 22:48)

- Arranque fallido 9CCF8B74 (22:48:12 a ~22:49:42, apagado a mano); ahora disco 22:50:46. Sin pánico (ni .panic ni
  aapl,panic-info); xnvg-crumb sigue en "18 shutdown" del arranque reinicio15b (el fallido no lo tocó).
- El núcleo llegó entero: NVRM 620.85.02, BAR1 8192 MiB, firmware 85.02 (espera 1,5 s), NVGFB encendió 1920x1080
  @ 99,65 Hz y su asociación de audio "connector 1 HDMI (ok)", NVGA armó pantalla y Metal y soltó el boot hold
  (22:48:18.870). 0 Xid, 0 AMFI deny.
- WindowServer (pid 159) se lanzó a las 22:48:16.92 y no escribió nada más: en reinicio15b, 6 ms después ya iba por
  "Retrieve User by ID" y "Server is starting up" (ws-r15b-referencia.txt). Nunca hubo escritorio ni crash de WS.
- 22:49:17 "busy timeout (60 s): multiple entries holding the registry busy, IOKit termination queue depth 30"
  (RootDomainUserClient): el registro de IOKit no se aquietó en todo el arranque. En reinicio15b no pasó.
- Lo único nuevo en el núcleo frente a reinicio15b es audio en la GPU: "HDAU: match category IODefaultMatchCategory
  exists", "IOHDAFamily: Sound assertion in IOHDACodecDevice at line 146", y carga Lilu -> NMHDA -> IOHDAFamily ->
  AppleHDAController (22:48:18.9-19.5). Con SimpleHDA (reinicio15b) nada se enganchaba a la función de audio de la GPU.
- Sospechoso: NMHDA (con SimpleHDA apagado) engancha AppleHDAController/IOHDACodecDevice al audio HDMI de la GPU, el
  códec no responde bien (assertion) y el registro queda ocupado; WindowServer espera a que se aquiete. No probado:
  no hay spindump del arranque fallido.
- Paso mínimo: misma USB sin NMHDA (k1 sin --nmhda: NMHDA apagado, SimpleHDA encendido) y B2. El resto de reinicio16
  queda instalado (NVGMetal 0566466b, NVGGL, NVGVideo, NVGA, NVGFB 65a5cc3c).

## Con lo que vio Isaac (verbose, negro 1 s, verbose, negro definitivo)

- Negro 1 s y vuelta al verbose = el modeset de NVGFB (22:48:18.861 "lit: 1920x1080 @ 99,65 Hz", consola redibujada).
- WindowServer siguió vivo tras lanzarse: a las 22:48:20.384 NVGA atendió "A6: OpenGL .../NVGGL" (la consulta del
  acelerador que en reinicio15b hizo WS 1,5 s antes de cargar NVGMetal). Pero de WindowServer no se guardó NINGUNA
  línea propia del arranque (ni "Server is starting up", ni las de NVGMetal "env ... from env.txt" que en reinicio15b
  salen 0,3 s después de A6): no se puede saber si NVGMetal 0566466b llegó a cargarse. Ningún .ips ni crash de WS o
  loginwindow (DiagnosticReports: solo el shutdownStall de las 22:47 del arranque anterior). Sin flips después del
  modeset en el log.
- El sistema siguió vivo sin imagen: núcleo hasta 22:49:18, launchd hasta 22:49:42; luego nada hasta el arranque
  del disco a las 22:50:48 (apagado a mano).
- Dos sospechosos, sin prueba definitiva: (1) NMHDA/audio de la GPU (lo único nuevo en el núcleo, assertion del
  códec, registro ocupado 60 s); (2) NVGMetal 0566466b dentro de WindowServer (lo nuevo en espacio de usuario; en la
  tanda funcionó en procesos normales, no en WS). Primero (1): un solo cambio, en la USB, que no toca lo instalado.
  Si vuelve el negro, (2): restaurar NVGMetal de final51 con su restore.sh desde el disco.

## Después (22:57): sin NMHDA hay escritorio

- Mismo paquete reinicio16 sin NMHDA: WindowServer arranca (22:57:26.9) y hay imagen. En los registros desde el 20-dic,
  "Sound assertion ... line 146", "HDAU: match category" y el busy timeout solo salen en el arranque fallido.
- NMHDA queda como causa por bisección; el mecanismo NO está probado (WindowServer calla desde 16.92, antes del audio).
- Arreglo: NMHDA no engancha nada en el arranque; se activa con `sudo sysctl debug.nmhda_on=1` con escritorio. Sin probar.
