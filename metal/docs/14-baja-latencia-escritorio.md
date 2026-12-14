# 14. Baja latencia del escritorio (NVGLatency)

**Estado:** telemetría integrada en NVGMetal; el controlador de pacing aún no está conectado y Frame Warp no está implementado.  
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

La rama `chatgpt/reflex2-desktop` conecta telemetría (no control de pacing) a la ruta real de command buffers:

- `NVGMTLCommandBuffer.beginEncoder:` captura el inicio de grabación en el reloj host compartido (`nvg_host_ns`, mach absolute time convertido a ns en macOS).
- `presentDrawable`, `presentDrawable:atTime:` y `presentDrawable:afterMinimumDuration:` asocian el drawable con su deadline absoluto cuando existe.
- `nvg_sync_kernel_times` entrega los timestamps host de submission; `nvg_sync_gpu_times` convierte los ticks GPU mediante la calibración ya existente. Cuando el drawable soporta `addPresentedHandler:`, un contexto pequeño conserva el command buffer y toma `presentedTime` al presentarse realmente; si no, se usa la lectura disponible al completar el command buffer.
- Solo se contabilizan command buffers asociados a un drawable; los buffers auxiliares sin presentación no se cuentan como frames. Las muestras se agregan por `MTLCommandQueue` bajo `os_unfair_lock`; se emite un resumen cada 120 drawables registrados. No se añade un hilo ni una cola de submission.
- El motor sigue desactivado para pacing: `nvg_latency_plan_frame` no tiene callers en el camino de presentación y sus recomendaciones no afectan a la ejecución. La telemetría no duerme, no retiene el submit thread y no altera la política de presentación.

### Profundidad de cola de WindowServer

No se aplica un límite especial de tres command buffers a WindowServer. El antiguo experimento `NVG_LOW_LATENCY=desktop|1` se ha retirado: reducir `maxCommandBufferCount` no equivale a pacing y puede bloquear la creación de command buffers si el compositor necesita trabajo posterior para liberar dependencias o completar callbacks. Se conserva el límite explícito solicitado por Metal y el valor predeterminado existente (64).

No se reintroducirá un límite global o específico del compositor hasta contar con un modelo de dependencias, una estrategia de backpressure no bloqueante y pruebas de estrés que cubran callbacks, superficies diferidas, múltiples colas y recuperación tras errores.

Los tiempos GPU no calibrados se omiten, no se estiman. Si `presentedTime` no está disponible o aún es cero en el callback de presentación (o en el fallback de finalización), la muestra conserva CPU/GPU pero no inventa un tiempo de scanout. Las muestras agregadas por MTLCommandQueue son útiles para el queue del compositor, pero no constituyen por sí solas input-to-photon.

## Integración por etapas

### A. NVGMetal / escritorio

- Asociar mediciones por drawable/swapchain, no una política global que mezcle aplicaciones.
- Recoger el tiempo CPU entre inicio de trabajo y commit, GPU start/end desde los query pools, scheduled handler y `presentedTime` real cuando CoreAnimation lo proporcione.
- Cruzar el tiempo de presentación con los flips/vblank de NVGFramebuffer; no asumir que `scheduled` equivale a `displayed`.
- Introducir pacing solo en un punto anterior al muestreo de entrada que conozca un deadline real y pueda esperar sin bloquear el hilo de submission, callbacks ni dependencias de otras colas.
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

## Contrato de integración Vulkan: no duplicar la implementación propietaria

La fachada `native/inproc/nvg_icd.c` delega `vk_icdGetInstanceProcAddr` al GIPA del ICD NVIDIA cargado en el cierre vendor. Por ello, las cinco funciones de `VK_NV_low_latency2` deben llegar al driver propietario sin un segundo scheduler NVG ni un shim que invente resultados. La responsabilidad de NVG es comprobar que la extensión se anuncia, que `vkCreateDevice` acepta la habilitación y que `vkGetDeviceProcAddr` devuelve direcciones pertenecientes al cierre NVIDIA.

La sonda `native/inproc/test_inproc_icd.c` ahora registra la revisión anunciada y, cuando se solicita `NVG_TEST_EXTS=VK_NV_low_latency2`, exige revisión 3 o superior. El runner `native/inproc/test_low_latency2.sh` automatiza esta comprobación sin compilar: recibe la ruta del ejecutable de smoke y, opcionalmente, la del ICD. Revisión 3 es necesaria si se quiere atribuir explícitamente submissions a un `presentID` mediante `VkLatencySubmissionPresentIdNV`. Además de resolver las cinco entradas, la sonda verifica su procedencia con `nvg_backend_owner_v1`; una dirección ausente o fuera del cierre vendor falla la prueba. Esto sigue siendo una prueba de despacho/ABI, no una prueba de comportamiento real en un swapchain.



En el Mac de validación, después de que Claude compile los binarios, ejecutar desde la raíz del repositorio:

```sh
sh native/inproc/test_low_latency2.sh /ruta/al/test_inproc_icd /ruta/a/libnvg_vulkan.dylib
```

El runner exige revisión 3+, creación del dispositivo y cinco entry points resueltos dentro del cierre vendor. Su salida positiva no sustituye la prueba de swapchain descrita abajo.

### Orden correcto de la ruta de aplicación

1. Al crear el swapchain, encadenar `VkSwapchainLatencyCreateInfoNV` y respetar las capacidades/valores máximos que anuncie `VkLatencySurfaceCapabilitiesNV`. No asumir que el driver acepta un número arbitrario de frames de latencia.
2. Activar o desactivar el modo con `vkSetLatencySleepModeNV` por swapchain. No activar globalmente ni asumir que una solicitud fue aceptada sin revisar el resultado.
3. Antes de muestrear entrada y antes del trabajo CPU del frame, llamar `vkLatencySleepNV`; la función devuelve inmediatamente y la aplicación espera el semáforo que entrega en `VkLatencySleepInfoNV::signalSemaphore`. No sustituirlo por `usleep`, un sleep dentro de `vkQueueSubmit` ni un bloqueo del hilo de presentación.
4. Marcar input, simulación, inicio/fin de render-submit y presentación con `vkSetLatencyMarkerNV`, usando un `presentID` coherente por frame.
5. Consultar `vkGetLatencyTimingsNV` con el patrón de consulta de capacidad y lectura del array; validar los timestamps devueltos antes de calcular latencias. No mezclar los tiempos del driver con el reloj host de NVGMetal sin calibración.
6. Para trabajos fuera de banda, usar `vkQueueNotifyOutOfBandNV` con el tipo de cola correcto; no etiquetar trabajo ordinario como out-of-band.

`vkLatencySleepNV` no bloquea por sí misma: la sincronización del host ocurre al esperar el semáforo indicado. Esto es esencial para no diseñar una falsa implementación que duerma en el hilo de envío del driver. La revisión 3 añade atribución explícita de submissions a un `presentID`; si el dispositivo anuncia una revisión inferior, no se debe usar ese mecanismo.

### Límite actual de esta rama

NVG ya reenvía los entry points al ICD NVIDIA. No se ha escrito un sustituto del algoritmo privado de Reflex ni se debe hacerlo sin especificación. El paso pendiente es una prueba de integración con swapchain real que active el modo, espere el semáforo, marque frames y consulte reportes; requiere el dispositivo y la sesión macOS de pruebas. La rama prepara una sonda más estricta para que esa prueba no confunda «símbolo resuelto» con «función operativa».
