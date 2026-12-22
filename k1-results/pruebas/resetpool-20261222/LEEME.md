# vkResetCommandPool (99f9ce4f1) frente a vkResetCommandBuffer: sonda latencias, superficie IOSurface, 2×300 command buffers
Dos NVGMetal.bundle por ruta iguales salvo ese commit. 0 Xid.
| | antes | después |
|---|---|---|
| cadena fps | 917.6 | 914.4 |
| commit->completed p50/p90 (cadena) | 0.140/0.151 | 0.139/0.149 ms |
| commit->completed p50/p90 (10 ms) | 0.177/0.211 | 0.180/0.214 ms |
| NVG_RM_EVENT alloc / free | 643 / 627 | 643 / 627 |
| NVG_HEAP_EXTRA | 445 | 445 |
| NVG_WORKER_SPARSE_MAP | 10 | 10 |
La sonda reproduce el RM event por command buffer (~1,07) y el heap (~0,74), no el sparse map (Brave: ~1 por command
buffer). El reinicio del pool no cambia nada: la hipótesis no se sostiene. Aquí cada alloc de event no cuesta casi nada
(0,14 ms de commit a completed); en Brave, con más hilos, sí.
