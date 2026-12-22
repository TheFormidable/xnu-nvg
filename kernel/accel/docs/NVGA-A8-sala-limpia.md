# NVGA A8: piezas de NVAccel reimplementadas en sala limpia

> **Nota (22-dic-2026):** Documento de diseño de principios de diciembre: explica por qué está hecho así, pero sus frases sobre lo que falta o no se ha probado ya no valen. El estado actual está en el [README](../../../README.md) y lo que falta en [PENDIENTES](../../../docs/PENDIENTES.md).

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
| 11 | Registro tardío de framebuffers, armado y `enableAccelerator` | 08 §1–§3, 01 §3 7.10–7.13 | `kext/nvga_fam_fbreg_core.{c,h}` (núcleo), `kext/nvga_fam_fbreg.cpp` (kext) | sí; el registro espera a los campos de la familia (§11.6, H7), resuelto en §11.9 |
| 12 | `PerformanceStatistics` con datos del RM (temperatura, utilización, VRAM) | 09 §2 | `kext/nvga_fam_perf_core.{c,h}` (núcleo), `rm/nvga_fam_perf_rm.{c,h}` (lecturas RM), `kext/nvga_fam_perf.cpp` (kext) | sí (`nvga_gate.cpp`) |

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
- RM: el `XnuNvgRM` de la **misma función PCI** del acelerador (la spec describe en la referencia un "si no, el primero";
  en NVGA el probe ya exige el RM en la misma función, y el de otra GPU abriría otra tarjeta).
- Cliente: `rm->callPlatformFunction("nvgRmNewClient", false, task, (void *) kind, &uc, securityID)` (§8.1).
- Sondeo al arrancar: la misma llamada sin puntero de salida debe responder `kIOReturnBadArgument`; el resultado se
  publica en `nvga-rmc-rm` y `nvgak::rmc_available()` lo expone. No decide nada: cada apertura pregunta a NVGRM.
- Registro: las 16 primeras aperturas rechazadas van al log; todas se cuentan en `nvga-slots` y `nvga-selectors`.

**Estado real**: el NVGRM de este árbol (`kernel/xnu/kpi/nvxnu_userclient.cpp`) no atiende `nvgRmNewClient` y su
`XnuNvgRMT::start` exige `XnuNvgRM` como proveedor. Hasta que NVGRM añada §8.1, cada apertura RMT devuelve lo que
responda la llamada (`kIOReturnUnsupported` de la cadena de proveedores), nunca un éxito falso.

### 3.1 0.6.0: la puerta para procesos con sandbox (`NVGARMTClient`)

El 19.º K1 mostró `Sandbox: NotificationCenter deny(1) iokit-open-user-client XnuNvgRMT`. Los perfiles de sandbox
admiten los user clients de la familia IOAccel y sus subclases (NVGADevice y NVGASharedUserClient pasan), pero no
XnuNvgRMT. El sandbox mira la clase del cliente que se devuelve, así que no basta con devolver el XnuNvgRMT a través de
NVGA. Desde 0.6.0, una apertura RMT de NVGAccelerator (`NVGA_UC_RMT_KIND(k)`: 0x4e470100 es control y 0x4e470101 es
GPU) funciona así:

1. El XnuNvgRMT real se crea con `nvgRmNewClient` y queda bajo un portador, igual que antes (§3).
2. El que abre recibe un `NVGARMTClient`, que es un `IOAccelSharedUserClient2` solo por clase. No crea ni usa estado
   de la familia: start, stop, free y la terminación van a los de IOUserClient, y `connectClient` y
   `getTargetAndMethodForIndex` se rechazan.
3. `externalMethod` se reenvía tal cual al XnuNvgRMT. Sus selectores solo llevan escalares: caps, rm, index (el
   índice RMT del cliente interno) y map/unmap, que mapean en la task que creó el cliente, es decir, la del que abre.
   `clientClose` cierra el cliente interno una vez y termina el frontal. `free` cierra lo que quede abierto.

El RM es el mismo, solo cambia la puerta: no se traduce ni se responde nada en NVGA. Hace falta un NVGRM con #100
(`nvgRmNewClient`). Sin él la apertura devuelve lo que responda NVGRM (Unsupported), ioreg `nvga-rmc-rm` dice "sin
nvgRmNewClient" y el arranque no cambia. El build comprueba la vtable del frontal (`check-rmt.txt`).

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

### 6.3 0.6.1: conectado (21.º K1)

WindowServer pidió una superficie heredada en el 21.º y vio el NOT_YET. `NVGASurface::shapeSurface` ya hace lo de
§6.2. Lo llama `IOAccelLegacySurface::update_shape` (25G342 0x17cf4), que antes desengancha los búferes viejos de la
máscara y engancha un recurso nuevo y vacío por cada uno. Los offsets salen de esa función: búferes en +0x11c0 (13),
modo privado nuevo en el qword +0x11b0. Cada búfer recibe `initSurfaceBuffer(superficie, w, h, tamaño, pitch, 0)`. Si
pitch·h no cabe en 32 bits, no se trunca: se deja sin forma y queda NOT_YET. La ranura 307 devuelve 0, como dice la
spec, y ya no figura como NOT_YET.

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
del MacOSX11.3.sdk, solo para compilar. No se ha leído, buscado ni descargado código de la referencia ni de la referencia
(`driver de referencia`, `nvrm-accel.cpp`, `iofam/`, `re/`), ni se ha usado el Mac. De `propio/` solo se leyeron el
índice y los marcadores para decidir que ningún fragmento correspondía a estas piezas (§1).

### Decisión del integrador (ABI 1.4)

El bloque RMT pasa a `include/nvga_abi.h` como ABI 1.4: `NVGA_UC_RMT_KIND(k) = NVGA_UC_RMT_CTL + k` para
k 0..255 (`NVGA_UC_RMT_COUNT`); `NVGA_UC_RMT_CTL` y `NVGA_UC_RMT_GPU` no cambian. `NVGA_CAP_RMT` sigue sin
anunciarse en `NVGA_SEL_CAPS` (caps = 0 en A4) hasta que un arranque K1 valide una apertura RMT real con
`nvgRmNewClient` de NVGRM; `rmc_available()` es la condición necesaria, no suficiente.

## 11. Registro tardío de framebuffers, armado y `enableAccelerator` (spec 08 §1–§3)

Rama `claude/nvaccel-cr-fbreg`, sobre `claude/nvaccel-cr` (`bb3345a`, PR #92).

### 11.1 Qué se hizo

La familia busca framebuffers una sola vez, en `IOAccelDisplayMachine::start(pci)`, y NVGFramebuffer publica el suyo
después del `start` del acelerador: sin registro tardío la familia no crea nunca un display pipe para la pantalla de
NVGFB y WindowServer no usa transacciones.

| Fichero | Líneas | Qué |
|---|---|---|
| `kext/nvga_fam_fbreg_core.h` | 139 | API del núcleo: tabla de cabezas, estados, `struct nvga_fbreg_ops` (la familia detrás de punteros) |
| `kext/nvga_fam_fbreg_core.c` | 204 | §1.1 guardar por índice, §1.2 recorrido con sus paradas y vuelta atrás de la cuenta, §2 decisión y niveles 1–4 |
| `kext/nvga_fam_fbreg.cpp` | 430 | notificación, lock de registro, la familia (ranuras 267, 281–283), `enableAccelerator`, `nvga-fbreg` en ioreg |
| `host/test_nvga_fam_fbreg.c` | 459 | prueba de host sobre un modelo de la display machine (152/152) |
| `kext/nvga_fam.h` | +18 | entradas `nvgak::fbreg_*` |

**§1.1, publicación.** `addMatchingNotification(gIOFirstPublishNotification, serviceMatching("NVGFramebuffer"))`
(el `IOClass` de NVGFramebuffer, que es subclase de `IOFramebuffer`; los ya publicados llegan al instalarla). Índice =
`IOFBDependentIndex` (número, 0 si no hay). NVGFramebuffer F1 maneja una cabeza y no publica propiedad de cabeza
propia, así que hoy su framebuffer es la cabeza 0, la primaria. Índice ≥ 4 (`NVGA_MAX_HEADS`) → no se guarda ("sin
pipe"); ranura ocupada → se queda el primero; el mismo framebuffer otra vez → nada. Se guarda retenido y se marca
"publicada". Después de armar, una cabeza nueva solo se marca: su pipe llega al volver a escribir el nivel 3.

**§1.2, registro** (bajo el lock de registro), ranuras 0..3 en orden:

| Caso | Qué hace | Estado (`nvga-fbreg` → `status`) |
|---|---|---|
| sin display machine / sin cabeza 0 | nada | `no-machine` / `no-primary` |
| la cuenta no se puede leer | no se llama a `found_framebuffer` | `count-unknown` |
| ranura vacía | fin del recorrido (ninguna cabeza posterior coge el número de pipe de otra) | `done` |
| ya registrada | siguiente | — |
| `found_framebuffer` no sube la cuenta | parar; se volverá a ofrecer | `count-stuck` |
| sube otra cosa que +1 | parar; marcada registrada (no se ofrece dos veces) | `count-jump` |
| pipe NULL | escribir la cuenta anterior en el campo de la familia, releerla y parar; no queda registrada | `pipe-null` |
| pipe NULL y la cuenta no se puede escribir (o no se lee igual) | parar y **envenenar**: nada más se registra y NVGA no entrega más cambios de modo | `rollback-refused` |
| el pipe no maneja este framebuffer | parar; el pipe se conserva; registrada sin "con pipe" | `pipe-other-fb` |
| todo bien | bits "registrada" y "con pipe" | — |

La tabla de pipes o el framebuffer del pipe sin leer tras una llamada que sí contó también paran (`pipe-unknown`
envenena, porque un NULL no se podría ver; `pipe-fb-unknown` no).

**§2, armado.** Si la cuenta creció y no hay envenenamiento: `display_mode_will_change(0)` y
`display_mode_did_change(0)` de la display machine (ranuras 281 y 282) y "armado". Una vez por registro que hace crecer
la cuenta. `MetalPluginName`/`IOGLBundleName` (pasos 3–4) siguen siendo de A6: los publica root con `nvga_ctl metal on`
(`nvga_gate.cpp`); NVGA no retira `MetalPluginName` de su personality, así que no hay nada "guardado" que volver a
publicar al armar, y no se duplica esa publicación.

**§3, habilitación.** `IOGraphicsAccelerator2::enableAccelerator()` (por su símbolo, como `lock_busy` en
`nvga_surf.cpp`) en `start` (origen `start`) y en cada `NVGADisplayMachine::displayModeDidChange` (origen
`displayModeDidChange`). Se publican `nvga-enabled-from` (cadena) y `nvga-enable-count` (32 bits), los equivalentes
de `NVAccelEnabledFrom`/`NVAccelEnableCount`. Los cambios de modo que lleguen durante el `start` de la familia, antes de
`fbreg_start`, no se cuentan: el de `start` viene justo después.

### 11.2 Niveles: correspondencia con el armado de NVGA

Sin sysctl: la vía root que ya existe, `setProperties {"nvga-present": ...}` (A5, armado persistente de P8; root lo
comprueba `present_set_property` antes de mirar el diccionario).

| Nivel spec 08 §2 | NVGA | Qué hace |
|---|---|---|
| 1 | `{"nvga-present": {"fbreg": 1}}` | registrar pendientes; si la cuenta crece, armar |
| 2 | `{"nvga-present": {"fbreg": 2}}` | con cuenta 0, `IOAccelDisplayMachine::start(pci)` otra vez (ranura 267); si crece, armar |
| 3 | `{"nvga-present": true}` (`sudo nvga_ctl present on`, o `{"armed": true}`), o `{"fbreg": 3}` | el armado de NVGA es la compuerta de scanout (publica `IOAccelDisplayPipeCapabilities` y abre los flips); tras él, registrar pendientes; si nada nuevo, volver a entregar el cambio de modo |
| 4 | `{"nvga-present": {"fbreg": 4}}` | como 3: NVGA no tiene compuerta de apertura que abrir (D-A4; spec 04 §2, la apertura se rechaza por diseño) |

Lectura: `ioreg -r -c NVGAccelerator -l | grep -A30 nvga-fbreg` → `heads-published`, `heads-registered`,
`heads-piped` (bits por cabeza), `count-before`/`count-after` del último recorrido, `status`, `level`, `armed`,
`poisoned`, `machine`, `family-fields` y contadores (`publications`, `found-calls`, `rollbacks`, `arms`,
`redeliveries`…). `nvga_ctl flip` también arma, así que también ejecuta el nivel 3.

### 11.3 Locks

El lock de registro es el más externo de NVGA: se tiene durante `found_framebuffer`, el barrido y el cambio de modo,
que toman el lock de la familia por su cuenta (NVGA-A5 §4). Por eso nunca se toma con el lock de la familia tomado ni
desde una llamada de la familia; la notificación lo toma solo alrededor de la tabla. Orden: registro → `fam_lock` →
`kapi_lock` → `lock`. Nada de este paquete llama a NVGFramebuffer (el pipe nuevo pregunta por su tabla en su `init`, sin
locks, como siempre). `enableAccelerator` y el registro no toman ningún lock de NVGA desde `displayModeDidChange`.

### 11.4 Ganchos en ficheros de otros (un commit cada uno)

| Fichero | Commit | Gancho |
|---|---|---|
| `NVGAccelerator.cpp` | `80ec161` | `newDisplayMachine` pasa la máquina a `fbreg_machine` (retenida hasta `fbreg_stop`) |
| `nvga_gate.cpp` | `1a70d1d` | `start`: `fbreg_start` tras `registerService()` |
| `nvga_gate.cpp` | `d3f7f14` | `stop`: `fbreg_stop` tras `rmc_stop`, antes de `present_stop` |
| `nvga_present.cpp` | `a8c9a86` | include de `nvga_fam.h`; `displayModeDidChange` → `fbreg_enable("displayModeDidChange")` |
| `nvga_present.cpp` | `3a052e2` | final de `present_set_property`: armado → `fbreg_present_armed` (nivel 3) |
| `nvga_present.cpp` | `6050916` | `ps_set_dict`: clave `fbreg` → `fbreg_set_property` |

No se tocan `nvga_abi.h`, `src/nvga_core.*` ni `struct nvga_backend`.

### 11.5 Pruebas

| Prueba | Resultado |
|---|---|
| `host/test_nvga_fam_fbreg.c` (en `run_host.sh`, ASan/UBSan; la cabecera también como C++) | 152/152: publicación (índice 0, último, fuera de rango y 2^32, repetido, el mismo otra vez, primaria solo cabeza 0); aceptación 1 (un monitor, nivel 3: publicada = con pipe = 1, cuenta 1, armado, orden exacto de llamadas); aceptación 2 (segundo monitor tras armar: bit publicada en el acto, pipe con el siguiente nivel 3); aceptación 3 (pipe NULL: cuenta devuelta, releída, y el cambio de modo siguiente no ve ningún NULL; con cabezas ya registradas vuelve a 2, no a 0); vuelta atrás imposible o mentirosa (envenenado en los cuatro niveles, sin cambio de modo); parada en ranura vacía; cuenta desconocida (nunca `found_framebuffer`); cuenta que no sube, que salta, pipe de otro framebuffer, tabla o framebuffer del pipe desconocidos, cuenta perdida tras la llamada; nivel 2 (barrido solo con cuenta 0); niveles fuera de 1..4; sin máquina; un armado por crecimiento. El modelo comprueba en cada cambio de modo que no hay pipes NULL en la tabla |
| mutaciones del núcleo (no parar en la ranura vacía, no releer la cuenta, armar envenenado, aceptar saltos) | la prueba falla en cada una |
| `kext/host_check.sh` | PASS (el núcleo como C de kernel freestanding; `NVGAccelerator.cpp` con el gancho, vtables iguales) |
| `run_host.sh` entero | verde |
| Modo SDK (MacOSX11.3.sdk, `-mkernel -DKERNEL -nostdinc`, banderas de `build_kext.sh`, `-Wall -Werror`) | compilan `nvga_fam_fbreg.cpp` (también con los cuatro offsets definidos de prueba, para la rama con campos), `nvga_fam_fbreg_core.c`, `NVGAccelerator.cpp`, `nvga_gate.cpp` y el resto de unidades de A8; 0 instrucciones x87/SSE; `check_vtable_obj.py --obj NVGAccelerator.o` PASS; todos los `nvgak::fbreg_*` referenciados están definidos; `check_kpi.py` sobre la unión: nada nuevo fuera de KPI salvo símbolos propios y `enableAccelerator` (clase de la familia) |
| `nvga_present.cpp` | no se compila en la nube (necesita las cabeceras de NVKMS de ogkm): con una `nvkms-kapi.h` vacía da exactamente los mismos errores antes y después de los ganchos |

### 11.6 TODO y huecos

| Id | Hueco | Qué se hizo |
|---|---|---|
| H7 | spec 08 §1: la cuenta de framebuffers y la tabla de pipes de la display machine, y el framebuffer del pipe, son campos de IOAcceleratorFamily2, que no tiene dSYM: no están en `iofam2_25G342_fields.h` ni en `iofam2_25G342.h`; `getFramebufferCount()` no está en la tabla de ranuras y la spec no da su clase ni si es `const` | `TODO(spec 08 §1)` en `nvga_fam_fbreg.cpp`: con `NVGA_IOFAM_DM_FB_COUNT_OFF` (uint32), `NVGA_IOFAM_DM_PIPES_OFF` + `NVGA_IOFAM_DM_PIPES_N` (punteros) y `NVGA_IOFAM_PIPE_FB_OFF` (puntero), los cuatro, de una tabla [C] leída en el KC, el código lee y escribe (con `static_assert` de límites). Sin ellos la cuenta es "desconocida": **no se llama a `found_framebuffer` y no se escribe nada** (`status` = `count-unknown`, `family-fields` = `unknown`). Es lo que hay que añadir antes del K1 de este paquete **Resuelto (§11.9):** los cuatro salen del código de IOAcceleratorFamily2 del KDK (no del KC), con `tools/iofam_fields_asm.py`; en 25G342 y 24G517: cuenta `0x108`, tabla `0x88` × 16, framebuffer del pipe `0x98`. `family-fields` = `known` |
| H8 | spec 08 §3 nombra `IOGraphicsAccelerator2::enableAccelerator()` sin tipo de retorno ni `const` | se llama por `__ZN22IOGraphicsAccelerator217enableAcceleratorEv` y se ignora el resultado; la comprobación de `kmutil libraries` de `build_kext.sh` lo demuestra en el Mac [H hasta entonces] |
| H9 | spec 08 §2 pasos 3–4 publican Metal y GL al armar | decisión: siguen en A6 (root, `nvga_ctl metal on`); NVGA no guarda `MetalPluginName` de su personality. Si el integrador quiere publicarlo al armar, es un gancho en `nvga_gate.cpp` |
| H10 | la spec no dice qué hacer si un framebuffer guardado termina | la ranura lo mantiene retenido hasta `stop`; el pipe recibe `framebuffer_terminated` de la familia como siempre |
| H11 | multi-GPU (spec 01 §6, secundario): la notificación no comprueba que el NVGFramebuffer sea de la misma GPU | una GPU en esta máquina; anotado |
| H12 | spec 08 §1.3 arma si la cuenta creció, también tras un salto de más de 1 | se sigue la spec al pie de la letra (`count-jump` arma) |
| H13 | nivel 2: la spec pide volver a ejecutar `IOAccelDisplayMachine::start(pci)` sobre una máquina ya arrancada | se hace tal cual, solo con la cuenta conocida y a 0 |
| H14 | visto al resolver H7: `found_framebuffer` no crea pipe si la cuenta es ≥ un dword de la configuración del acelerador (`[acelerador + 0xcb0]`, `IOAccelConfig+0x28`), que `IOGraphicsAccelerator2::initializeConfigStructure` pone a 1 y NVGA no cambia | abierto: con un monitor no importa (cuenta 0 → 1); una segunda cabeza acabaría en `count-stuck` (sin escribir nada) mientras ese valor sea 1. Subirlo es una decisión de la configuración del acelerador, no de este paquete |

### 11.7 Pruebas de aceptación de la spec 08 que quedan para un K1

Requisito previo: H7 resuelto (si no, `nvga-fbreg` dirá `count-unknown` y solo se verá `nvga-enable-count`). H7 está
resuelto para 25G342 (§11.9): `family-fields` debe decir `known`.

1. Arranque con un monitor (`nvga=1 nvgaccel=1 nvgfb=1`): antes del login `nvga-fbreg` muestra `heads-published` = 1,
   `heads-piped` = 0, `machine` = true; `nvga-enabled-from` = `start`. Tras `sudo nvga_ctl present on` (nivel 3):
   `heads-registered` = `heads-piped` = 1, `count-after` = 1, `armed` = true, `nvga-enable-count` ≥ 2 con
   `nvga-enabled-from` = `displayModeDidChange`; tras cerrar sesión y volver a entrar, `pipe-transactions` de
   `nvga-present` crece (WindowServer por el pipe de NVGA).
2. Segundo monitor después del armado (cuando NVGFramebuffer maneje dos cabezas): su bit en `heads-published` al
   conectarlo; su bit en `heads-piped` tras `sudo nvga_ctl present on` otra vez; compuesto tras reiniciar WindowServer.
3. Pipe NULL forzado (un `newDisplayPipe` de prueba que devuelva NULL, solo en una build de diagnóstico): `status` =
   `pipe-null`, `rollbacks` = 1, `count-after` = `count-before`, y ningún pánico en el siguiente cambio de modo.
4. `{"nvga-present": {"fbreg": 2}}` con cuenta 0: `rescans` = 1; `{"fbreg": 5}` → `kIOReturnBadArgument`.

Las pruebas 4–12 de la spec 08 son de la ruta de copia, los flips y `shapeSurface` (P7, A5, §5–§6).

### 11.8 Procedencia

Escrito a partir de: (a) la especificación de la sala limpia, `nvaccel-sala-limpia/spec/` 00, 01 (§3, paso 7.13; §8;
§10) y 08 §1–§3 (con 04 §2 y §4 para las compuertas); (b) el código y los documentos de xnu-nvg de esta rama
(`kernel/accel`: README, NVGA-A5, A6, A8, `nvga_present.cpp`, `nvga_gate.cpp`, la capa generada y sus campos) y
NVGFramebuffer de la rama `main` de este repositorio (`kernel/nvgfb/src/NVGFramebuffer.cpp` y su `Info.plist.in`, para
la clase publicada y sus propiedades); (c) las cabeceras públicas de Kernel.framework del MacOSX11.3.sdk, para compilar
y para `kIOFBDependentIndexKey`. No se ha leído, buscado ni descargado código de la referencia ni de la referencia
(`the reference driver`, `nvrm-accel.cpp`, `iofam/`, `re/`, ni `kernel/accel/reuse/`), ni se ha usado el Mac.

### 11.9 H7 resuelto: los campos de la familia, desde su código

Rama `claude/nvaccel-cr-fbreg`. Fuente: el binario sin strip de IOAcceleratorFamily2 de los KDK de 25G342 (487.4.4,
SHA-256 `da76e6bc…358f`) y 24G517 (485, `9fa2cbc1…0f40`), ya extraídos (NVGA-A7 §3), desensamblado con `llvm-objdump`.
El método y la herramienta están en NVGA-A7 §12. Resultado, igual en las dos builds:

| Macro | Valor | Qué es |
|---|---|---|
| `NVGA_IOFAM_DM_FB_COUNT_OFF` | `0x108` | `uint32_t` de IOAccelDisplayMachine: la cuenta de framebuffers |
| `NVGA_IOFAM_DM_PIPES_OFF` | `0x88` | `IOAccelDisplayPipe *[16]` de IOAccelDisplayMachine: la tabla de pipes, justo después de IOService |
| `NVGA_IOFAM_DM_PIPES_N` | 16 | de `0x88` a la cuenta (`0x108`), sin otro campo en medio |
| `NVGA_IOFAM_PIPE_FB_OFF` | `0x98` | `IOFramebuffer *` de IOAccelDisplayPipe |

Todo cae en la parte propia de cada clase: IOAccelDisplayMachine mide `0x178` e IOAccelDisplayPipe `0x318`, y las dos
empiezan tras IOService (`0x88`).

**Evidencia** (direcciones del binario del KDK, 25G342 / 24G517; la lista completa está en `family_fields` de cada
tabla):

| Campo | Función | Dirección | Instrucción | Uso |
|---|---|---|---|---|
| cuenta | `IOAccelDisplayMachine::getFramebufferCount() const` | `0xde92` / `0xe1ec` | `mov eax, dword ptr [rdi + 0x108]` | la devuelve (toda la función) |
| cuenta | `IOAccelDisplayMachine::found_framebuffer(IOFramebuffer*)` | `0xe055` / `0xe3af` | `mov ecx, dword ptr [rbx + 0x108]` | índice del pipe nuevo |
| cuenta | ídem | `0xe06f` / `0xe3c9` | `inc dword ptr [rbx + 0x108]` | +1 tras guardar el pipe |
| cuenta | ídem | `0xe02b` / `0xe385` | `mov edx, dword ptr [rbx + 0x108]` | límite de la búsqueda del framebuffer |
| cuenta | `IOAccelDisplayMachine::display_mode_will_change(unsigned)` | `0xe155` / `0xe4af` | `mov eax, dword ptr [rbx + 0x108]` | límite del recorrido de los pipes |
| cuenta | `IOAccelDisplayMachine::display_mode_did_change(unsigned)` | `0xe356` / `0xe6b0` | `mov eax, dword ptr [r14 + 0x108]` | ídem |
| cuenta | `IOAccelLegacyDisplayMachine::found_framebuffer`, `display_mode_will_change`, `display_mode_did_change` | `0x823`, `0x91c`, `0xbef` / `0xb4f`, `0xc48`, `0xf1b` | `mov eax, dword ptr [… + 0x108]` | ídem |
| tabla | `IOAccelDisplayMachine::found_framebuffer` | `0xe04f` / `0xe3a9` | `call qword ptr [rax + 0x908]` | ranura 289 del acelerador (`[this + 0x128]`): `createDisplayPipe` |
| tabla | ídem | `0xe05b` / `0xe3b5` | `mov qword ptr [rbx + 8*rcx + 0x88], rax` | guarda el pipe nuevo en `tabla[cuenta]` |
| tabla | ídem | `0xe016` / `0xe370` | `mov rdi, qword ptr [rbx + 8*r15 + 0x88]` | `IOAccelDisplayPipe::getFramebuffer(tabla[i])` |
| tabla | `display_mode_will_change` | `0xe14c` / `0xe4a6` | `call qword ptr [rax + 0x868]` | `tabla[i]->displayModeWillChange()` (ranura 269 del pipe) |
| tabla | `display_mode_did_change` | `0xe34d` / `0xe6a7` | `call qword ptr [rax + 0x870]` | `tabla[i]->displayModeDidChange()` (270) |
| tabla | `framebuffer_will_power_off`, `framebuffer_did_power_on`, `framebuffer_terminated` | `0xe7ed`, `0xe893`, `0xe939` / `0xeb47`, `0xebed`, `0xec93` | `call qword ptr [rax + 0x978/0x980/0x988]` | ranuras 303, 304, 305 del pipe |
| longitud | los 39 métodos de IOAccelDisplayMachine e IOAccelLegacyDisplayMachine | — | — | ningún acceso a `this` entre `0x88` y `0x108` salvo `tabla[i]`; el primer campo tras la tabla es la cuenta: (`0x108` − `0x88`) / 8 = 16 |
| longitud | `IOAccelLegacyDisplayMachine::found_framebuffer` | `0x7fe`, `0x80e` / `0xb2a`, `0xb3a` | `mov rdi, [rbx + 8*r12 + 0x88]` … `mov [rbx + 8*r12 + 0x178], rax` | copia `tabla[i]` (como IOAccelLegacyDisplayPipe) a una tabla suya que va de `sizeof(IOAccelDisplayMachine)` = `0x178` a `sizeof(IOAccelLegacyDisplayMachine)` = `0x1f8` sin otro campo: 16 entradas |
| framebuffer | `IOAccelDisplayPipe::getFramebuffer() const` | `0x4a124` / `0x4a5f6` | `mov rax, qword ptr [rdi + 0x98]` | lo devuelve (toda la función) |
| framebuffer | `IOAccelDisplayPipe::init(IOGraphicsAccelerator2*, IOAccelDisplayMachine*, IOFramebuffer*, unsigned)` | `0x493d7` / `0x498a7` | `mov qword ptr [rbx + 0x98], r15` | guarda su argumento `IOFramebuffer *` (`rcx`) |
| framebuffer | `IOAccelDisplayMachine::found_framebuffer` | `0xe023` / `0xe37d` | `cmp r14, rax` / `cmp rax, r14` | compara `getFramebuffer(tabla[i])` con su argumento `IOFramebuffer *` |

**Lo que el código de la familia confirma de la spec 08 §1.2.** `found_framebuffer` guarda el resultado de
`createDisplayPipe` sin comprobarlo e incrementa la cuenta igualmente (no hay salto entre `0xe04f` y `0xe06f`): un pipe
NULL queda en la tabla, como dice la spec. Si el framebuffer ya tiene pipe, devuelve sin tocar la cuenta
(`count-stuck` en NVGA). La versión de IOAccelLegacyDisplayMachine, la que usa NVGADisplayMachine, copia después cada
`tabla[i]` a su tabla espejo con `safeMetaCast` a IOAccelLegacyDisplayPipe y entra en un camino `.cold` (pánico) si
el resultado no es el mismo puntero: NULL pasa (el cast de NULL es NULL), y NVGADisplayPipe es IOAccelLegacyDisplayPipe.
La vuelta atrás de NVGA solo escribe la cuenta; la entrada espejo NULL que queda en `0x178 + 8·n` está fuera de la
cuenta, como la de la tabla base, y ningún recorrido la lee. El límite que comprueba `found_framebuffer` antes de crear
el pipe no es la longitud de la tabla, sino la configuración del acelerador (H14).

**Cambios:**

| Fichero | Qué |
|---|---|
| `tools/iofam_fields_asm.py` | nuevo: la herramienta (NVGA-A7 §12) |
| `interop/iofam2-25G342-kdk.json`, `interop/iofam2-24G517.json` | clave nueva `family_fields` al final; el resto, byte a byte igual |
| `tools/gen_fields_header.py` | emite `NVGA_IOFAM_FAMILY_FIELD_ROWS` y las cuatro macros |
| `kext/gen/iofam2_25G342_fields.h`, `kext/gen/iofam2_24G517_fields.h` | regeneradas (`kext/gen/iofam2_25G342.h` no cambia) |
| `tools/compare_tables.py` | compara `family_fields` cuando las dos tablas lo tienen |
| `tools/kdk_fetch.sh` | ejecuta la herramienta tras `kdk_contract.py` |
| `kext/host_check.sh` | cabeceras al día, las cuatro macros en las dos builds, filas dentro de su clase (con el `sizeof` de la cabecera de vtables) y sin solape |
| `kext/nvga_fam_fbreg.cpp` | incluye `gen/iofam2_25G342_fields.h` (con `static_assert` de que es la build de `nvga_env.h`) y añade `static_assert` de que cada campo está en la parte propia de IOAccelDisplayMachine/IOAccelDisplayPipe y que la tabla y la cuenta no se solapan. Las validaciones de antes siguen; la rama sin campos (nada se escribe) sigue para una build sin `family_fields` |

**Pruebas (en la nube, 2026-12-05):** `kext/host_check.sh` PASS (con los pasos nuevos; cambiar `NVGA_IOFAM_DM_PIPES_N`
en una cabecera lo hace fallar); `host/run_host.sh` PASS (`nvga_fam_fbreg` 152/152); modo SDK (MacOSX11.3.sdk, banderas
de `build_kext.sh`, `-Wall -Werror`): compilan `nvga_fam_fbreg.cpp` y las demás unidades C++ y C de A8 y del kext que
compilan sin el árbol de NVIDIA; en `nvga_fam_fbreg.o` las lecturas y escrituras son `[rdi + 0x108]` y
`[rdi + 8*rax + 0x88]`, sin instrucciones x87/SSE, y la cadena de `family-fields` es `known`; la sonda y
`check_vtable_obj.py --obj NVGAccelerator.o` dan PASS. `kdk_contract.py` + `iofam_fields_asm.py --write` sobre los KDK
extraídos reproducen byte a byte las dos tablas. Falta, como siempre, el K1 (§11.7).

**Procedencia de H7:** solo los binarios de Apple de los KDK (IOAcceleratorFamily2, y las tablas de vtables y tamaños
ya hechas desde ellos) y el código de xnu-nvg. Ningún offset viene de la referencia, de la referencia ni de memoria; no se ha
leído nada de ellos.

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
la referencia ni de la referencia (`driver de referencia`, `nvrm-accel.cpp`) por ninguna vía, ni se ha usado el Mac. La única pieza
que no sale de la spec ni de NVIDIA son los nombres `vramUsedBytes`/`vramFreeBytes` (§12.1, T4). Todo lo nuevo es
Apache-2.0, con `SPDX-License-Identifier` y línea de procedencia en cada fichero.
