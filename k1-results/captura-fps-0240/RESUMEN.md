# Captura de pantalla con juego abierto: caída de FPS (18-dic, 02:36:02)

Solo lectura. Captura: "Captura de pantalla 2026-12-18 a las 2.36.02 a. m..png" (es la única de hoy en el Escritorio, archivo de las 02:36:09).
NVGAccelerator 0.6.50, RM 620.70.06. boot-args: ver boot-args.txt.

## Ventana 02:35:50–02:36:30 (ventana-023550-023630.txt, 6008 líneas)
- page-on: 8, todos "page-on over an imported plane" (diag, count 2) sobre planos importados. page-off: ninguno. Hay 2 "escrita por CPU sin page-off, se vuelve a subir": superficie 224 a las 02:36:08.895 y superficie 199 a las 02:36:26.
- 02:36:02.33–02:36:07: 11 "A4: el id es de otra IOSurface ahora; plano viejo retirado" (superficies 35, 36, 60, 80, 81, 84, 89, 93, y otra vez 35, 36, 60). Es WindowServer, que recrea sus planos al arrancar screencaptureui. Entre ellos va la 35, de 8294400 B (3840x540x4 = 7680 B/fila).
- screencaptureui (pid 2988) abre su propio dispositivo NVGMetal: 131 llamadas facade (alloc/control/ioctl) en 02:36:03.
- WindowServer: deja de importar presentaciones entre 02:35:58 y 02:36:01 y después baja de unas 40/s a unas 2–9/s durante la captura (02:36:02–02:36:07). Vuelve a 23–36/s a las 02:36:23.
- java (Minecraft, pid 1787): 11 "crash: signal 11 at 0x4/0x8" capturadas por nvg_crash_handler. Momentos: 02:35:50, 02:36:02 (x2), 02:36:06, 02:36:07, 02:36:08, 02:36:24 (x2), 02:36:25 (x3). La JVM usa SIGSEGV para sus null checks implícitos, pero cada uno pasa por nuestro manejador y se registra con backtrace.
- Varios MetalTest (una tanda de pruebas) se ejecutaron a la vez, 02:35:53–02:35:57, y compilaron pipelines (296 recetas en unos 800 ms cada uno).
- Kernel: unas 120 líneas/s fijas de "diag: head scans a new plane" y "...  b". Son 2 por flip, alternando el plano 1 y el 3 cada unos 16 ms, todo el tiempo, haya captura o no.
- Xid: 0.

## Contadores (acumulados desde el arranque, ioreg.txt)
nvga-copy-stats: page-on 30442 llamadas, 115404 MiB, 49751 ms, máx 102 ms; page-off 366 llamadas, 254 MiB, 101 ms, máx 15 ms.
nvga-lock-waits: locks 395161, contended 8722, wait 10835 ms, longest 113 ms, over-100ms 3.
Al ser acumulados, no se puede saber cuánto corresponde a la captura.
