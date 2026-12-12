# WindowServer: muestra de 10 s (15:34:55) y asserts del RM (15:30), K1 24H241, 2026-12-12

8465 muestras por hilo. Las tablas self/inclusive y por hilo están en `reparto.txt` (guion `tree.py`); quitan las esperas ociosas.
Las llamadas al RM esperan dentro de `mach_msg2_trap`: es tiempo de hilo ocupado, no CPU de usuario demostrada.

Hilos ocupados: principal 2481 (29 %), Thread_2230 (fin de comandos de NVGMetal) 650, 2237 128, 2226 81, 2228 70.

| reparto (3498 muestras ocupadas) | muestras | % |
|---|---|---|
| RM: reservar/liberar memoria, mapear/desmapear VA y CPU | 1336 | 38 |
| ICD de NVIDIA (sin símbolos) | 710 | 20 |
| memmove en nvg_present_commit (P3) | 369 | 11 |
| bzero en nvg_buffer_create (P3) | 358 | 10 |
| SkyLight/CoreAnimation/CoreDisplay | 262 | 7,5 |
| espera de mutex | 202 | 6 |
| resto de libnvg_abi | 154 | 4 |
| resto de NVGMetal | 62 | 2 |
| IOSurface (lock) | 6 | 0,2 |

Causa visible en el código: `p3_copies` (`metal/core/nvg_present.c:1487`) crea un buffer nuevo por superficie y subida;
`nvg_buffer_create` (`metal/core/nvg_device.c:1020`) lo pone a cero y después se sobrescribe entero con memcpy.
Las reservas/liberaciones del RM en el hilo principal encajan con ese buffer, pero la pila del ICD no tiene símbolos y no lo prueba.

Memoria: `sample` da 7,0 GB de huella para WindowServer a los 25 min; `ws-rss.txt` tiene el RSS posterior.

## Asserts `vaHi <= pMemBlock->end` (gpu_vaspace.c:1801)

Proceso: mediaanalysisd (pid 401), al importar IOSurfaces 1920x1080 BGRA (0x7e9000) para análisis de fotos.
Entre 15:29:50 y 15:30:25: 27 mapeos de 0x7f0000; 11 fallan con 0x1f y 16 salen bien.
Fallan exactamente los 11 cuya VA cae alineada a 2 MiB (0xdf6d600000, 0xdf6dc00000, 0xdf76c00000...); ninguno de los otros 16 lo está.
Lectura: con VA alineada a 2 MiB el RM usa páginas de 2 MiB y redondea el final a 0x800000, fuera de la reserva de 0x7f0000.
64 rechazos desde el arranque, todos de ese pid; el último assert a las 15:34:33 y ninguno en los 2 minutos previos a la comprobación.

## Fuga probable en WindowServer

El RSS sube de 8 238 064 a 8 361 976 KB entre 15:37:09 y 15:37:49: unos 3 MB/s con el escritorio sin tocar. No se ha visto qué reserva crece.
