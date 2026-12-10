# NVGMetal, paquete «sincronización»

Eventos, eventos compartidos, fences, tiempos de GPU y de kernel, `sampleTimestamps` y el conjunto de contadores
`timestamp`. El trabajo está en C (`nvg_sync.{h,c}` y la parte de eventos/tiempos de `nvg_queue.{h,c}`); el frontal
(`metal/frontal/NVGMTLSync.m`) solo traduce los objetos y llamadas de Metal. Nada se simula: lo que no se puede cumplir
devuelve `nil` con el motivo en el log, o deja el command buffer en `MTLCommandBufferStatusError` con el motivo.

## Qué ofrece

| Metal | Cómo |
|---|---|
| `MTLEvent` | Un semáforo timeline de Vulkan por evento (`nvg_event`), solo GPU. |
| `MTLSharedEvent` | El de Apple: `newSharedEvent`, `newSharedEventWithHandle:` y `newSharedEventWithMachPort:` son los de Metal.framework (`_MTLSharedEvent`, subclase de `IOSurfaceSharedEvent`: objeto del kernel de IOSurfaceRoot, no de la GPU). Handles, puertos Mach, `signaledValue`, `waitUntilSignaledValue`, listeners y el paso entre procesos funcionan como en cualquier Mac. Señal y espera en GPU: puente por el host (ver abajo). |
| `encodeWaitForEvent` / `encodeSignalEvent` | En cualquier punto del command buffer. Una espera tras comandos (o tras una señal) abre una «parte» nueva: cada parte es un `VkSubmitInfo2` del mismo `vkQueueSubmit2`. Lo anterior a la espera corre aunque la espera no se cumpla. |
| Espera antes de señal (otra cola, el host, otro proceso) | Una parte solo se envía si su espera ya está entregada (señal enviada a la cola o hecha por el host) o cumplida. Si no, esa parte y lo que viene detrás en su cola lógica quedan retenidos; las demás colas siguen. Nunca se bloquea el `VkQueue` ni hay deadlock de «esperar antes de señalar». |
| Valor creciente de Metal | Una señal (GPU o host) no mayor que el valor actual no cambia nada (documentación de Apple). Vulkan exige señales crecientes: las de GPU no crecientes se omiten y una señal de host con señales GPU pendientes va por la cola. |
| `encodeSignalEvent` / `encodeWaitForEvent` sobre un evento compartido (de Apple, de este u otro dispositivo o proceso) | Puente por el host, sin suponer nada. Señal: un timeline propio que el command buffer señala en ese punto; cuando el vigía de la cola ve que llegó, llama a `setSignaledValue:`. Espera: un timeline propio que el command buffer espera (retenido sin parar otras colas); lo señala el listener del evento al alcanzar el valor (si ya lo tiene, no se espera). Coste: la latencia del vigía y del listener, no una espera en la GPU. |
| `commitAndWaitUntilSubmitted` (SPI que usa SkyLight) | `commit` y vuelve cuando el hilo de envío tiene el command buffer (su sitio en la cola queda fijo); uno retenido por una espera cuenta como enviado, como cuando lo retiene el kernel de Apple. |
| `signaledValue` (get/set), `waitUntilSignaledValue:timeoutMS:` del núcleo (`nvg_event`) | `vkGetSemaphoreCounterValue`, `vkSignalSemaphore` (o por la cola, ver arriba) y `vkWaitSemaphores`. |
| `notifyListener:atValue:block:` | Un hilo vigía por cola física con `vkWaitSemaphores` ANY sobre los valores pedidos más un semáforo propio para despertarlo; sin sondeo. El bloque va a la `dispatchQueue` del listener. Con el dispositivo perdido o destruido no se llama (como Metal). |
| Timeline importado de otro proceso | `nvg_event_import_fd`: las esperas sobre él se resuelven por contador con el mismo vigía. |
| `MTLFence` (`updateFence` / `waitForFence`) | Barrera de memoria en la espera, desde las etapas que actualizaron la fence (todas si no se vio actualización) hasta las del encoder que espera. Correcto porque todas las colas lógicas van en orden por una sola `VkQueue`. Vale también con recursos untracked y heaps. Render: `nvg_fence_barrier` + `nvg_render_stages` (paquete de render). |
| `kernelStartTime` / `kernelEndTime` | Reloj de host alrededor del `vkQueueSubmit2` del command buffer y en su completado. |
| `GPUStartTime` / `GPUEndTime` | Par de queries de timestamp por command buffer (`TOP_OF_PIPE` al principio, `ALL_COMMANDS` al final), leído al completar y pasado al reloj de host con timestamps calibrados. 0 si no hay medida (no se inventa). |
| `sampleTimestamps:gpuTimestamp:` | `vkGetCalibratedTimestampsKHR/EXT`: CPU en ns del reloj de host, GPU en ticks del dispositivo. 0 y un log si el dispositivo no tiene calibración. |
| `counterSets`, `newCounterSampleBufferWithDescriptor:` | Solo el conjunto `timestamp` (ticks del dispositivo), si la familia de cola tiene `timestampValidBits`. |
| `sampleCountersInBuffer:` (cómputo y blit) | Reset + escritura de la ranura; con barrera espera a que termine lo anterior. |
| `resolveCounters:` (blit, GPU) | Relleno con `MTLCounterErrorValue` (~0). Las muestras de este command buffer se copian con `WAIT` (no puede colgarse: su escritura va antes); las de otros, sin `WAIT` (las disponibles). |
| `resolveCounterRange:` (CPU) | `vkGetQueryPoolResults` con disponibilidad; las ranuras nunca escritas no se consultan y dan `MTLCounterErrorValue`. |
| `errorOptions`, `logs` | Las opciones del descriptor se guardan y se devuelven. `logs` siempre vacío: NVGMetal no ofrece registro desde shaders. |
| Presentación | `nvg_pq_export_timeline` (fd del timeline físico) y `nvg_cb_physical_value` para `NVGA_HOLD_ARM_FD`, sin cambios. |

Reloj de host: en macOS `CLOCK_UPTIME_RAW` (= `mach_absolute_time` en ns, el de `CACurrentMediaTime`); en Linux
`CLOCK_MONOTONIC`. Calibración: si el dominio de host del driver es ese mismo reloj se empareja exacto; si no, se usa el
punto medio de dos lecturas y la desviación crece en consecuencia. Se recalibra cada segundo.

## Qué rechaza (visiblemente)

- Un `MTLEvent` (no compartido) de otro dispositivo: no tiene lado CPU por el que hacer el puente, así que el command
  buffer acaba en error con el motivo.
- Muestreo de contadores en límites de draw y de stage: `supportsCounterSampling` dice NO hasta que el paquete de render
  los conecte (`nvg_cmd_reset_counter` antes de la pasada + `nvg_cmd_write_counter` dentro).
- Información por encoder de `MTLCommandBufferErrorOptionEncoderExecutionStatus`: no se ofrece (la opción se guarda
  pero el `userInfo` del error no lleva estados por encoder).
- `resolveCounterRange:` de un sample buffer `Private` (como Metal: solo en GPU).
- Una fence o un sample buffer de otro dispositivo o clase: el command buffer acaba en error con el motivo.

## Pruebas

- `metal/core/test_pkg_sync.sh` (lo ejecuta `test_core.sh` y la CI): lavapipe con ASan/UBSan y la capa de validación
  de Khronos con validación de sincronización. Esperas y señales entre colas, a mitad de command buffer, del host;
  retención sin parar otras colas; valor creciente; notificaciones; fences; tiempos monótonos y dentro de
  commit..completado; calibración; contadores en GPU y CPU; dos dispositivos. Export/import entre dispositivos solo se
  comprueba como rechazo: lavapipe no tiene `external_semaphore_fd`.
- `metal/core/test_queue.c` (sección 8): partes, retenciones, vigía y timestamps sobre un doble de Vulkan, con ASan y
  TSan.
- GPU: `metal/frontal/tools/nvgmetal_sync.m` (`nvgmetal_sync NVGMetal.bundle [SERVICIO]`), solo Metal público y blits;
  última línea `NVGMETAL_SYNC PASS n/n`.

## Validado en GPU

13.º K1 (RTX 5050, ICD propietario), `nvgmetal_sync` en 3040f60: **NVGMETAL_SYNC PASS 37/37**, sin Xid.
- Eventos: espera antes de la señal en otra cola (retenida y liberada), espera a mitad liberada por el host,
  `waitUntilSignaledValue` (con timeout y alcanzado), `notifyListener` y valor creciente.
- Fences entre encoders blit.
- `kernelStart/EndTime` (10-20 us) y `GPUStart/EndTime` (fill de 64 MiB en ~190-210 us), dentro de commit..completado y
  monótonos en una cola; `sampleTimestamps` con ratio 1.0000-1.0001.
- Contadores `timestamp`: resolve en GPU en el mismo command buffer (con `WAIT`: sin él, y aun con barrera, la RTX 5050
  da las queries por no disponibles) y en uno posterior (sin `WAIT`), y resolve en CPU: los tres coinciden; las
  ranuras no muestreadas quedan en `MTLCounterErrorValue`.

## Sincronización con WindowServer (D6)

Censo del 05-dic (25G342, solo CPU; archivo local del laboratorio anterior, cuya ruta ya no está disponible):
- La sincronización de GPU entre una app y el compositor va por eventos compartidos del kernel de IOSurface atados a
  cada superficie. CoreAnimation los añade con `CAMetalDrawable signalOnCommandQueue:` → `CASurfaceAppendSharedEvent`
  → `IOSurfaceAppendTransaction`. SkyLight (`MetalContext::discover_shared_event`) los encuentra con
  `IOSurfaceQueryTransactionList` → `newSharedEventWithMachPort:`, codifica `encodeWaitForEvent:value:` antes de leer la
  superficie y `encodeSignalEvent:value:` al terminar. `MetalContext::Flush` usa además `setSignaledValue:`,
  `commitAndWaitUntilSubmitted`, `waitUntilScheduled` y `addCompletedHandler:`.
- `CAFence` / fence ports son otra cosa: sincronizan transacciones de CoreAnimation en CPU (puertos Mach, MIG), sin GPU.
- `MTLIOAccelDevice` solo implementa `newEvent`, `newEventWithOptions:`, `newFence` y `releaseFenceIndex:`; los
  `newSharedEvent*` son de `_MTLDevice` y no tocan el acelerador. En el kernel de Apple, la señal y la espera de GPU
  van como opcodes del command buffer del kernel (señal 4, espera 5, con timeout 11).
- NVGMetal: eventos compartidos de Apple + puente por el host (arriba) + `commitAndWaitUntilSubmitted`. Las IOSurface
  siguen protegidas además por los holds de NVGA (paquete de presentación): un lector no ve un cuadro a medias aunque
  la app no use eventos.

## Falta validar en GPU

- El puente de eventos compartidos y `commitAndWaitUntilSubmitted` (sonda `nvgmetal_sync`, sección apple) y luego con
  WindowServer en F4.
- Qué dominio de host da el ICD en macOS para la calibración y si coincide con `mach_absolute_time` (si no, la
  desviación de `GPUStartTime` será la de la ventana de lectura).
- Que el ICD exporte el timeline con `OPAQUE_FD` en el runtime invitado y qué objeto RM es (también lo necesita
  presentación para `NVGA_HOLD_ARM_FD`).
- El comportamiento de las retenciones con trabajo real (latencia de liberación desde el host y desde otra cola).
- `timestampPeriod` y `timestampValidBits` reales de la familia de cola.
