# 14. Baja latencia del escritorio (NVGLatency)

**Estado:** núcleo de medición/política inicial; todavía no integrado en la ruta de presentación.  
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

## Integración por etapas

### A. NVGMetal / escritorio

- Asociar mediciones por drawable/swapchain, no una política global que mezcle aplicaciones.
- Recoger el tiempo CPU entre inicio de trabajo y commit, GPU start/end desde los query pools, scheduled handler y `presentedTime` real cuando CoreAnimation lo proporcione.
- Cruzar el tiempo de presentación con los flips/vblank de NVGFramebuffer; no asumir que `scheduled` equivale a `displayed`.
- Introducir pacing solo en un camino que conozca el siguiente deadline y pueda demostrar que no bloquea dependencias ni callbacks.
- Mantener OFF por defecto hasta pruebas físicas y comparación de latencia P50/P95/P99, FPS y frames perdidos.

### B. Vulkan

La extensión pública `VK_NV_low_latency2` define un contrato de aplicación: `vkSetLatencySleepModeNV`, `vkLatencySleepNV`, `vkSetLatencyMarkerNV`, `vkGetLatencyTimingsNV` y `vkQueueNotifyOutOfBandNV`. El driver debe comprobar primero si el ICD 620.70.06 ya anuncia la extensión. No publicar una extensión parcial ni interceptar símbolos de forma que contradiga el comportamiento del ICD.

### C. Entrada y escritorio global

El driver no conoce automáticamente el instante en que una aplicación muestrea ratón/teclado. Para una medición input-to-photon hacen falta timestamps de entrada y correlación con el frame presentado. No atribuir esa capacidad a NVGLatency hasta que exista una fuente legítima de eventos y una correlación verificable.

## Frame Warp

Frame Warp es una fase separada. Requiere datos recientes de cámara/movimiento y, para reproyección robusta, profundidad y parámetros de proyección. No se puede aplicar genéricamente a cualquier ventana macOS ni a una superficie 2D sin esos datos. No forma parte del primer cambio.

## Pruebas

- `test_latency.c`: política pura, timestamps no monótonos, EWMA, deadline, intervalo mínimo y modo desactivado.
- `test_queue.c`: regresión del scheduler y sincronización existente.
- Prueba física futura: presentar una carga constante a 60/120/144 Hz y comparar OFF/ON, GPU queue depth, CPU/GPU timing, vblank, frames perdidos y latencia externa de entrada a fotón.

**Regla:** host tests validan la aritmética y el contrato; no prueban reducción real de latencia en el escritorio ni Reflex/Frame Warp completo.
