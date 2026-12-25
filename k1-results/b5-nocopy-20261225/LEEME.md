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

## Ronda 2 (4f729f9cd, 02:01:44-02:01:46 local, cerrojo, Xid 0 antes y 0 después)
- 39 checks, 0 failed: PASS. Los 3 no-copy «with capture replay» (capture addresses: buffer 0x0, memory = su dirección):
  el driver da la dirección de la memoria, no la del buffer. Las dos reconstrucciones conservan las 3 direcciones.
- stderr: «3 no-copy buffers imported again, 0 at a new GPU address» en las dos; «device rebuilt ... 0 CPU mappings moved,
  0 handle values seen before». NVG_CPU_REBIND 10, todas rc=0; 0 NVG_CPU_HOLD.
- Rechazos de la fachada en el arranque del proceso (antes de la primera reconstrucción; iguales en las pasadas a/b y en
  la sonda de reinicio27): 2 NVG_SYSMEM_RESULT rc=-1 (ioctl 0xc0384627, errno 95) y, en el log unificado, un control
  0x2080012f con status 0x56. Ficheros ronda2-*: ronda2.out y ronda2.err.txt (solo «nvg:», NVG_CPU_* y esos rechazos).
