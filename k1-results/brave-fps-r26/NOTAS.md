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

## Sample del hilo principal del proceso GPU (CrGpuMain) bajo commit (18:54, modo gpu, 8 s; datos en ~/xnu-nvg-work/k1-results/traza-20261224-185448)
Esta pasada: quieta 13 fps, scroll 16 fps, con traza 21 fps. Árbol completo en sample-commit-arbol.txt.
-[NVGMTLCommandBuffer commit] suma 1493 de las 5345 muestras del hilo (28 % del tiempo real). Dentro del commit, un 94 % es espera y un 6 % CPU:
- nvg_cmd_commit_hooks → commit_hook → nvg_present_commit: 97,6 %
  - IOConnectCallStructMethod → mach_msg2_trap, una llamada síncrona al kext NVGA: 89,7 %
    - k_refresh → nvg_vfd_surface_refresh → native_surf_share (nvga_surf_share, escape SURF_DIRTY/SURF_VRAM): 58,7 %, de ello 54,2 % en el kernel
    - k_state → nvga_call: 34,7 %. En PA4 (19-dic) era el 0,8 %; ahora es el segundo bloque.
  - k_hold: 1,1 %; nvg_surface_refresh_v1: 1,2 %; dlsym (dyld) por commit: 1,1 %
- nvg_lock_timed_at → __psynch_mutexwait: 3,9 %
- No aparece nada de bridge_signal, nvg_event_create, alloc_event/root_free, nvg_cb_commit ni vkQueueSubmit con peso: el envío Vulkan no es el coste.
- FinishPaintRenderPass y DoEndRasterCHROMIUM no salen como marcos: Brave no tiene símbolos. El commit cuelga directamente de ChromeMain+offset.

La espera exacta: el hook de presentación de cada commit hace llamadas IOKit síncronas al kext NVGA, refresh (SURF_DIRTY) y state, y el hilo se queda bloqueado dentro del kernel. Con unos 17 commits por frame en Graphite, el frame se pasa de 50 ms. Es lo mismo que PA4 (k_refresh, 28 % el 19-dic), ahora con k_state añadido.

## Reparto de todo CrGpuMain (mismo sample, 5345 muestras; sample-reparto-crgpumain.txt)
| bloque | % | espera / CPU |
|---|---|---|
| libnvg_abi llamado desde el driver NVIDIA (ELF sin símbolos «???», sin NVGMetal en la pila) | 50,5 | 2533 / 164 |
| NVGMetal commit (nvg_present_commit → NVGA) | 27,9 | 1400 / 93 |
| Brave/Dawn sin símbolos | 8,2 | 0 / 439 |
| NVGMetal fuera de commit | 6,9 | 134 / 236 |
| otros («???» en CPU) | 5,7 | 0 / 304 |
| espera ociosa del bucle | 0,8 | 42 / 0 |

El hilo no está ocioso nunca: el 99 % del tiempo trabaja o espera al kernel.

Dentro del 50,5 % del driver:
- nvg_guest_alloc_event → nvg_vfd_alloc_event → alloc_root → xnvg_rm (IOConnectCallScalarMethod): 1394 muestras, 26 % del hilo
- nvg_guest_open_abi → nvg_vfd_open → xnvg_open → IOServiceOpen / IOServiceGetMatchingService: 390, 7,3 %. Abre la conexión de control otra vez en cada evento.
- nvg_pthread_mutex_lock desde el driver: 560, 10,5 %, en espera
- os_event, register, gpu_info y heap: unos 3 % juntos

Es el patrón del driver de Linux: cada fence o semáforo con OS event abre nvidiactl, asigna un NV01_EVENT_OS_EVENT y lo libera. Nuestro open y nuestro alloc son llamadas IOKit síncronas, y además el open repite IOServiceGetMatchingService y IOServiceOpen.

NVGMetal fuera de commit: encodeSignalEvent:value: 2,5 % en espera, renderCommandEncoderWithDescriptor: 1,9 % de CPU, render_draw/endEncoding/set* menos del 1 % cada uno.

Llamadas al kext por commit (según el código de metal/core/nvg_present.c; sin contador en el log):
- k_state = plane_ready() en wait_foreign_writers. Es una llamada surf_state por cada (superficie, plano) ajeno que use el command buffer, en cada commit y sin ninguna condición.
- k_refresh = refresh_used(). Es una llamada por cada plano usado cuya semilla de IOSurface cambió.
- La semilla cambia cuando alguien bloquea la IOSurface para escribir por CPU. En la traza, el renderer hace ClientSharedImage::Map 59 veces en 3 s (una por frame).
- Cuántas superficies hay no sale del sample. Para contarlo hay que leer pd->st.refreshed, o poner un contador en el log, y volver a pasar por GPU.
