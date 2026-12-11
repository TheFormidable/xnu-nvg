# Norma: adaptar, no reimplementar (Isaac, 11-dic 21:26Z)

Si NVIDIA ya tiene una implementación propietaria reutilizable, nuestro código solo la conecta a XNU mediante adaptadores (ABI). No se construyen alternativas propias. Inventario inicial (por lectura de código, sin tocar nada aún):

| Componente nuestro | ¿Duplica algo propietario? | Decisión |
|---|---|---|
| NVGFB gamma/cursor/HDR (`nvgfb_gc.c`, `nvgfb_hdr.c`) | No: llama a NVKMS 620.70.06 vía KAPI; solo convierte CLUT de IOFramebuffer a LUT de NVKMS | Adaptador, se queda |
| NVGA RM/CE (`nvga_rm.c`, `nvga_ce.c`), `nvga_fam_perf_rm` | No: son clientes del RM propietario | Se queda |
| Compilador de shaders (AIR→NVVM→NVIDIA) | No: usa el compilador propietario; solo traduce AIR | Se queda |
| NVGVideo (decodificar/codificar) | No: Vulkan Video del driver; los parsers de cabeceras los exige la API | Se queda |
| OpenGL por Zink | Hay GL propietario (libnvidia-glcore) pero exige GLX/EGL de Linux; Zink ya corre sobre el Vulkan propietario | Se queda; reevaluar tras GL1b/GL2 |
| **Fetch `[[color(n)]]` por copias** (`nvg_render.c` `fetch_prepare`) | **Sí**: el driver 620.70.06 expone `VK_KHR_dynamic_rendering_local_read` (metal/caps/features-620.70.06.txt) | **Sustituir** por local_read; exige K1 (no se puede validar en lavapipe) |
| **Paginador propio de VRAM** (`nvg_pager.h`, migración en `nvg_texture.c`) y puerta `nvg_vramgate.h` | **Parcial**: el driver expone `VK_EXT_pageable_device_local_memory` + `VK_EXT_memory_priority` (el propio driver baja a sistema lo de menor prioridad) | **Sustituir** la migración por prioridades + presupuesto (`VK_EXT_memory_budget`, ya usado por `nvg_memmgr.h`, #186); conservar solo el pool |
| `nvxnu_pat.h` / `nvxnu_pcie.h` / `nvxnu_rtd3.h` | **Parcial**: ASPM/RTD3/PAT viven en el glue de kernel-open (`nv-pci.c`, `nv-pat.c`), que es justo la capa XNU que nos toca; el RM propietario decide el resto | Mantener solo lectura y adaptar los callbacks del glue; no escribir PAT/ASPM por cuenta propia hasta K1 |
| Reserva fija 29 % de `recommendedMaxWorkingSetSize` | Sí (copia del fork) | Ya sustituida por presupuesto dinámico en #186 |

Pendiente de aplicar (todo exige GPU/K1, por la norma de no simular): fetch→local_read y paginador→pageable_device_local_memory. Se hacen detrás de la capacidad del driver (si no está la extensión, no se anuncia), con la ruta actual como interruptor de emergencia hasta validar.
