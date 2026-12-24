# Brave lento con GPU, reinicio26 (traza.sh de c00951b39), 2026-12-24 18:41 local

Datos crudos: ~/xnu-nvg-work/k1-results/traza-20261224-184117. Sin Xid nuevo.
Ruido: Isaac estaba usando el Mac al empezar (8 s sin tocar). Al acabar llevaba 252 s sin tocar.

| modo | quieta fps | scroll fps | con traza fps |
|---|---|---|---|
| gpu (Graphite/Dawn sobre NVGMetal) | 23,7 | 20,2 | 19,8 |
| sw (--disable-gpu) | 58,6 | 75,3 | 93,6 |
| gl (ANGLE GL) | 61,2 | 72,9 | 87,4 |
| ganesh (sin Graphite, ANGLE Metal sobre NVGMetal) | 60,2 | 78,7 | 91,6 |
| sincomp | 58,4 | 75,0 | 90,6 |
| sinvsync | 32,6 | 0,3 | 46,7 |

Recuperan los fps todos los modos que quitan Graphite/Dawn: ganesh, que sigue usando NVGMetal por ANGLE, gl y sincomp. La causa está en el camino Graphite/Dawn → NVGMetal, no en NVGMetal en general.

Qué paso cambia entre gpu y ganesh (por frame):
- DrawToScheduleOverlay: 101 ms frente a nada. DisplayScheduler:pending_swaps: 100 ms frente a 0,2 ms. Graphics.Pipeline.DrawAndSwap: 118 ms frente a 7,8 ms.
- El trabajo de CPU del proceso GPU es poco: Display::DrawAndSwap 1,1 ms, SwapBuffers 2,1 ms, Present/CommitPresentedFrameToCA 0,4 ms. Los 100 ms son espera a que Dawn dé el swap por terminado (completion/scheduled del command buffer).
- CrGpuMain: RasterDecoderImpl::DoEndRasterCHROMIUM::Flush, 880 veces en 3 s (unas 15 por frame), 2,6 ms de media y 17,5 ms de máximo, 2,3 s en total. Cada flush de Graphite es un commit de MTLCommandBuffer. En r16 cada commit pasaba por nvg_cmd_commit_hooks (mutex) y por una ioctl RM de alloc/free de evento.
- En el renderer, SubmitCompositorFrameToPresentationCompositorFrame vale 171 ms frente a 9 ms: es la consecuencia.

Hipótesis: con Graphite, la latencia entre el commit y su manejador completed/scheduled (o la señal del MTLSharedEvent) en NVGMetal es de unos 100 ms. Con 2 swaps pendientes como máximo, Chromium se queda en unos 20 fps. A eso se suman unos 15 commits por frame, cada uno con 2,6 ms de coste síncrono. ANGLE (ganesh) hace pocos commits grandes y no espera así.
Siguiente: medir con NVGMetal la latencia de commit → completed handler, y de signal → notifyListener de MTLSharedEvent, con muchos commits pequeños. Después, mirar cómo la referencia entrega los completados (hilo done_main/event poll).

## Eventos de presentación y línea temporal (eventos-y-linea-temporal.txt; script tools/pestanas/linea_temporal.py)
- gpu: DrawToScheduleOverlay 60× con 101,5 ms de media (máx. 157). pending_swaps 58× con 100,4 (máx. 154).
- gpu, lo demás es despreciable: CommitPresentedFrameToCA 0,37 ms, ScheduleOverlays 0,11 ms, WaitForCommandsToBeScheduled::Dawn 0,07 ms (máx. 1,2), ApplyBackpressure(::Metal) 0,00 ms y OnVSyncPresentation 0,00 ms.
- ganesh: solo pending_swaps, con 0,21 ms.
- DrawAndSwap lento de 169 ms (mediana 118): CrGpuMain está ocupado casi todo el tiempo, con tareas seguidas de 4 a 40 ms y ningún hueco de más de 5 ms. Tiempo propio:
  - RasterDecoderImpl::DoEndRasterCHROMIUM::Flush: 121 ms (34×, 3,6 ms cada uno)
  - SkiaOutputSurfaceImplOnGpu::FinishPaintRenderPass: 39 ms (7×, 5,5 ms)
  - PutChanged 5 ms, SwapBuffers 5 ms, Deserializing 4,5 ms
- VizCompositorThread está ocioso, con huecos de unos 10 ms entre ticks: espera a CrGpuMain.

Corrección de la hipótesis: no es latencia del manejador completed. El swap se queda en cola detrás de los flushes de Graphite en CrGpuMain. Cada flush de Graphite (Context::submit → Dawn → commit de MTLCommandBuffer en NVGMetal) cuesta unos 3,6 ms de CPU síncrona. Son unos 17 flushes por frame, más FinishPaintRenderPass, y saturan el hilo. Encaja con r16: commit → nvg_cmd_commit_hooks (mutex) y la ioctl RM de alloc/free de evento en cada commit.
