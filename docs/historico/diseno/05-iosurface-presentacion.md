# 05. Contrato de IOSurface y presentación

> **Histórico** (archivado el 24-dic-2026, antes en `metal/docs/05-iosurface-presentacion.md`). Refleja el diseño o las mediciones de su fecha; no describe el driver actual. Estado vigente: [README](../../../README.md) y [PENDIENTES](../../../docs/PENDIENTES.md).

**Parte de:** [docs/historico/diseno/00-INDICE.md](00-INDICE.md) · **Estado:** diseño · **Fecha:** 2026-12-03

El grupo C investiga y mide (100 Hz, zero-copy, frames en vuelo). Este documento fija el contrato que esa implementación debe cumplir para que NVGMetal no herede ni la copia actual ni el modelo de NVK. WindowServer no se toca.

## 1. Situación de partida

| ruta | cómo llega el frame a la IOSurface | coste |
|---|---|---|
| B (referencia, NVK) | NVK importa la VRAM de la IOSurface (escape 0xE2) y dibuja en ella; la sincronización va por el surface fence (selector 12) **[DF]** | +0,25 ms de GPU en ventana |
| C (propietario actual) | dibuja en una `VkImage` privada y copia cada frame a las páginas de la IOSurface importadas como memoria del host (`VK_EXT_external_memory_host` → `ALLOC_OS_DESCRIPTOR`) **[DF]** | +1,6 ms de GPU; frames clavados a 10,05 ms (100 Hz) sin vsync **[DF]**, causa no aislada **[H]** |

Lo que hace posible B no es NVK, es el kernel: NVAccel guarda las IOSurfaces en VRAM y NVRM sabe darlas a otro cliente RM y seguir quién escribe en ellas. NVGMetal usa esas dos piezas por su contrato (RMT R9 y R10, [04](04-contrato-xnu-nvg-kernel.md)), no por NVK.

## 2. Modelo

```
CAMetalLayer ─ nextDrawable ─► IOSurface (VRAM, asignada por el IOAccelerator)
     │                                  │ R9 surface_share(id, plano) → objeto RM en el cliente del proceso
     │                                  ▼
     │                          nvg_surface_import → token vfd → VkImportMemoryFdInfoKHR → VkDeviceMemory
     │                                  ▼
     │                          VkImage con el layout de la IOSurface (lineal o block-linear, §4)
     │                                  ▼
     │                          la app dibuja directamente en ella (sin imagen privada intermedia)
     │                                  ▼
     │                          release a QUEUE_FAMILY_EXTERNAL + nvg_surface_publish(timeline, valor)
     │                                  ▼ R10 surface_fence: hold armado con el valor de compleción
     └─ presentDrawable ─► QuartzCore/WindowServer leen cuando el kernel dice "ready"
```

## 3. Ciclo de vida y propiedad

| fase | quién | qué |
|---|---|---|
| asignación | IOAccelerator (NVAccel hoy) | la IOSurface y su bloque de VRAM; NVGMetal no la asigna |
| import | nvg-core vía NGI | `nvg_surface_import`: obtiene el objeto RM (R9), lo importa en el driver NVIDIA y crea la `VkImage`. Se cachea por `(IOSurfaceID, plano, bloque)`; el bloque es el nombre que devuelve el kernel (`pad` de `NVRMSurfShareEsc` desde 3.0.7 **[DF, código]**) |
| invalidación | kernel | si la IOSurface cambia de bloque (`NVRM_SS_MOVED`), la entrada de caché se descarta y se reimporta. Nunca se escribe en un bloque que ya no es de la superficie |
| escritura | app | la `VkImage` es el render target. Un hold de escritura (R10) se abre al grabar el primer comando que escribe la superficie y se arma al hacer `commit` |
| publicación | nvg-core | al terminar: barrera de *release* hacia `VK_QUEUE_FAMILY_EXTERNAL` y `nvg_surface_publish` con el valor de compleción |
| lectura | WindowServer, capturas, otro proceso | esperan en el kernel a que el hold quede "ready" (contrato del surface fence actual, que ya entienden NVAccel y la ruta NVK de WindowServer) |
| liberación | nvg-core | al destruir la textura o cuando el proceso muere (el kernel cierra holds y objetos de la conexión) |

**Compatibilidad obligatoria:** como WindowServer sigue en la ruta NVK de la referencia, el lector es código de la referencia. El productor NVGMetal debe hablar el mismo protocolo de holds (R10) para que WindowServer no lea un frame a medias. Esto no copia código: cumple un ABI de kernel.

## 4. Formatos y tiling

- **Formatos mínimos:** `BGRA8Unorm(_sRGB)`, `RGBA16Float` (EDR), `BGR10A2Unorm`/`RGB10A2Unorm`, y para vídeo NV12/P010 de dos planos (un plano por import, como hace la referencia con `NVRM_SS_PLANE_RANGED` **[DF, código]**).
- **Tiling:** **[P]** no consta qué layout da NVAccel a una IOSurface en VRAM (pitch-linear o block-linear y con qué `kind` de página). La regla del contrato: el import declara el layout exacto con `VK_EXT_image_drm_format_modifier` (presente **[DF]**): `LINEAR` con el `bytesPerRow` real de la IOSurface, o el modificador block-linear de NVIDIA que corresponda a los parámetros del bloque. Si el layout no se puede expresar, el import falla y esa superficie usa la copia (§6), con motivo en la telemetría. Nunca se adivina un layout.
- **Compresión:** sin compresión de color en superficies compartidas hasta demostrar que el lector la entiende.

## 5. Sincronización

- **Productor:** el valor de compleción es el del timeline del command buffer que escribe la superficie.
- **Cómo lo ve el kernel:** el surface fence actual lee el valor en la página de semáforo del canal del productor **[DF]**. Con el driver NVIDIA, nvg-core no controla el canal. Dos opciones a decidir en CPU antes de la GPU:
  - **(a) página de compleción propia:** nvg-core registra una página de 4 KiB (memoria propia, R6) y al final del último command buffer que escribe la superficie graba la escritura del valor de 64 bits en ella. El kernel la lee como hoy lee la de NVK. Simple; requiere que el kernel reciba una interrupción para despertar al lector (semáforo con *release* que genera evento, o espera acotada) **[H]**.
  - **(b) timeline exportado:** exportar el `VkSemaphore` timeline (`VK_KHR_external_semaphore_fd` **[P]**) y que el kernel lea su objeto RM. Más limpio, pero depende de un formato interno del driver.
  - Recomendación: (a) primero, porque no depende de internos de NVIDIA.
- **Coherencia:** release/acquire con `VK_QUEUE_FAMILY_EXTERNAL` en cada frontera de proceso. Lectura por CPU de una IOSurface (capturas) la resuelve el kernel como hoy (*page-off* de NVAccel **[DF]**).

## 6. Rutas de presentación

| ruta | uso | condición |
|---|---|---|
| **P1 directo** | dibujar en la IOSurface importada | por defecto cuando el import y el layout son válidos |
| **P2 copia en GPU VRAM→VRAM** | imagen privada + copia a la IOSurface importada | formatos o layouts que P1 no acepta |
| **P0 copia a memoria del host** | la actual | solo como último recurso y siempre contada en la telemetría |

Ninguna ruta cambia en silencio: el informe de backend dice cuántos frames fueron por cada una.

## 7. Ritmo y frames en vuelo

- nvg-core no limita los frames en vuelo; los limitan `maximumDrawableCount` (2 o 3) y la app.
- Para el grupo C, NVGMetal expone en la telemetría por frame: `t_commit`, `t_gpu_done` (timeline), `t_ready` (hold del kernel), `t_presented` (`presentedTime` del drawable) y el estado final.
- **Definiciones que NVGMetal y MetalTest comparten:** *completado* = la GPU terminó el frame; *presentado* = el drawable tiene `presentedTime > 0`; *descartado* = completado y nunca presentado. Hoy B descarta 964 de 1959 y C 180 de 980 **[DF]**.
- Matriz de prueba: 1, 2, 3 y 4 frames en vuelo × vsync on/off × P1/P2/P0.

## 8. Criterios de aceptación

1. P1 en ventana a 1080p con coste de presentación de GPU ≤ el de B (+0,25 ms) **[objetivo]**.
2. Sin vsync, el intervalo de frame deja de estar clavado al refresco cuando la GPU va por debajo de él (si sigue clavado, el grupo C debe explicar por qué antes de seguir).
3. Cero frames leídos a medias: referencia de imagen del grupo D en ventana.
4. Ningún cambio en WindowServer: PID estable y contadores NVRM sin incrementos antes y después de cada ventana.
