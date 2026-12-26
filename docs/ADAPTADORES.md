# Norma: adaptar, no reimplementar (Isaac, 11-dic 21:26Z)

> **Nota (24-dic-2026):** la refactorización movió ficheros. `air2nvvm.cpp` está en `shader/nvvm_graphics/air2nvvm/src/`, las carpetas `s145`–`s148` se retiraron (lo vivo en `native/ngx/`, `native/inproc/cubin/`, `tools/cuinit/`) y las sondas Python de la raíz se borraron. Las rutas antiguas que siguen aquí son historia.

**Compatibilidad de versión:** los builds de esta rama seleccionan NVIDIA 620.85.02. Las mediciones históricas, trazas, tablas y resultados K1 que indiquen 620.70.06 pertenecen al baseline anterior; no se extrapolan a .85.02. Cada adaptador compila contra el OGKM seleccionado y la validación de capacidades de .85.02 requiere un nuevo caps dump y un arranque K1.

Si NVIDIA ya tiene una implementación propietaria reutilizable, nuestro código solo la conecta a XNU mediante adaptadores (ABI). No se construyen alternativas propias. Inventario inicial (por lectura de código, sin tocar nada aún):

| Componente nuestro | ¿Duplica algo propietario? | Decisión |
|---|---|---|
| NVGFB gamma/cursor/HDR (`nvgfb_gc.c`, `nvgfb_hdr.c`) | No: llama a NVKMS vía el KAPI oficial del OGKM seleccionado (620.70.06/620.85.02); solo convierte CLUT de IOFramebuffer a LUT de NVKMS. Las mediciones de features siguen siendo las de .70.06 | Adaptador, se queda |
| NVGA RM/CE (`nvga_rm.c`, `nvga_ce.c`), `nvga_fam_perf_rm` | No: son clientes del RM propietario | Se queda |
| Compilador de shaders (AIR→NVVM→NVIDIA) | No: usa el compilador propietario; solo traduce AIR | Se queda |
| NVGVideo (decodificar/codificar) | No: Vulkan Video del driver; los parsers de cabeceras los exige la API | Se queda |
| OpenGL | El GL propietario (libnvidia-glcore) exigía GLX/EGL de Linux y se empezó con Zink | **Hecho**: NVGGL usa el GL propietario de NVIDIA; Zink se quitó |
| **Fetch `[[color(n)]]` por copias** (`nvg_render.c` `fetch_prepare`) | **Sí**: la captura medida del driver 620.70.06 expone `VK_KHR_dynamic_rendering_local_read` (no extrapolar a .85.02 sin repetir el caps dump) (metal/caps/features-620.70.06.txt) | **Hecho 14-dic, por defecto desde el K1 del 13-dic (`NVG_FETCH_LOCAL=0` lo quita)**: el shader lee el propio adjunto (vista 2D array) en bucle de realimentación (`VK_EXT_attachment_feedback_loop_layout` + su estado dinámico) y una barrera por región dentro del pase (`VK_KHR_dynamic_rendering_local_read`): ni copias ni corte del pase. Mismos píxeles que las copias en lavapipe; en GPU ws_gpu y MetalTest iguales |
| **Paginador propio de VRAM** (`nvg_pager.h`, migración en `nvg_texture.c`) y puerta `nvg_vramgate.h` | **Parcial**: el driver expone `VK_EXT_pageable_device_local_memory` + `VK_EXT_memory_priority` (el propio driver baja a sistema lo de menor prioridad) | **Sustituir** la migración por prioridades + presupuesto (`VK_EXT_memory_budget`, ya usado por `nvg_memmgr.h`, #186); conservar solo el pool |
| `nvxnu_pat.h` / `nvxnu_pcie.h` / `nvxnu_rtd3.h` | **Parcial**: ASPM/RTD3/PAT viven en el glue de kernel-open (`nv-pci.c`, `nv-pat.c`), que es justo la capa XNU que nos toca; el RM propietario decide el resto | Mantener solo lectura y adaptar los callbacks del glue; no escribir PAT/ASPM por cuenta propia hasta K1 |
| Reserva fija 29 % de `recommendedMaxWorkingSetSize` | Sí (copia de la referencia) | Ya sustituida por presupuesto dinámico en #186 |

14-dic: paginación del driver por defecto en apps (no WindowServer); retirar el paginador propio cuando un K1 de uso largo lo confirme. Se hacen detrás de la capacidad del driver (si no está la extensión, no se anuncia), con la ruta actual como interruptor de emergencia hasta validar.

## Actualización 11-dic 21:50Z: paginación del driver y perfil de heap

El K1 de #187 mostró que el driver, con `pageable_device_local_memory` + `memory_priority`, pide al RM memoria local con el perfil `flags 0xc10d, attr 0xa3000000, attr2 4, alineación 64 KiB` (0x870000 observado). Decodificado con `nvos.h` 620.70.06: `PAGE_SIZE_BIG | LOCATION_PCI | COHERENCY_WRITE_BACK`, GPU_CACHEABLE_YES; es decir, el propio RM coloca las páginas y las mueve entre VIDMEM y sistema. La capa nativa lo rechazaba (errno 95) y el driver quedaba con un objeto nulo. Ahora `native/rm_heap_profile.h` (los predicados de perfiles admitidos, extraídos de `vfd.c` para poder probarlos en host con `test_heap_profile.c`) admite ese perfil y su gemelo NONCONTIGUOUS (`0xab000000`, sin observar, como ya ocurre con 0xa2/0xaa). **Falta, y solo lo dirá un K1:** la reserva de VA que el driver haga después para esa memoria (si usa un `attr` de VA aún no admitido, `NVG_HEAP32_ALLOC_SIZE`/`NVG_HEAP32_ALIGNMENT_REFUSED` lo dejarán en el log). Sigue apagado por defecto: `NVG_PAGEABLE=1` en el K1 que lo pruebe.

## Separación verificable entre nuestro código y los componentes de NVIDIA

1. **No se redistribuyen.** Ni el repositorio ni el paquete llevan bibliotecas o firmware de NVIDIA: `tools/nvidia.sh quitar` los retira al empaquetar y `tools/paquete.sh` falla si queda alguno.
2. **Origen oficial.** El Mac del usuario los saca del `.run` de NVIDIA y comprueba su SHA-256 (`tools/nvidia.sh poner`, `driver_versions.py`).
3. **Fichero sin modificar.** `native/inproc/nvg_loader.c` comprueba el SHA-256 de cada ELF contra el manifiesto; las reubicaciones se aplican en memoria, como en cualquier cargador, y sus símbolos apuntan a nuestra capa.
4. **Gemelos firmados.** `tools/firmar.sh` y `metal/install/nvgmetal_elfsign.sh` crean en el Mac del usuario un contenedor Mach-O firmado con el ELF byte a byte dentro (se comprueba al crearlo); no viajan en el paquete.
5. **Sin parches de código.** Las lecturas de la guarda de pila (`%fs:0x28`) las atiende un manejador de señal (`native/fs_guard.c`) sin cambiar bytes del código.
6. **Un solo punto mapea la tarjeta.** Los registros y la memoria de la GPU los mapea `XnuNvgRM.kext` (`kernel/xnu`); `kernel/accel` y `kernel/nvgfb` hablan con el RM por `XnuNvgRMT` y por la tabla `NvKmsKapiFunctionsTable`; el espacio de usuario, por el cliente `XnuNvgRMT` (`native/rmt_xnvg.c`). El audio HDMI (`kernel/audio/nmhda`) maneja su propia función PCI.
7. **Kernel desde fuente abierta.** RM, UVM y NVKMS se compilan de los módulos abiertos de NVIDIA (MIT/GPL-2.0), no de binarios cerrados.

Límite honrado: nuestra capa está hecha para cargar esas bibliotecas y les da los símbolos que piden; la separación descrita no decide por sí sola si hay obra combinada.
