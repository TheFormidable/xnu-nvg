# Pestañas Brave, reinicio16 (bb114c32, NVGMetal con 96af858f), 2026-12-21 23:11 local

pestanas.sh 10 8 3, perfil en /tmp. Datos crudos: ~/xnu-nvg-work/k1-results/pestanas-20261221-231153. Comparado con reinicio15 (pestanas-20261221-183902).
Ruido: Isaac estaba usando el Mac (3 s sin tocar al empezar, 0 s al acabar) y abrió Información del Sistema a las 23:13:58.

| gpu | r15 | r16 pasada 1 (caché fría) | r16 pasadas 2-3 |
|---|---|---|---|
| SEQ, CPU del proceso GPU | 3,4 s | 3,08 s | 1,65 s |
| SEQ rAF >50 ms / máx. | 4 / 407 ms | 5 / 479 ms | 3 / 206 ms, 2 / 153 ms |
| Ráfaga FCP p50 | 534 ms | 542 ms | sin dato (None) |
| Ráfaga, CPU del proceso GPU | 1,1 s | 0,93 s | 0,90 s, 0,94 s |
| Ráfaga rAF >50 ms / máx. | 1 / 183 ms | 2 / 146 ms | 3 / 131 ms, 2 / 140 ms |

Sin GPU, en r16: ráfaga FCP 396 ms (414 ms en r15), CPU del proceso GPU 0,1 s, rAF >50 ms 0. La ráfaga con GPU sigue un 37 % peor.

La caché del Helper sí se escribe: $TMPDIR/TemporaryItems/com.theformidable.nvgmetal/pipelines/com.brave.Browser.helper, con 1008 KiB de pipelines y un recipes.nvgrc de 856 KiB (escrito en la pasada 1). El Helper no deja log, así que no hay «N of M». Las líneas que salen son del proceso browser, con com.brave.Browser a 0 KiB y 0 recetas, porque el browser no compila.

Muestras del proceso GPU en las 3 ráfagas (fuera de las esperas): el proceso está casi parado, con 0,9 s de CPU.
1. -[NVGMTLCommandBuffer commit] → nvg_cmd_commit_hooks → nvg_pthread_mutex_lock (59)
2. xnvg_rm / nvg_guest_ioctl_abi (58)
3. nvg_vfd_root_free / nvg_guest_root_free (54)
4. nvga_call (40)
5. nvg_vfd_alloc_event (34) y nvg_present_commit → nvg_guest_surface_refresh (32)
Además, __psynch_mutexwait (111-187 muestras), con nvg_lock_timed_at en el hilo principal.

Conclusión: 96af858f arregla el arranque (la CPU del proceso GPU baja a la mitad con la caché caliente). El exceso de la ráfaga no es CPU de compilación. Hay que buscarlo en la latencia de presentación y de commit: el candado de los commit hooks y las ioctl RM síncronas de free/alloc de eventos por cada commit.
