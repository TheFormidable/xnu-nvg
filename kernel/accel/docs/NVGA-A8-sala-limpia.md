# NVGA A8: piezas de NVAccel reimplementadas en sala limpia

Rama `claude/nvaccel-cr`, sobre la base de NVGA `6536c62` (0.5.3). Licencia de todo lo nuevo: Apache-2.0 (`SPDX-License-Identifier`
y línea de procedencia en cada fichero).

A8 implementa, a partir **solo** de la especificación de comportamiento de NVAccel
(`nvaccel-sala-limpia/spec/`, ficheros 00–09 y 99) y del código de xnu-nvg, las piezas que la matriz de cobertura
(spec 00) marcaba como *falta* y que este hilo tenía asignadas:

| § | Pieza | Spec | Ficheros | Enganchado |
|---|---|---|---|---|
| 3 | Clientes RM por el acelerador, con portadores | 02 | `kext/nvga_fam_rmc.{c,h}` (núcleo), `kext/nvga_fam_rmc_kext.cpp` (kext) | sí; NVGRM debe añadir su parte (§8.1) |
| 4 | Contextos GL/CL/vídeo vacíos en vez de NULL | 03 §8, D-A10 | `kext/nvga_fam.h`, `kext/nvga_fam_ctx.cpp` | sí |
| 4 | Ranuras NOT_YET de `NVGAccelerator` (las tres fábricas de contextos) | 03 §8 | `kext/NVGAccelerator.cpp` | sí |
| 5 | Conversión de píxeles de la ruta de copia | 08 §4.3–§8 | `kext/nvga_fam_pixconv.{c,h}` | no: API para P7 (ruta de copia de la superficie heredada) |
| 6 | Forma de los búferes de `shapeSurface` | 08 §10 | `kext/nvga_fam_geom.{c,h}` | no: API para P7 (`nvga_wsurf.cpp`) |
| 11 | `PerformanceStatistics` con datos del RM (temperatura, utilización, VRAM) | 09 §2 | `kext/nvga_fam_perf_core.{c,h}` (núcleo), `rm/nvga_fam_perf_rm.{c,h}` (lecturas RM), `kext/nvga_fam_perf.cpp` (kext) | sí (`nvga_gate.cpp`) |

`kext/nvga_fam_ioreturn.h` da a los núcleos en C los valores de `IOReturn` que la spec exige en cada rechazo;
`nvga_fam_rmc_kext.cpp` los comprueba contra el SDK con `static_assert`.

Reparto (05-dic 01:26Z, integrador de NVGA): la event machine y `NVGAMemoryMap` (spec 03 §4, §5, §7) son de P5
(`nvga_event.cpp`, con stamps reales sobre los semáforos y mapas reales en la VA de NVGA), que recibe la spec 03 como
entrada; `getLevelOffset`/`getBackingLevelOffset` (spec 04 §3) son de P6 (`nvga_level_offset`); la ruta de copia y
`shapeSurface` (spec 08) son de P7, que engancha §5 y §6. Por eso A8 no toca esas ranuras.

Cambios en ficheros de otros dueños, cada uno en su commit: `NVGAccelerator.cpp` (fábricas de contextos;
`newUserClient` manda los tipos RMT a §3) y `nvga_gate.cpp` (`rmc_start` en `start()`, `rmc_stop` en `stop()`). Ninguno toca
`nvga_abi.h`, `src/nvga_core.*` ni `struct nvga_backend`.

## 1. Fragmentos de `propio/`

La spec 99 no asigna ningún fragmento de `propio/` a estas piezas. Los más cercanos son los de
`performTransaction` (líneas 1625–1626 y 1631–1632 del original: lectura de ancho, alto y pitch de respaldo de un
recurso como origen), que pertenecen al enganche de la ruta de copia de P7 (otro dueño): §5 dice qué
valores debe pasar ese enganche. No se ha portado ningún fragmento.

## 2. Event machine (spec 03 §4)

No está en A8: es de P5 (`nvga_event.cpp`). La spec 03 §4 le sirve de entrada; con stamps reales sobre los semáforos
de los escritores, P5 no necesita responder "sin progreso pendiente" a ciegas.

## 3. Clientes RM por el acelerador, con portadores (spec 02)

### 3.1 Reparto

`NVGAccelerator::newUserClient` (`NVGAccelerator.cpp`):

| Tipo | Destino |
|---|---|
| 16 bits altos ≠ 0x4E47 | la familia, sin cambios (como antes) |
| `NVGA_UC_RMT_CTL` + k, k = 0..255 (0x4e470100–0x4e4701ff) | `nvgak::rmc_new_client`: cliente RMT de NVGRM de tipo RM k |
| cualquier otro 0x4E47xxxx (`NVGA_UC_CONTROL`…) | `nvga_surf.cpp` (`nvgak::new_client`), como antes |

`NVGA_UC_RMT_CTL` es el tipo RM 0 (control, `/dev/nvidiactl`) y `NVGA_UC_RMT_GPU` el 1 (GPU, `/dev/nvidiaN`). El
resto del bloque llega a NVGRM, que lo rechaza con su propio código (prueba de aceptación 4 de la spec 02).

### 3.2 Núcleo C (`nvga_fam_rmc.c`, probado en el host)

`nvga_rmc_open` sigue el orden de la spec 02 §2, con IOKit y NVGRM detrás de `struct nvga_rmc_ops`:

| Paso | Fallo | Resultado | Deshacer |
|---|---|---|---|
| argumentos: tipo del bloque RMT, tarea, `handler` | — | `kIOReturnBadArgument` | nada |
| el acelerador está parando | — | `kIOReturnNotAttached` | nada |
| 1. RM de esta GPU | no hay | `kIOReturnNotAttached` | — |
| 2. cliente del RM para (tarea, tipo RM) | error del RM | ese mismo código | soltar el objeto si lo dio igualmente |
| | éxito sin objeto | `kIOReturnNoResources` | — |
| 3. portador por turno rotatorio | ninguno | `kIOReturnNoResources` | soltar el cliente |
| 4. `attach(portador)` | falla | `kIOReturnInternalError` | soltar |
| 5. `start(portador)` | falla | `kIOReturnInternalError` | `detach`, soltar |
| 6. `*handler = cliente` | — | `kIOReturnSuccess` | — |

- **Portadores** (§3 de la spec): tabla de 32; si uno no se puede crear se para y los creados sirven; el turno avanza
  en cada petición, haya o no portador, y se reparte entre los que existen.
- **Propiedad por tarea**: el cliente se pide para la tarea que IOKit nombra como dueña (`owningTask`) con su token de
  seguridad, y para ninguna otra. NVGRM ata la conexión RMT a esa tarea (`conn_owner` de `nvg_rm_ptrs.h`), así que
  las comprobaciones de propiedad de `nvga_rm.c` valen igual para conexiones abiertas por el acelerador.
- **Cierre**: el cliente es el de NVGRM (`XnuNvgRMT`); su `clientClose`/`clientDied` cierra la conexión, ejecuta el
  hook de cierre de NVGRM y termina el cliente, que sale de su portador. La tabla solo guarda portadores.
  `stop()` cierra la tabla (ninguna apertura entra), espera a las que están en vuelo y suelta los portadores.
- El lock de la tabla solo se toma alrededor de la tabla; nunca durante una llamada al RM o a IOKit.

### 3.3 Capa del kext (`nvga_fam_rmc_kext.cpp`, solo SDK)

- `NVGARMCarrier`: `IOService` sin métodos propios; `rmc_start` crea hasta 32 (`init`, `attach(acelerador)`,
  `start(acelerador)`), cada uno con la propiedad `nvga-rmc-carrier` = índice, y publica `nvga-rmc-carriers`.
- RM: el `XnuNvgRM` de la **misma función PCI** del acelerador (la spec describe en el fork un "si no, el primero";
  en NVGA el probe ya exige el RM en la misma función, y el de otra GPU abriría otra tarjeta).
- Cliente: `rm->callPlatformFunction("nvgRmNewClient", false, task, (void *) kind, &uc, securityID)` (§8.1).
- Sondeo al arrancar: la misma llamada sin puntero de salida debe responder `kIOReturnBadArgument`; el resultado se
  publica en `nvga-rmc-rm` y `nvgak::rmc_available()` lo expone. No decide nada: cada apertura pregunta a NVGRM.
- Registro: las 16 primeras aperturas rechazadas van al log; todas se cuentan en `nvga-slots` y `nvga-selectors`.

**Estado real**: el NVGRM de este árbol (`kernel/xnu/kpi/nvxnu_userclient.cpp`) no atiende `nvgRmNewClient` y su
`XnuNvgRMT::start` exige `XnuNvgRM` como proveedor. Hasta que NVGRM añada §8.1, cada apertura RMT devuelve lo que
responda la llamada (`kIOReturnUnsupported` de la cadena de proveedores), nunca un éxito falso.

## 4. Contextos y ranuras NOT_YET (spec 03 §8, D-A10)

| Ranura | Antes | Ahora | Por qué |
|---|---|---|---|
| `NVGAccelerator::newGLContext` (324) | NULL, NOT_YET | `NVGAGLContext` | spec 03 §8 |
| `NVGAccelerator::newCLContext` (325) | NULL, NOT_YET | `NVGACLContext` | ídem |
| `NVGAccelerator::newVideoContext` (328) | NULL, NOT_YET | `NVGAVideoContext` | ídem |

Los contextos son subclases de la familia sin estado propio. Las ranuras puras del contexto GL (360
`addDrawableToChannel`, 361 `removeDrawableFromChannel`, 362 `setCompatibleSurfaceMode`, 365
`get_temp_allocation_info`) no hacen nada, devuelven 0 y se cuentan y registran una vez (`NVGA_NOT_YET`). CL y vídeo
no tienen ranuras puras. `host_check.sh` y `build_kext.sh` comparan sus vtables con las de la familia
(`NVGA_FAM_CTX_CLASSES`).

D-A10 dice además que GL, CL y vídeo "rechazan cualquier envío con `kIOReturnUnsupported`". La spec no identifica
la entrada de envío de esos contextos, así que no se ha añadido ningún rechazo fuera de las ranuras puras (hueco H5).

## 5. Conversión de píxeles de la ruta de copia (spec 08 §4.3–§8): API para P7

`#include "nvga_fam_pixconv.h"` (C puro con `extern "C"`; usa `NVGA_FOURCC_*` de `nvga_present_core.h`). Cada
función devuelve el `IOReturn` exacto de la spec (`NVGA_IOR_*` = `kIOReturn*`), que el enganche devuelve tal cual.

Orden de `NVGADisplayPipe::performTransaction` en la ruta de copia y qué función cubre cada paso:

| Paso spec 08 §4.3 | Quién | Llamada |
|---|---|---|
| 1–4, 6 (flip), 7.1–7.2 (espera de GPU, ¿lista?) | enganche | — |
| 5. origen = recurso con mapeo de CPU | enganche lee ancho, alto, pitch y bytes de la vidmem | `nvga_px_check_resource(w, h, pitch, vid_bytes)` |
| 7.3–7.4 formato y geometría de la superficie | — | `nvga_px_check_surface(fourcc, W, H, P, &bpp)` (formato primero: `Unsupported`; luego `BadArgument`) |
| 7.5 descriptor | enganche (`NoMemory`) | — |
| 7.6 mapeo de solo lectura | enganche (`VMError` si es corto) | longitud mínima: `nvga_px_map_bytes(H, P)` |
| 8–10 geometría final, scanout, tamaños | enganche pide la descripción del scanout (§7) | `nvga_px_check_target(w, h, pitch, so_o_NULL)` |
| 11 volver a casa | enganche | — |
| 12–13 pitch del scanout y conversión | — | `nvga_px_convert(&src, &so)` |
| 14 contadores y frame en blanco | enganche cuenta | `nvga_px_uniform(so.kva, so.pitch, so.width, so.height)` |

```c
struct nvga_px_source src = { map_kva, fourcc, W, H, P };
struct nvga_px_scanout so = { live_kva, sw, sh, spitch, flags_30bit != 0 };   /* spec 08 §7 */
uint32_t r = nvga_px_check_target(src.width, src.height, src.pitch, described ? &so : NULL);
if (r != NVGA_IOR_SUCCESS) return (IOReturn) r;
/* paso 11: volver a casa si la cabeza estaba fuera */
r = nvga_px_convert(&src, &so);
```

Reglas (spec 08 §8), todas probadas: 'BGRA' → X8R8G8B8 tal cual (alfa incluido) y → 30 bits replicando
`(c << 2) | (c >> 6)`; 'l10r' → 8 bits con los 8 bits altos de cada canal y byte alto 0xff, y → 30 bits
intercambiando R y B; 'RGhA' → unorm10 (negativo, NaN, cero y denormal a 0; ≥ 1,0 e infinito a 1023;
`round((1024 + m) · 1023 / 2^(25 − e))`) y a 8 bits con `(c·255 + 511)/1023`. Bits 31–30 del destino de 30 bits = 11.
Entero puro, sin libc, cargas y almacenamientos de 32 bits a cualquier alineación; el relleno entre filas no se lee
ni se escribe.

Rendimiento medido en el host (código de kernel, `-mkernel -mno-sse`), por frame 4K: BGRA 8 ms, l10r 11–13 ms,
RGhA 38–50 ms; en 1080p, la cuarta parte. Es la ruta de respaldo (los flips son la rápida).

Dependencia: el enganche necesita la descripción del scanout vivo (kva, tamaño, pitch, bit de 30 bits) de
NVGFramebuffer, que la spec 08 §7 marca como **parcial** en NVGA.

## 6. Geometría de `shapeSurface` (spec 08 §10): API para P7 (`nvga_wsurf.cpp`)

`#include "nvga_fam_geom.h"`.

Nota para P6 (`nvga_level_offset`, ranuras 60/61): la spec 04 §3 calcula cualquier cara y nivel (cara × tamaño de
cara, pitch desplazado `nivel − nivel base` bits, sin desplazar por debajo del nivel base y 0 a partir de 32) y
devuelve lo mismo en las dos ranuras; hoy NVGA rechaza cara ≠ 0 o nivel ≠ 0 y la de respaldo da el desplazamiento del
plano en la IOSurface. Lo decide P6 (que anota que la familia no llama a estas ranuras en 25G342).

### 6.2 Ranura 306 de `NVGASurface` (`shapeSurface(mask, w, h)`)

```c
struct nvga_geom_shape g;
if (!nvga_geom_shape(private_mode, w, h, &g))
    /* TODO(spec 08 §10): pitch·h no cabe en 32 bits; no truncar (hueco H2) */;
for (uint32_t i = nvga_geom_next_buffer(mask, 0); i < 32; i = nvga_geom_next_buffer(mask, i + 1)) {
    IOAccelResource2 *r = OSDynamicCast(IOAccelResource2, /* búfer i de la superficie */);
    if (r)
        r->initSurfaceBuffer(this, w, h, (unsigned) g.size, g.pitch, 0);   /* ranura 35 de IOAccelResource2 */
}
```

`private_mode` (el modo privado de la superficie) y el array de búferes son campos de `IOAccelSurface` cuyos offsets
salen del KDK. bpp = bits 16–19 + 1, 4 fuera de 4..16; pitch = w·bpp redondeado a 256; tamaño = pitch·h.

## 7. Pruebas

| Prueba | Resultado |
|---|---|
| `host/run_host.sh` (todas, ASan/UBSan; rmc también con TSan) | verde |
| `host/test_nvga_fam_pixconv.c` | 165/165: los 65536 half float, los 1024 y 256 valores de canal contra referencias independientes, 2×200 000 píxeles aleatorios, cada formato en ambos layouts con R ≠ B, límites y uno más de cada comprobación y su orden, pitch con relleno y mapeos desalineados, muestreo de frame en blanco |
| `host/test_nvga_fam_geom.c` | 54/54: aceptación 12 de la spec 08, los 16 bpp, redondeos, límite 2^32 |
| `host/test_nvga_fam_rmc.c` | 764/764: orden de llamadas y resultado de cada camino, rutas de tipos, turno (32, 3 tras fallo, 0, vuelta de 2^32), aceptación 3 como cuenta (50 000 aperturas, 30 000 a la vez, máximo 938 por portador), cierre con un hilo en vuelo |
| `kext/host_check.sh` | PASS (generador al día; vtables del probe, de `NVGAccelerator.o` y de `nvga_fam_ctx.o` iguales a las de la familia; C de kernel freestanding) |
| Modo SDK (MacOSX11.3.sdk, `clang -target x86_64-apple-macos13 -mkernel -DKERNEL -nostdinc -isystem …/Kernel.framework/Headers`, mismas banderas que `build_kext.sh`) | compilan con `-Wall -Werror` todos los `.c`/`.cpp` de A8 y `NVGAccelerator.cpp`, `nvga_gate.cpp`, `nvga_surf.cpp`, `nvga_wsurf.cpp`, `nvga_layout.cpp`, `nvga_cache.cpp`; `check_vtable_obj.py --obj` PASS sobre los objetos del SDK; 0 instrucciones x87/SSE; `check_kpi.py`: todo KPI salvo `___cxa_atexit`/`___dso_handle`, que ya salían con esta compilación de la nube y no en el Mac (A6 §7) |

### 7.1 Comparación con el original (similitud)

Hecha después de terminar el código, con el original clonado aparte y borrado al acabar
(`tools/clean_room_similarity.py`, sin comentarios; *norm* = nombres, números y cadenas normalizados). Calibración: el
código de NVGA escrito antes sin spec (`nvga_surf.cpp`, `nvga_present.cpp`, `nvga_cache.cpp`, `nvga_wsurf.cpp`).

| Fichero | raw k=8 | norm k=16 | norm k=24 |
|---|---|---|---|
| `nvga_fam_ctx.cpp`, `nvga_fam_geom.h`, `nvga_fam_pixconv.h`, `nvga_fam_rmc.h` | 0 % | 0 % | 0 % |
| `nvga_fam_rmc.c` | 0,7 % | 0,2 % | 0 % |
| `nvga_fam_pixconv.c` | 4,9 % | 4,8 % | 2,9 % |
| `nvga_fam_rmc_kext.cpp` | 4,1 % | 9,3 % | 4,2 % |
| `nvga_fam_geom.c` (148 k-gramas) | 10,9 % | 16,2 % | 5,7 % |
| pruebas de host `test_nvga_fam_*` | ≤ 0,9 % | ≤ 1,5 % | ≤ 0,3 % |
| calibración (NVGA previo) | 0,6–2,3 % | 1,6–3,3 % | 0,1–0,6 % |

Las coincidencias de k=20 son, todas, idioma estándar o regla fijada por la interfaz: recorrer los hijos del PCI con
`getChildIterator`/`OSDynamicCast`/`metaCast` para encontrar el servicio de NVGRM, crear objetos con `OSTypeAlloc`,
decodificar un half float (signo, exponente 31, denormales a 0, ≥ 1,0 satura), replicar 8 → 10 bits
(`c << 2 | c >> 6`) y los bits 16–19 + 1 del modo privado como bytes por píxel (spec 08 §10). Identificadores
compartidos que no explican el SDK ni NVGA: `carrier`, `height`, `locked`, `started`. Ninguna función, comentario ni
nombre interno del original aparece en el código nuevo.

Falta: `build_kext.sh` en el Mac y las pruebas de aceptación de las specs 02, 03 y 08 en un arranque K1.

## 8. Propuestas aditivas para otros dueños

1. **NVGRM** (necesaria para §3):
   - `XnuNvgRM::callPlatformFunction("nvgRmNewClient", wait, task, kind, IOUserClient **out, securityID)`:
     sin `out` → `kIOReturnBadArgument` sin hacer nada; si no, `XnuNvgRMT` nuevo con `initWithTask(task, securityID,
     kind)` (tipo desconocido → `kIOReturnBadArgument`; sin memoria → `kIOReturnNoMemory`), que guarda (retenido)
     el `XnuNvgRM` que lo creó; `*out` = el cliente, sin `attach` ni `start`, y `kIOReturnSuccess`.
   - `XnuNvgRMT::start(provider)`: si `provider` no es `XnuNvgRM`, usar el guardado (y soltarlo en `free`). El resto
     (`clientClose`, `clientDied`, hook de cierre) no cambia.
2. **`nvga_abi.h`** (aditiva, sin subir el ABI): documentar el bloque `NVGA_UC_RMT_CTL + k` (k = tipo RM, 0..255) y
   una macro `NVGA_UC_RMT_KIND(t)`; hoy viven en `nvga_fam_rmc.h` (`NVGA_RMC_RMT_FIRST`/`COUNT`).
3. **`nvga_surf.cpp`**: anunciar `NVGA_CAP_RMT` en `NVGA_SEL_CAPS` solo si `nvgak::rmc_available()`.
4. **P7**: enganchar §5 en la ruta de copia y §6 en `nvga_wsurf.cpp`; **NVGFramebuffer**: descripción del scanout vivo (spec 08 §7).
5. **P6**: revisar la nota de §6 sobre `getLevelOffset`.
6. **`nvga_gate.cpp`** (opcional): publicar `struct nvga_rmc_stats` en el temporizador de `nvga-slots`.

## 9. Huecos de la especificación (TODO)

| Id | Hueco | Qué se hizo |
|---|---|---|
| H1 | spec 08 §4.3 paso 5: no dice el formato de píxel de un *recurso* como origen (solo que tiene 4 bytes por píxel) | `nvga_px_convert` recibe el formato del enganche; el enganche no debe suponerlo sin dato |
| H2 | spec 08 §10: `pitch·h` puede pasar de 32 bits (argumento de `initSurfaceBuffer`) y no dice qué hacer, ni qué devuelve `shapeSurface` | `nvga_geom_shape` calcula en 64 bits y avisa (0); el enganche no debe truncar |
| H3 | spec 08 §8: "round" en half → unorm10 no fija los empates | redondeo de la mitad hacia arriba (0,5 → 512) |
| H4 | spec 08 §4.3 paso 14: no dice si el muestreo de "frame en blanco" es del origen o del scanout | `nvga_px_uniform` toma cualquier imagen de 32 bits; se sugiere el scanout tras convertir |
| H5 | D-A10 pide que GL/CL/vídeo rechacen envíos con `kIOReturnUnsupported`; la spec 03 §8 no nombra la entrada de envío | contextos vacíos según la spec; ningún rechazo inventado |
| H6 | spec 03 §4 con stamps de GPU (D-A12) | pasa a P5 con la event machine |

## 10. Declaración de procedencia

Todo el código y la documentación de A8 se escribieron a partir de: (a) la especificación de comportamiento de la sala
limpia (`nvaccel-sala-limpia/spec/` 00–09 y 99); (b) el código y los documentos de xnu-nvg de esta rama
(`kernel/accel` y `kernel/xnu`, incluido NVGRM y `nvg_rm_ptrs.h`); (c) las cabeceras públicas de Kernel.framework
del MacOSX11.3.sdk, solo para compilar. No se ha leído, buscado ni descargado código de NullMoth ni del fork
(`nvidia-macos-driver`, `nvrm-accel.cpp`, `iofam/`, `re/`), ni se ha usado el Mac. De `propio/` solo se leyeron el
índice y los marcadores para decidir que ningún fragmento correspondía a estas piezas (§1).

### Decisión del integrador (ABI 1.4)

El bloque RMT pasa a `include/nvga_abi.h` como ABI 1.4: `NVGA_UC_RMT_KIND(k) = NVGA_UC_RMT_CTL + k` para
k 0..255 (`NVGA_UC_RMT_COUNT`); `NVGA_UC_RMT_CTL` y `NVGA_UC_RMT_GPU` no cambian. `NVGA_CAP_RMT` sigue sin
anunciarse en `NVGA_SEL_CAPS` (caps = 0 en A4) hasta que un arranque K1 valide una apertura RMT real con
`nvgRmNewClient` de NVGRM; `rmc_available()` es la condición necesaria, no suficiente.

## 12. `PerformanceStatistics` con datos del RM (spec 09 §2)

Rama `claude/nvaccel-cr-perf`, sobre la del PR #92. Entradas: la spec 09 (sobre todo §2) y la 00; las cabeceras públicas
de open-gpu-kernel-modules 620.70.06 (`ctrl2080thermal.h`, `ctrl2080perf.h`, `ctrl2080gpumon.h`, `ctrl2080fb.h`,
`ctrl2080clk.h`); para saber qué responde cada control en una GPU con GSP, el RM de NVIDIA de esa misma etiqueta, que
es el que NVGRM porta (`g_subdevice_nvoc.{c,h}`: tabla de controles, banderas y HAL; `kern_perf_ctrl.c`;
`subdevice_ctrl_gpu_kernel.c`; `kern_mem_sys_ctrl.c`); y el material propio `cuda-analisis/nvml/` (qué controles usa
NVML 620.70.06).

Regla de Isaac: ningún valor inventado. Una clave sale solo de la última respuesta buena de su control; si el control
falla o la respuesta no pasa las comprobaciones, la clave **desaparece** del diccionario hasta la siguiente lectura buena
(nunca 0, nunca la última conocida, nunca una estimación).

### 12.1 Claves publicadas y su control

| Clave | Valor | Control RM (620.70.06) | Qué hace en Blackwell (GB207, GSP) | Se publica si |
|---|---|---|---|---|
| `Temperature(C)` | número de 32 bits, °C | `NV2080_CTRL_CMD_THERMAL_SYSTEM_EXECUTE_V2` (0x20800513), instrucción `GET_STATUS_SENSOR_READING` (0x1500) del sensor de la GPU | Bandera NON_PRIVILEGED; lo atiende el RM del kernel (`subdeviceCtrlCmdThermalSystemExecuteV2_IMPL`), que sirve de su caché el número de sensores, el proveedor, el destino y el rango, y manda lo demás (la lectura, siempre) al GSP con `..._EXECUTE_V2_PHYSICAL` (0x20808513). NVML 620.70.06 usa este control en `cDeviceGetThermalSettings` | estado `NV_OK`, instrucción ejecutada con resultado `NV_OK`, para el sensor pedido, valor (NvS32) en 1..125 (spec 09 §2.1) |
| `Device Utilization %`, `GPU Core Utilization %` | porcentaje (32 bits) del motor de gráficos (`gr`) | `NV2080_CTRL_CMD_PERF_GET_GPUMON_PERFMON_UTIL_SAMPLES_V2` (0x20802096), `type` = `PERFMON_UTIL` (2), `bufSize` = 72 × 776 | Fuera de VF el HAL es `_KERNEL`: el RM del kernel lo pasa al GSP (`GPU_GET_PHYSICAL_RMAPI`), que llena el anillo de 72 muestras (unos 10 s según la cabecera); el kernel solo limpia los PID. Cada muestra: marca de tiempo en ns y `util` en centésimas de `gr`, `fb`, `nvenc`, `nvdec`, `nvjpg` y `nvofa`. NVML usa el mismo control (`cDeviceGetUtilizationSamples`) | estado `NV_OK`, `tracker` < 72, `count` ≤ 72, la muestra anterior a `tracker` con marca ≠ 0, todas las del último segundo ≤ 10000, y la marca de tiempo del firmware cambió hace ≤ 5 s (tiempo continuo) |
| `GPU Memory Utilization %` | ídem, `fb` | ídem | ídem | ídem |
| `GPU Video Engine Utilization %` | ídem, `nvenc` (codificador) | ídem | ídem | ídem |
| `GPU Video Decode Utilization %` | ídem, `nvdec` (decodificador) | ídem | ídem | ídem |
| `vramUsedBytes` | número de 64 bits, bytes: (`HEAP_SIZE` − `HEAP_FREE`) · 1024 | `NV2080_CTRL_CMD_FB_GET_INFO_V2` (0x20801303) con `TOTAL_RAM_SIZE` (0x08), `HEAP_SIZE` (0x09) y `HEAP_FREE` (0x16), en KiB | Lo resuelve el RM del kernel (`_kmemsysGetFbInfos`, contabilidad PMA), sin ir al GSP. NVML usa el mismo control (`cDeviceGetFBInfo`) | estado `NV_OK`, los tres índices devueltos son los pedidos, total > 0, 0 < heap ≤ total, libre ≤ heap |
| `vramFreeBytes` | número de 64 bits, bytes: `HEAP_FREE` · 1024 | ídem | ídem | ídem |

Detalles:

- **Sensor de la GPU.** Se busca una vez (y otra vez si una lectura no se ejecutó o respondió por otro sensor) con un
  `EXECUTE_V2` de 18 instrucciones e `IGNORE_FAIL`: `GET_INFO_TARGETS_AVAILABLE`, `GET_INFO_SENSORS_AVAILABLE`,
  `GET_INFO_SENSOR_TARGET` de los sensores 0..7 y `GET_INFO_TARGET_TYPE` de los destinos 0..7. Gana el primer sensor,
  por debajo del número disponible, cuyo destino (por debajo del número de destinos) es de tipo
  `NV2080_CTRL_THERMAL_SYSTEM_TARGET_GPU`. Si no hay ninguno, no hay `Temperature(C)`.
- **Utilización.** La muestra más reciente es la anterior a `tracker` (así lo documenta `ctrl2080perf.h`, con el anillo
  lleno o no). Se promedian las muestras del último segundo por tiempo del firmware, retrocediendo mientras las marcas
  bajen (una marca 0, o una que sube, cierra el recorrido); el valor publicado es (v + 50) / 100 (spec 09 §2.2). Si la
  marca más reciente es la ya tomada, no se refresca la hora de la muestra: los valores envejecen y a los 5 s dejan de
  publicarse, también si entre medias hubo una lectura fallida. Una lectura fallida retira las cinco claves a la vez.
- **VRAM.** "Usada" es el heap del RM menos lo libre (incluye lo que el propio RM y NVGRM tienen asignado en el heap);
  "libre" es lo libre del heap. Lo reservado fuera del heap (`TOTAL_RAM_SIZE` − `HEAP_SIZE`) no cuenta en ninguna.
- **Nombres de las claves de VRAM.** La spec 09 no nombra claves de VRAM (solo dice que la familia mantiene unas 70).
  `vramUsedBytes` y `vramFreeBytes` son las que publican en su `PerformanceStatistics` los drivers de AMD que Apple
  distribuye (salidas públicas de `ioreg`), y las que leen las herramientas de terceros para la VRAM. Es la única
  elección de A8 que no viene de la spec: queda como TODO T4 comprobarla en el K1.

### 12.2 Claves sin publicar y por qué

| Clave o dato | Motivo |
|---|---|
| Lectura directa de BAR0 + 0x20460 (spec 09 §2.1) | No se usa: la spec [H] permite el control del RM y el dato es el mismo; mapear BAR0 desde NVGA tocaría un dispositivo cuyo dueño es NVGRM. Si el GSP no respondiera a `EXECUTE_V2` (T2), sería la alternativa, pedida a NVGRM |
| Relojes (`Core Clock(MHz)`, `Memory Clock(MHz)` en otros drivers) | En 620.70.06 no hay control público que responda fuera de VF: `NV2080_CTRL_CMD_CLK_PMUMON_CLK_DOMAINS_GET_SAMPLES` (0x20801037), `NV2080_CTRL_CMD_PERF_GET_CURRENT_PSTATE` (0x20802068) y `NV2080_CTRL_CMD_PERF_GET_LEVEL_INFO_V2` (0x2080200b) tienen como HAL no-VF el stub `_92bfc3`, que devuelve `NV_ERR_NOT_SUPPORTED` (y el último es estático). NVML lee los relojes con 0x20809001/0x20809004/0x20809040…, que no están en las cabeceras públicas (marcados "?" en `rm-controles-nvml.txt`) |
| Ventilador (`Fan Speed(%)`, `Fan Speed(RPM)`) | `ctrl2080fan.h` de 620.70.06 no define ningún control; NVML usa 0x2080852e–0x20808530, no publicados |
| Potencia (`Total Power(W)`) | Solo controles no publicados (NVML: 0x2080a613 para la potencia instantánea y otros 0x2080a6xx); `ctrl2080pmgr.h` solo tiene `PMGR_GET_MODULE_INFO`, que no es telemetría |
| Temperatura de la memoria | NVML usa 0x2080853b (no publicado); con `EXECUTE_V2` habría que elegir el sensor de destino MEMORY, y la spec no tiene clave para ello |
| Utilización de JPEG y OFA | La muestra las trae, pero la spec no tiene claves para ellas |
| El resto de las ~70 claves | Son de la familia: NVGA no las toca (copia el diccionario y solo pone o quita las suyas) |

### 12.3 Enganche y diseño

Ganchos (un commit aparte, `nvga_gate.cpp`): en `start()`, tras `rmc_start`,
`nvgak::perf_start(this, &ptrs, bus, device, function)`; en `stop()`, primera línea, `nvgak::perf_stop(this)` (antes de
`a4_stop`, que cierra el cliente RM de NVGA). Las declaraciones están en `nvga_fam.h`. `NVGAccelerator.cpp` no cambia.

- **Muestreo** (`perf_sample`): temporizador en un **work loop privado**, cada 250 ms desde 5 s después de `start()`. Cada
  tic lee la temperatura; uno de cada cuatro (cada segundo, spec 09 §2.2) lee además el anillo de utilización y la VRAM.
  Las llamadas al RM, que pueden esperar al firmware del GSP, nunca van en el work loop de la familia ni con su lock.
- **Mezcla** (`perf_merge`): temporizador en el **work loop del acelerador** (`getWorkLoop()`, spec 09 §2; uno privado
  si no hay), cada 250 ms desde 5 s: `copyProperty("PerformanceStatistics")`, `copyCollection()` (o uno nuevo de
  capacidad 8), poner o quitar las 8 claves de NVGA y `setProperty`. Solo toma el lock pequeño del estado del núcleo y
  no escribe en el registro si el diccionario ya dice lo mismo.
- **Cuándo se abre el RM.** NVGA abre su cliente RM con el primer uso de su user client o de una caché de dispositivo de
  IOSurface (`a4_open`, `nvga_surf.cpp`), nunca en `start()`. La telemetría no abre nada antes: en cada tic mira, con el
  lock de la familia tomado solo un instante, si `nvgak::a4_rm()` ya no es NULL. Hasta entonces no hay claves de NVGA y
  `nvga-perf` dice `waiting-for-nvga-rm`. Después abre **su propio cliente** (cliente, device y subdevice en la misma
  función PCI, con `nvga_rm_open`; la GPU ya está abierta, así que no la enciende). Es un cliente aparte porque el de
  NVGA se usa bajo el lock de la familia y su pila RM (`sp`) no puede usarse a la vez desde otro hilo. Si la apertura
  falla, reintenta cada 4 s y solo registra la primera vez.
- **Parada** (spec 09 §2): `stopping`; cada temporizador se cancela, se quita de su work loop (lo que espera a una lectura
  o mezcla en curso) y se cancela otra vez (pudo rearmarse); se sueltan los work loops; se cierra el cliente de la
  telemetría; las claves de NVGA salen del diccionario; se liberan el lock y la memoria (~100 KB: el `struct nvga_rm` y
  56 KB de parámetros para el anillo, fuera de la pila).
- **Registro**: el primer fallo de cada racha por fuente ("Temperature(C) no se publica: …"), como pide la spec 09 §2.1.
- **`nvga-perf`** (diagnóstico, no lo lee macOS): estado del cliente RM (`waiting-for-nvga-rm`, `open`, `open-failed`),
  estado de apertura, sensor elegido, último veredicto y estado RM de cada fuente, lecturas, muestras promediadas y
  mezclas (hechas y escritas). Se refresca cada segundo.

### 12.4 Pruebas

| Prueba | Resultado |
|---|---|
| `host/test_nvga_fam_perf.c` (en `run_host.sh`, ASan/UBSan, `-Wconversion`) | 245/245: elección del sensor (destino GPU, instrucciones no ejecutadas o con error, índices fuera de rango, respuesta para otro sensor, más de 8 sensores); temperatura en 0, 1, 20, 100, 125, 126, negativos y 0xffffffff, cada tipo de fallo y el registro del primero de cada racha; redondeo (v + 50) / 100 en sus bordes; anillo no lleno, lleno y dando la vuelta, ventana de 1 s, marcas que suben, misma marca sin refresco y caducidad a los 5 s (también tras un fallo), > 10000 en cada motor, `tracker` y `count` fuera de rango; VRAM con sus bordes, incoherencias e índices cambiados; las 8 claves juntas y su retirada |
| `rm/host/test_nvga_fam_perf_rm.c` (en `run_rm_host.sh`, contra las cabeceras 620.70.06 y un doble de las rm ops solo de la prueba) | 114/114: apertura y cierre del cliente propio (y nada enviado con él cerrado), comando, objeto y tamaño exactos de cada control, versión/revisión/tamaño de instrucción de la API térmica, las 18 instrucciones del descubrimiento y la lectura, reintento del descubrimiento y registro una vez, tipo y `bufSize` del anillo, índices de FB; respuestas copiadas tal cual y claves de extremo a extremo a través del núcleo |
| `host/run_host.sh`, `kext/host_check.sh` (el núcleo como C de kernel sin libc), `rm/host/run_rm_host.sh` | verde |
| Modo SDK (MacOSX11.3.sdk, banderas de `build_kext.sh`: `-mkernel -DKERNEL`, `-Wall -Werror`) | compilan `nvga_fam_perf.cpp`, `nvga_fam_perf_core.c`, `rm/nvga_fam_perf_rm.c` y `nvga_gate.cpp` con el gancho; 0 instrucciones x87/SSE; `check_kpi.py`: los 19 símbolos indefinidos nuevos son KPI públicos; solo se definen globales `nvga_` y C++ (D-K23) |

`build_kext.sh` compila los tres ficheros nuevos (falta ejecutarlo en el Mac, como el resto de A8).

### 12.5 TODO

| Id | Qué |
|---|---|
| T1 | Prueba física en un K1 (§12.6) |
| T2 | Confirmar que el GSP del GB207 responde a `GET_STATUS_SENSOR_READING` por `EXECUTE_V2` (NVML usa este control para los ajustes térmicos, pero para la temperatura usa 0x2080853b, no publicado). Si responde `NV_ERR_NOT_SUPPORTED`, `Temperature(C)` no sale y `nvga-perf` lo dice; la alternativa es el registro de la spec 09 §2.1, pedido a NVGRM |
| T3 | Confirmar que el anillo GPUMON se llena sin que nadie lo active (en la nube no se puede ver); si queda vacío, las cinco claves no salen (`no-sample`) |
| T4 | Comprobar en el K1 que `vramUsedBytes`/`vramFreeBytes` son los nombres que leen Monitor de Actividad o iStat, y que la familia no publica ya esas claves (si lo hiciera, la mezcla de NVGA las sobrescribiría con el dato del RM: decidir) |
| T5 | La spec pide soltar el proveedor si queda inactivo: NVGA no retiene `XnuNvgRM`; si NVGRM se va, los controles fallan y las claves desaparecen, pero el cliente de la telemetría solo se cierra en `stop()` |
| T6 | `nvga_rm_open` usa una tabla estática de GPU: es seguro porque la telemetría solo abre cuando NVGA ya tiene su cliente abierto (y `a4_open` no vuelve a enumerar), pero conviene que NVGRM o `nvga_rm.c` lo hagan reentrante |
| T7 | Prueba de aceptación 5 de la spec 09 (parar con una consulta en curso): el diseño espera a la consulta en `removeEventSource`; falta verlo en la tarjeta |

### 12.6 Prueba física pendiente (K1)

Para Isaac, en un arranque K1 con `nvga=1 nvgaccel=1`, comparando con lo que ve él:

1. Tras el login, con NVGA ya usado (su cliente RM abierto: `nvga-rm` = `open`), a los 5 s:
   `ioreg -r -c NVGAccelerator -l -w0 | grep -E 'PerformanceStatistics|nvga-perf'`. Esperado: `nvga-perf` con
   `rm` = `open`, `thermal-sensor` presente y `temperature`/`utilization`/`vram` = `ok`; en `PerformanceStatistics`,
   las claves de la familia y además `Temperature(C)` entre 20 y 100, las cinco de utilización y las dos de VRAM.
2. Monitor de Actividad (Ventana > Historial de GPU) e iStat Menus: actividad del dispositivo, temperatura y VRAM
   coherentes con `ioreg` (aceptación 1, 4 y 6 de la spec 09).
3. Una carga 3D al 100 %: `GPU Core Utilization %` > 90 en menos de 3 s; en reposo < 10 (aceptación 2).
4. `vramUsedBytes` + `vramFreeBytes` ≈ el heap del RM (unos 8 GB menos lo reservado) y `vramUsedBytes` sube al abrir
   un juego.
5. Si algo falta: `nvga-perf` dice qué fuente y con qué estado del RM (`*-rm-status`), y el log del kernel tiene el
   primer fallo de cada racha (`NVGA: perf:`).
6. Descargar o parar el acelerador con la telemetría activa: sin pánico (aceptación 5).

### 12.7 Procedencia

El código y la documentación de §12 se escribieron a partir de: (a) la especificación de comportamiento de la sala
limpia (`nvaccel-sala-limpia/spec/` 09 y 00); (b) el código y los documentos de xnu-nvg de esta rama (`kernel/accel`,
en especial `rm/nvga_rm.*`, `nvga_gate.cpp`, `nvga_surf.cpp` y `docs/NVGA-A6-publicacion.md` §8); (c) el material propio
`cuda-analisis/nvml/` (`nvml-analisis.md`, `rm-controles-nvml.txt`); (d) las cabeceras públicas y el código del RM de
NVIDIA open-gpu-kernel-modules en la etiqueta 620.70.06 (descargados de GitHub, clon parcial como `rm/host`); (e) las
cabeceras de Kernel.framework del MacOSX11.3.sdk, solo para compilar. No se ha leído, buscado ni descargado código de
NullMoth ni del fork (`nvidia-macos-driver`, `nvrm-accel.cpp`) por ninguna vía, ni se ha usado el Mac. La única pieza
que no sale de la spec ni de NVIDIA son los nombres `vramUsedBytes`/`vramFreeBytes` (§12.1, T4). Todo lo nuevo es
Apache-2.0, con `SPDX-License-Identifier` y línea de procedencia en cada fichero.
