# NVGSel: selección de GPU (diseño y estado)

> **Nota (22-dic-2026):** Sigue sin probarse con más de una GPU porque no hay segunda tarjeta. El estado actual está en el [README](../../../README.md) y lo que falta en [PENDIENTES](../../../docs/PENDIENTES.md).

**Estado:** núcleo + pruebas de host (56 comprobaciones) + diagnóstico de solo lectura en NVGA. **Sin validar en hardware y sin
probar con más de una GPU**, que es justo lo que la auditoría de paridad (`docs/AUDITORIA-REFERENCIA.md`) exige antes de hablar de paridad. Fecha: 2026-12-10.
GPL-3.0-only, diseño propio; de la referencia solo se tomó el planteamiento del problema.

## 1. Qué decide

Dado un censo de GPUs (`struct nvgsel_gpu`: id de registro, ubicación PCI, vendor, nuestra o no, integrada, extraíble, pantalla de
arranque, monitores conectados, en línea) y una política, `nvgsel_evaluate` devuelve **la GPU primaria** y el **orden** en que
un programa las ve, con el motivo (`why`).

Orden de las reglas (modo auto): 1) pantalla de arranque; 2) más monitores; 3) discreta antes que integrada (o al revés con
`nvg_gpu=integrated`); 4) ubicación PCI más baja. Una GPU fuera de línea nunca es primaria y va al final.
Forzado: `nvg_gpu=pci=BB:DD.F` (o `BB:DD.F`) fija la primaria **si esa GPU está en línea**; si no, cae a auto.

**Estabilidad**: con estado (`nvgsel_state`) la primaria se conserva salvo (a) recuperación: la primaria se quedó sin monitores y otra
tiene, cambio inmediato; (b) el mismo aspirante gana `NVGSEL_HOLD`=3 evaluaciones seguidas. Un reenchufe de monitor no hace oscilar.

**Peticiones** (`nvgsel_resolve`): por defecto (la primaria), bajo consumo (una integrada si hay, si no la primaria), alto
rendimiento (una discreta, la primaria si lo es), por id de registro (solo si está en línea) y "con monitor". Y un **registro por
proceso** (`nvgsel_log`, 32 entradas, formato `pid:nombre:tipo>0xID/ours`) para la medición "selección por proceso" que pide la
matriz de paridad.

## 2. Qué publica hoy (no cambia nada del comportamiento)

`nvga_gpusel.cpp` (NVGA, al arrancar) hace el censo con IOKit público (funciones PCI de clase 0x03, `built-in`,
`AAPL,boot-display`, framebuffers bajo cada función) y publica en el acelerador: `nvga-gpusel`, `nvga-gpu-primary`,
`nvga-gpu-why`, `nvga-gpu-count` (y `nvga-gpusel-arg` si el boot-arg es inválido). **No** toca `NVAccelPrimary`, `NVAccelHeadless`
ni `IOVARendererID` (validados en K1; cambiarlos sin hardware sería arriesgado).

## 3. Límites honestos

- El censo de GPUs ajenas es una heurística: "integrada" = `built-in` o Intel en el bus 0; monitores = framebuffers publicados.
  Una APU AMD no se reconoce como integrada sin la propiedad `built-in`.
- La máquina objetivo tiene **una** RTX 5050: el comportamiento con 2+ GPUs solo está probado por host.
- Falta enchufar la respuesta a algo con efecto: `IOFBDependentID`/`isHeadless`/`isLowPower` de NVGMetal y el registro por proceso
  desde NVGMetal (las peticiones de `MTLCreateSystemDefaultDevice` no se pueden interceptar desde el kext). Requiere K1 con 2 GPUs.
