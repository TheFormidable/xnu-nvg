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

## La fuga: causa encontrada (16:12)

Entre los dos footprints (15:59:45 y 16:08:34): total 1261 -> 8752 MB. MALLOC_SMALL +4920, MALLOC_TINY +2175, MALLOC_NANO +387; el resto casi igual. Todo es malloc.
`ws-heap.txt` (16:08:24): 9 086 275 bloques sin tipo, 9652 MB. Unos 346 800 bloques de cada uno de los tamaños 14 KB (4972 MB), 2.5 KB, 1.5 KB, 1 KB, 880, 848, 704, 688, 592, 464, 416, 400, 272, 256, 176, 160, 96 y 64 B, y el doble de 768, 128, 112 y 16 B: un mismo objeto de unos 27,5 KB repetido, unos 480-515 por segundo.

`metal/core/nvg_render.c`: cada segmento de render reservaba un VkCommandBuffer secundario nuevo. Al acabar, el pool se reiniciaba con vkResetCommandPool y se reutilizaba, pero eso no libera sus command buffers: quedaban para siempre.
Arreglo: los command buffers se guardan con su pool y se vuelven a grabar. Compilado en `build/nvgmetal-leak`; sin probar en la GPU. La correspondencia entre el objeto de 27,5 KB y el command buffer es por lectura del código, no por traza de reservas.
