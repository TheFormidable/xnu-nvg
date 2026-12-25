# B5 buffers sin copia: rebuild_core_probe sobre reinicio27 instalado (25-dic, sin fallo de GPU)

Sonda de b4c0549f8 (su núcleo metal/core va enlazado en ella; el runtime es el instalado de reinicio27, 74bfd6e0, que no
lleva b4c0549f8: ese commit solo cambia metal/core). Con cerrojo, 01:55:49-01:55:51 local. Xid: 0 antes, 0 después.

| pasada | resultado | no-copy | rebuild 1 | rebuild 2 |
|---|---|---|---|---|
| a) por omisión | 38 checks, 0 failed: PASS | 3 «plain» | 0 de 3 direcciones conservadas | 3 de 3 |
| b) NVG_NOCOPY_REPLAY=0 | 38 checks, 0 failed: PASS | 3 «plain» | 1 de 3 | 3 de 3 |

En (a) los tres no-copy salen «plain» sin la línea «refused capture replay»: la reproducción de captura no se pidió
(want = recover==1 && mem_capture && buf_capture && nocopy_replay; recover mode es 1). Sin investigar.
stderr (solo las líneas «nvg:» y NVG_CPU_*) en *.err.txt: NVG_CPU_REBIND 10 con rc=0 en cada pasada, 0 NVG_CPU_HOLD,
«device rebuilt ... 0 handle values seen before» en las dos reconstrucciones de cada pasada.
