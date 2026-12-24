# 07. Inicialización, recuperación y telemetría

> **Histórico** (archivado el 24-dic-2026, antes en `metal/docs/07-inicializacion-recuperacion-telemetria.md`). Refleja el diseño o las mediciones de su fecha; no describe el driver actual. Estado vigente: [README](../../../README.md) y [PENDIENTES](../../../docs/PENDIENTES.md).

**Parte de:** [docs/historico/diseno/00-INDICE.md](00-INDICE.md) · **Estado:** diseño · **Fecha:** 2026-12-03

## 1. Inicialización

### 1.1 En cada proceso

| paso | quién | qué | si falla |
|---|---|---|---|
| I1 | Metal.framework | carga el plugin que nombra el IOAccelerator y llama a `initWithAcceleratorPort:` | Metal no ofrece la GPU |
| I2 | frontal NVGMetal | lee la política de selección (§1.3) y la **instantánea de capacidades** de disco | sin instantánea: pasa a I3 enseguida |
| I3 | NGI `nvg_runtime_open` | verifica el manifiesto (hashes de los cinco módulos ELF), carga el cierre, abre RMT, comprueba que RM de usuario y de kernel son la misma versión (620.70.06) | el dispositivo no se crea; motivo en el informe de backend; nunca otro driver |
| I4 | nvg-core | crea `VkInstance`/`VkDevice` con la lista requerida de extensiones, colas por familia, heap bindless, asignador y hilos de envío y completado | ídem |
| I5 | nvg-core, en segundo plano | abre la caché persistente de pipelines y carga el compilador AIR→NVVM cuando llega el primer shader | el pipeline falla visible |

**Instantánea de capacidades:** muchos procesos enumeran GPUs (`MTLCopyAllDevices`) sin dibujar nunca. Cargar el cierre ELF en todos ellos cuesta memoria y tiempo. La instantánea es un archivo por `(hash del manifiesto, capacidades RMT, PCI id)` con lo que el frontal responde en la enumeración (nombre, límites, `supports*`). I3-I4 se hacen solo al crear el primer recurso o cola. Si la clave no coincide, se ignora la instantánea. Es una caché de datos medidos, no una simulación: se genera siempre desde un I3-I4 real.

### 1.2 En el arranque del sistema

Hasta la fase K de [08](08-migracion.md), el arranque del kernel es el de la referencia (NVRM carga el GSP, NVKMS, NVRMFB, NVAccel) y no cambia. NVGMetal no participa en el arranque del sistema.

### 1.3 Selección del plugin

Metal carga **un** plugin por IOAccelerator (`MetalPluginName`). Fases de selección:

| fase | mecanismo | alcance |
|---|---|---|
| desarrollo | MetalTest `--nvmtl-plugin RUTA` carga NVGMetal en ese proceso **[DF: el mecanismo ya existe para el plugin de la referencia]** | un proceso |
| opt-in por app | el plugin de la referencia actúa como **selector**: si el proceso está en la lista de NVGMetal (`/Library/Application Support/NVG/apps.plist`), carga NVGMetal y le cede la creación del dispositivo antes de tocar Vulkan | apps elegidas |
| por defecto | el IOAccelerator nombra NVGMetal; el selector se invierte (lista de apps que vuelven a la referencia) | sistema, salvo WindowServer |
| WindowServer | última fase, con sus propios requisitos (informe §11) | — |

En todas las fases la elección se hace **antes** de crear el dispositivo. No hay cambio de backend con un dispositivo vivo.

## 2. Recuperación

### 2.1 Niveles

| nivel | evento | responsable | comportamiento |
|---|---|---|---|
| L0 | fallo de compilación o de creación de pipeline | nvg-core | error Metal a la app (`NSError`), contador; sin reintento con otra ruta |
| L1 | fallo de GPU en un canal del proceso (Xid 13, 31, 43…) que el driver NVIDIA reporta como `VK_ERROR_DEVICE_LOST` (lo observado en n4 tras un Xid 13 **[DF]**) | nvg-core | ver §2.2 |
| L1t | trabajo que no progresa (sin Xid) | nvg-core | tiempo límite por command buffer (60 s en apps, como la referencia; configurable) → mismo tratamiento que L1 |
| L2 | fallo de GPU completo (Xid 79, 119/120, GSP, errores de memoria) | kernel | el proceso ve `health = LOST` por R8; L1 para el dispositivo; la recuperación de la GPU y de WindowServer es del kernel (hoy de la referencia) |
| L3 | el proceso muere | kernel | RMT libera todo lo de la conexión ([04](04-contrato-xnu-nvg-kernel.md) §2.3) |

### 2.2 Dispositivo perdido (L1) por etapas

- **Etapa 1 (contenida, primera en implementarse):** los command buffers en vuelo terminan con `MTLCommandBufferStatusError` y el código Metal correspondiente; todos los siguientes fallan al momento, sin colgarse; las esperas de CPU vuelven; el informe registra Xid, canal y command buffer. La app puede crear otro dispositivo si Metal se lo permite. Criterio: nunca un cuelgue, nunca un `completed` falso, WindowServer intacto.
- **Etapa 2 (reconstrucción, investigación):** recrear el `VkDevice` detrás del mismo `MTLDevice`. Se puede restaurar lo que nvg-core conoce (pipelines desde la caché, samplers, buffers `Shared` cuyo contenido está en memoria del host) y no lo que solo estaba en VRAM (`Private`). Metal no tiene un concepto de "recurso perdido", así que esta etapa solo se activa si hay una forma demostrable de no entregar contenido basura a la app. Sin esa prueba, no se hace.

### 2.3 Lo que NVGMetal no hace

No reconstruye canales por dentro del driver NVIDIA (eso era `channel-recover` de NVK, sobre su propio canal). No reintenta un submit en otro backend. No oculta un Xid.

### 2.4 Mecanismos de vuelta atrás

| situación | vuelta atrás |
|---|---|
| una app falla con NVGMetal | quitarla de la lista (fase opt-in) o añadirla a la lista de exclusión (fase por defecto) |
| NVGMetal falla en general | variable de sistema / plist que hace que el selector no cargue NVGMetal en ningún proceso |
| el sistema no arranca bien | boot-arg de la referencia (`-nvoff`) y el plugin de la referencia instalado, que no se retira en ninguna fase hasta que Isaac lo decida |

## 3. Telemetría

### 3.1 Esquema único (`nvg_backend_report_v2`)

JSON con cuatro bloques. Un valor que no se pudo medir es `null` con motivo, nunca `0` (MetalTest registra hoy la temperatura siempre a 0 **[DF]**).

| bloque | contenido | fuente |
|---|---|---|
| `identity` | manifiesto, hashes ELF, RM/GSP, PCI id, adaptador RMT, versión NGI y Binding ABI, ruta de shaders por fase (S0-S3), plugin y versión | NGI |
| `process` | command buffers, encoders, draws, dispatches, submits por cola física, barreras **de corrección** y **de diagnóstico** por separado, pipelines creados/fallidos, tiempos de compilación y aciertos de caché, memoria por tipo, imports de IOSurface por ruta (P1/P2/P0), frames completados/presentados/descartados, dispositivo perdido | nvg-core |
| `runtime` | tiempo de carga del cierre, escapes RM por número, objetos RM vivos (censo de vfd), mapeos, páginas bloqueadas | xnu-nvg |
| `gpu` | contador de Xid y **lista de eventos con código y canal**, estado de energía, relojes gráfico/memoria, potencia, temperatura, VRAM usada/total, utilización | RMT R8/R11 (controles de RM) |

### 3.2 Entrega

- **A demanda:** `nvg_backend_report_v2()` exportada por el frontal, que MetalTest lee al final de cada run (sustituye a `nvmtl_backend_report_v1`).
- **Muestreo:** un hilo opcional a 10 Hz (`NVG_TELEMETRY=1`) para relojes, potencia, temperatura y VRAM durante una escena; desactivado por defecto.
- **Instruments:** `os_signpost` en commit, envío, compleción y presentación, para ver los tiempos por frame sin herramientas propias.
- **Global:** los contadores que el kernel ya da por `sysctl` (`debug.nvrm_xid_*`, `debug.nvrm_chan_*` **[DF]**) se incluyen en el bloque `gpu` como lectura, no como fuente única.

### 3.3 Regla de MetalTest (grupo D)

Un runner devuelve error si, entre el antes y el después de un run, sube el contador de Xid, sube `device_lost`, cambia el PID de WindowServer o queda algún objeto RM vivo tras cerrar el proceso. Esos cuatro valores salen de este esquema.
