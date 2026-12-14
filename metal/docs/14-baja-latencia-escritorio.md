# 14. Baja latencia del escritorio (NVGLatency)

**Estado:** núcleo de medición integrado en NVGMetal; pacing y Frame Warp aún no implementados.  
**Objetivo:** reducir la cola CPU→GPU→display en NVGMetal y, después, ofrecer la misma política a Vulkan.

## Lo que ya existe y debemos reutilizar

- `nvg_queue.c`: un hilo de envío por cola física, batching de `vkQueueSubmit2`, dependencias entre colas Metal, timelines y un hilo de finalización.
- `nvg_cb_gpu_ticks`: timestamps GPU de inicio/fin mediante query pools, si la familia anuncia `timestampValidBits`.
- `nvg_cb_kernel_ns`: tiempos host alrededor de las llamadas de submission.
- `NVGMTLCommandBuffer`: commit, scheduled/completed handlers y cola de finalización.
- `NVGMTLCommandBuffer (Present)`: `presentDrawable`, `presentAtTime`, `presentAfterMinimumDuration`.
- `NVGFramebuffer`: vblank y finalización de flips.

No se debe crear otro hilo de submission ni otra cola GPU. La política nueva debe consumir las mediciones existentes.

## Contrato de NVGLatency

`nvg_latency.{h,c}` es una política C11 independiente de Vulkan y Objective-C:

1. Recibe timestamps CPU, GPU y de presentación medidos por el caller.
2. Mantiene medias móviles exponenciales de duración CPU y GPU.
3. Acepta un deadline absoluto de presentación procedente de una fuente real.
4. Calcula cuándo debería empezar el trabajo para llegar a ese deadline.
5. Aplica un intervalo mínimo entre presentaciones, si el caller lo solicita.
6. Nunca duerme, envía trabajo ni inventa VBlank por sí mismo.

El caller decide si puede dormir antes de muestrear entrada. Un deadline calculado solo a partir de FPS no es evidencia de VBlank.

## Integración implementada en NVGMetal (telemetría, no pacing todavía)

La rama `chatgpt/reflex2-desktop` conecta el núcleo de medición a la ruta real de command buffers:

- `NVGMTLCommandBuffer.beginEncoder:` captura el inicio de grabación en el reloj host compartido (`nvg_host_ns`, mach absolute time convertido a ns en macOS).
- `presentDrawable`, `presentDrawable:atTime:` y `presentDrawable:afterMinimumDuration:` asocian el drawable con su deadline absoluto cuando existe.
- `nvg_sync_kernel_times` entrega los timestamps host de submission; `nvg_sync_gpu_times` convierte los ticks GPU mediante la calibración ya existente. Cuando el drawable soporta `addPresentedHandler:`, un contexto pequeño conserva el command buffer y toma `presentedTime` al presentarse realmente; si no, se usa la lectura disponible al completar el command buffer.
- Las muestras se agregan por `MTLCommandQueue` bajo `os_unfair_lock`; solo se emite un resumen de telemetría cada 120 command buffers completados. No se añade un hilo ni una cola de submission.
- El motor sigue desactivado para pacing. La telemetría no duerme, no retiene el submit thread y no altera la política de presentación.

### Límite opt-in de frames en vuelo para WindowServer

`NVG_LOW_LATENCY=desktop` (o `1`) activa un límite de **3 command buffers vivos** únicamente en las colas creadas por `newCommandQueue` dentro de WindowServer. El método explícito `newCommandQueueWithMaxCommandBufferCount:` conserva el límite solicitado por la aplicación. Sin la variable, el comportamiento por defecto sigue siendo 64.

El límite reutiliza el back-pressure ya implementado en `nvg_cb_create`: cuando hay tres command buffers vivos, la creación del siguiente espera a que uno se retire. No añade sleeps propios ni cambia el orden Metal. Es una primera política de frames-in-flight, no una garantía de menor latencia: debe medirse en WindowServer y puede reducir throughput si el compositor necesita más trabajo concurrente. Permanece desactivada por defecto.

Los tiempos GPU no calibrados se omiten, no se estiman. Si `presentedTime` no está disponible o aún es cero en el callback de presentación (o en el fallback de finalización), la muestra conserva CPU/GPU pero no inventa un tiempo de scanout. Las muestras agregadas por MTLCommandQueue son útiles para el queue del compositor, pero no constituyen por sí solas input-to-photon.

## Integración por etapas

### A. NVGMetal / escritorio

- Asociar mediciones por drawable/swapchain, no una política global que mezcle aplicaciones.
- Recoger el tiempo CPU entre inicio de trabajo y commit, GPU start/end desde los query pools, scheduled handler y `presentedTime` real cuando CoreAnimation lo proporcione.
- Cruzar el tiempo de presentación con los flips/vblank de NVGFramebuffer; no asumir que `scheduled` equivale a `displayed`.
- Introducir pacing solo en un camino que conozca el siguiente deadline y pueda demostrar que no bloquea dependencias ni callbacks.
- Mantener OFF por defecto hasta pruebas físicas y comparación de latencia P50/P95/P99, FPS y frames perdidos.

### B. Vulkan

La extensión pública `VK_NV_low_latency2` define un contrato de aplicación: `vkSetLatencySleepModeNV`, `vkLatencySleepNV`, `vkSetLatencyMarkerNV`, `vkGetLatencyTimingsNV` y `vkQueueNotifyOutOfBandNV`.

**Hallazgo confirmado en los artefactos existentes:** `metal/caps/caps-620.70.06-decoded.json` registra `VK_NV_low_latency2: 3` para la RTX 5050 y el log `s145/smoke1.log` incluye la extensión en la enumeración del ICD. `native/inproc/nvg_icd.c` reenvía `vk_icdGetInstanceProcAddr` directamente al GIPA propietario; por tanto, no debemos crear un shim ni reimplementar las cinco funciones. Falta validar en K1 que `vkCreateDevice` acepte la extensión y que `vkGetDeviceProcAddr` resuelva las cinco entradas en un dispositivo real.

La sonda `native/inproc/test_inproc_icd.c` admite ahora `NVG_TEST_EXTS=VK_NV_low_latency2` y comprueba esas cinco direcciones de función. En el Mac de pruebas, ejecutar el smoke con esa variable y conservar la salida completa. Esto verifica el forwarding y la creación del dispositivo, pero todavía no prueba una aplicación Reflex ni la latencia de presentación.

### C. Entrada y escritorio global

El driver no conoce automáticamente el instante en que una aplicación muestrea ratón/teclado. Para una medición input-to-photon hacen falta timestamps de entrada y correlación con el frame presentado. No atribuir esa capacidad a NVGLatency hasta que exista una fuente legítima de eventos y una correlación verificable.

## Frame Warp

Frame Warp es una fase separada. Requiere datos recientes de cámara/movimiento y, para reproyección robusta, profundidad y parámetros de proyección. No se puede aplicar genéricamente a cualquier ventana macOS ni a una superficie 2D sin esos datos. No forma parte del primer cambio.

## Pruebas

- `test_latency.c`: política pura, timestamps no monótonos, EWMA, deadline, intervalo mínimo y modo desactivado.
- `test_queue.c`: regresión del scheduler y sincronización existente.
- Prueba física futura: presentar una carga constante a 60/120/144 Hz y comparar OFF/ON, GPU queue depth, CPU/GPU timing, vblank, frames perdidos y latencia externa de entrada a fotón.

**Regla:** host tests validan la aritmética y el contrato; no prueban reducción real de latencia en el escritorio ni Reflex/Frame Warp completo.
