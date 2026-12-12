# Arreglo de la fuga de WindowServer, K1 12-dic 16:27 (NVGA 0.6.32), bundle sin instalar

Bundle `build/nvgmetal-leak` (P3 directo, command buffers secundarios reutilizados). 0 Xid y 0 asserts en el log de cada pasada.

| Prueba | Resultado | RSS del proceso (5 s -> final) |
|---|---|---|
| nvgmetal_present, P3 directo, 1800 fotogramas | PASS 54/54; 1800 presentados; sin SIGSEGV | ver `directo.rss` |
| nvgmetal_present, `NVG_P3_DIRECT=0`, 1800 fotogramas | PASS 54/54; 1799 presentados; sin SIGSEGV | ver `cpu.rss` |
| nvgmetal_render | PASS 231/231 (con la sonda corregida) | dura menos de 1 s |
| MetalTest (sin MetalFX) | 42 PASS, 0 FAIL, 0 SKIP | `leak-metaltest.rss` |

MetalTest usa el bundle sin instalar con `shim.m` (solo en su proceso).

La primera pasada de nvgmetal_render se bloqueó (`render.txt`, `render2.txt`): NVGMetal cuenta para el límite de 64 command buffers de
una cola los que siguen vivos, aunque ya hayan terminado (`nvg_cb_create`, `cq->alive`), y la sonda guardaba todos en un solo autorelease
pool. Metal documenta el límite para los no terminados, así que una aplicación que los retenga también se bloquearía. La sonda está
corregida (un pool por caso); el driver no.

No medido: WindowServer con el bundle del arreglo, que solo se ve al instalarlo.
