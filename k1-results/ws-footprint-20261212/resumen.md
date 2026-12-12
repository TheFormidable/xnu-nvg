# WindowServer: footprint y crecimiento, y compilaciones de #240 y #241 (K1 24H241, 2026-12-12)

Arranque 15:57:08. `ws-footprint.txt` es de las 15:59:45. Bundle instalado entonces: el de las 14:50 (sin #240); NVGA 0.6.31.

| categoría (dirty) | MB | | categoría | MB |
|---|---|---|---|---|
| MALLOC_SMALL | 495 | | MALLOC_LARGE | 12 |
| MALLOC_TINY | 216 | | __DATA | 8,7 |
| IOKit | 200 | | stack | 0,6 |
| VM_ALLOCATE sin etiqueta | 170 | | __DATA_CONST | 0,6 |
| MALLOC_MEDIUM | 49 | | Owned unmapped | 0,5 |
| IOSurface | 49 | | MALLOC metadata | 0,4 |
| MALLOC_NANO | 40 | | __DATA_DIRTY | 0,3 |
| CoreAnimation | 18 | | IOAccelerator | 0,03 |

Total 1261 MB (phys_footprint 1452 MB): malloc 812 MB (64 %), IOKit 200 MB, IOSurface + IOAccelerator 49 MB.
Una sola foto no dice qué categoría crece. `footprint` sin sudo no ve WindowServer.

RSS en KB: 16:01:25 2741656; 16:01:55 2989132; 16:02:25 3806648; 16:02:55 4219836; 16:03:25 4612764;
16:06:39 7527560; 16:06:53-16:07:13 en `rss-tarde.txt`. Unos 15-17 MB/s.

Compilación desde 59d62818, sin instalar: NVGA 0.6.32 PASS, host_check PASS, pruebas de host PASS; NVGMetal.bundle PASS, PACK PASS, CHECK PASS.
Sin hacer: prueba de P3 directo en la GPU y MetalTest (pendientes del permiso de Isaac: el Mac está en el arranque K1).
