# B5: recuperación de WindowServer tras un fallo real, reinicio35 (26-dic): PASS

Prueba de Isaac: `sh ~/xnu-nvg-work/recuperacion.sh probar` → «RECUPERACION PASS», WindowServer 159 → 159, Xid 1 → 2.
Paquete arrancado reinicio35 (desde 64e60060, que contiene 1075fb191), arranque 00:45:44, `NVG_RECOVER=1`.
Revisión solo de lectura; los crudos (registro unificado de WindowServer desde 01:43, kernel NVRM/NVGA/XnuNvgRM/NVGFB
desde 01:50, NVGMetal de otros procesos desde 01:50) se quedan en el Mac, `~/xnu-nvg-work/k1-results/b5-ws-pass-20261226/`.

## Secuencia (hora local)

| hora | qué |
|---|---|
| 01:53:43.454 | WindowServer: «fault test asked (…FAULT_TEST-WindowServer): one write to an unmapped GPU address»; 01:53:43.455 «ws function nvg_fault» |
| 01:53:45.978, 01:53:46.505 | NVGA: «hold: completion not reported after deadline» (2) |
| 01:53:46.795 | IOAcceleratorFamily2: «IOAccelDisplayPipeTransaction time out after 300ms. framebufferIndex=0» |
| 01:53:48.274 | **Xid 109, pid=159 WindowServer, channel 0x4, CTX SWITCH TIMEOUT, Info 0x41c005** (el fallo pedido; la escritura a una dirección sin mapear se ve como CTX SWITCH TIMEOUT, igual que en la sonda) |
| 01:53:48.494 | NVGA: otro «hold: completion not reported after deadline» |
| 01:53:56.970 | NVGFB: 2× «getPixelInformation refused: mode 0x2 …» |
| 01:54:02.009–.015 | WindowServer: 3 «command buffer failed (…): device lost (GPU fault)»; «fault test: command buffer status 5 … the GPU device was lost»; «IOSurface 97 plane 0: hold 100673 remains unresolved … recovery required» |
| 01:54:02.149 | fachada: el único volcado, «NVG_DMA_UNMAP_UNTRACKED dma=0xbeef0202 … rc=0 status=0x57» |
| 01:54:02.542 | **«device rebuilt after a loss (generation 1, 4 memories, 222 buffers)»**, «device rebuilt after a GPU fault (generation 1)» |
| 01:54:02.591 | WindowServer vuelve a importar IOSurfaces y presenta |

Del fallo pedido a la pérdida detectada pasan 18,6 s; de la pérdida a la reconstrucción, 0,53 s. Durante esos ~18 s
el escritorio no presentó (tiempo de espera de la transacción de pantalla a los 3,3 s, `getPixelInformation` rechazado).

## Contadores de la reconstrucción

- En el registro unificado: «4 memories, 222 buffers», generación 1; una marca NVG_DMA_UNMAP_UNTRACKED (la del volcado);
  NVG_HEAP_FREE_UNBOUND, NVG_HEAP_FREE_PINNED, NVG_FREE_REFUSED, NVG_DMA_UNMAP_REFUSED, NVG_OSDESC_REFUSED: 0 líneas.
- **No se ven** (van a stderr de WindowServer, que no se guarda): «no-copy buffers imported again (…)», «N of M textures
  on imports had a handle…», «CPU mappings moved», «device rebuild armed». Las cuentas de marcas solo salen cuando la
  fachada vuelca, así que 0 líneas no prueba 0 marcas.

## Después (01:54:03 hasta 01:55:16)

- WindowServer: 0 líneas de error (fallo, error, rechazo, «device lost», «not rebuilt», timeout, watchdog, reset) de
  NVGMetal, SkyLight o CoreAnimation; en los 10 minutos anteriores (01:43–01:53), tampoco ninguna. NVGMetal escribe
  ~520 líneas/min después frente a ~1370/min antes, todas «presentation: IOSurface … imported» / «another texture on the
  memory this process imported already», que es lo normal al rehacer las importaciones. Ventana de después corta (~1 min).
- Kernel: ningún Xid nuevo después de 01:53:48. Xid del arranque: 2 (01:51:19 nvgmetal_recover, prueba de la app;
  01:53:48 WindowServer).
- Otras apps con NVGMetal desde 01:50 (Mail, WallpaperVideoExtension, Terminal, iconservicesagent): ninguna línea de
  «lost», «not rebuilt», «fail» ni caída; solo nvgmetal_recover (su propia prueba de las 01:51).
- Informes de caída: ningún `.ips` desde 01:50 en `~/Library/Logs/DiagnosticReports` ni `/Library/Logs/DiagnosticReports`.

## Estado a las 01:55

- WindowServer pid 159, 10,8 % CPU, RSS 531 MiB, 1 h 09 min arrancado. No hay una medida anotada de reinicio35 con
  qué compararlo.
- VRAM (ioreg, PerformanceStatistics): usada 1,78 GiB, libre 5,80 GiB, «GPU Memory Utilization» 1 %; inUseVidMemoryBytes
  420,5 MiB; recoveryCount 0 (contador de IOAccelerator, no el nuestro). Sin medida previa de reinicio35 para ver si la
  reconstrucción dejó memoria sin liberar; mirarlo otra vez dentro de un rato.

## Segunda mirada (02:58, una hora después)

Mismo arranque (00:45:44), WindowServer sigue siendo el pid 159.

| | 01:55 | 02:58 |
|---|---|---|
| WindowServer CPU | 10,8 % | 5,0 % (top: 5,7 %) |
| WindowServer RSS | 531 MiB | 537 MiB |
| VRAM usada (ioreg) | 1,78 GiB | 2,04 GiB |
| VRAM libre | 5,80 GiB | 5,54 GiB |
| inUseVidMemoryBytes | 420,5 MiB | 398,6 MiB |
| GPU Memory Utilization | 1 % | 21 % |
| Xid del arranque | 2 | 2 (los mismos: 01:51:19 nvgmetal_recover, 01:53:48 WindowServer) |

- Cerrojo de GPU suelto; ninguna prueba de otro hilo en marcha (ni sondas nvgmetal_*, ni vkcube, ni rebuild_core_probe).
  Apps con ventana: Claude, Terminal, Brave, Finder, SKlauncher y las del sistema. La VRAM usada sube 260 MiB, pero no
  hay una medida en reposo con las mismas apps, así que no se distingue de lo que usan ellas; `inUseVidMemoryBytes` (lo
  que cuenta el acelerador) baja 22 MiB y el RSS de WindowServer apenas cambia: ninguna señal clara de memoria sin liberar.
- WindowServer desde 01:55: 14959 líneas de NVGMetal/SkyLight, **0** con fallo, error, rechazo, «lost», «not rebuilt»,
  SPILLED, «VRAM full» o watchdog.
- Informes nuevos desde 01:55: solo un `tgmem_…diag` de las 02:24:18 en `/Library/Logs/DiagnosticReports` (aviso de escrituras a disco
  del programa `tgmem` de una carpeta del usuario, de las 00:55:03 a las 02:24:17; no es de WindowServer ni de la GPU); ningún `.ips`.
