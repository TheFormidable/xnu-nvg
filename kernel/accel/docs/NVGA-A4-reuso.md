# NVGA: reutilización de nuestro código del NVAccel de la referencia

> **Nota (22-dic-2026):** Documento de diseño de principios de diciembre: explica por qué está hecho así, pero sus frases sobre lo que falta o no se ha probado ya no valen. El estado actual está en el [README](../../../README.md) y lo que falta en [PENDIENTES](../../../docs/PENDIENTES.md).

Isaac (2026-12-05 00:06Z) pidió reutilizar directamente el código que él y Claude añadieron a la referencia
(the reference driver, `kexts/NVRM/accel/`). El código original de reference driver queda solo como referencia.

Reparto acordado con el hilo "Arrancar escritorio acelerado y juego Metal":

- NVGAccelerator toma todo lo nuestro de `kexts/NVRM/accel/` (este documento).
- NVGMetal toma todo lo nuestro de `plugin/`.

"Nuestro" es lo que `git blame` atribuye a Claude o TheFormidable en el clon completo. Donde el lado de usuario depende
del ABI de NVGA (`NVGA_SEL_HOLD`, `NVGA_HOLD_ARM_FD`, `SURF_EXPORT` por plano), NVGMetal se adapta al ABI de NVGA y no al
de la referencia.

## Inventario

Alcance: driver de referencia en a1850570, comparada con la v3.1 de la referencia (900470d4). En `kexts/NVRM/accel/` hay 34
commits de Claude, que tocan 7 ficheros con +1724/−63 líneas; casi todo el cambio está en `nvrm-accel.cpp`. Son nuevas
cinco cabeceras: `nvaccel_layout.h`, `nvaccel_pageoff_recheck.h`, `nvaccel_plane_range.h`, `nvaccel_surf_keep.h` y
`nvaccel_lock_owner.h`, que es la de la referencia con nuestro pin añadido. Las dos cabeceras puras mencionadas aquí ya no son
dependencias de producción: page-off tiene una implementación local en `kext/nvga_copy_timeline.h`; rangos de planos
permanece como oráculo de pruebas y la ruta real está en `src/nvga_core.c`.

| Pieza (commits de la referencia) | Qué hace | Dónde va en NVGA | Estado |
|---|---|---|---|
| Page-off sin el lock del acelerador (b0ca9898, 4ceafd7d, b4fa8a5f, 26d49f94, 6640ca88, 6c5d0e1a; `nvaccel_pageoff_recheck.h`) | Espera a la GPU con el lock de la familia suelto. Al recuperarlo, decide con el bit de validez de la familia y las copias numeradas si su copia sigue haciendo falta. | Incremento 2b, `NVGAResource::pageoff` (ranuras 56/57). La espera es por los holds de NVGA (`nvga_ready`), no por la fence de NVRM. | **Reescrita localmente** en `kext/nvga_copy_timeline.h`; el kext y `host/test_pageoff_timeline.c` comparten los tickets monotónicos. La prueba enumera órdenes cortos y el runner la ejecuta con ASan/UBSan. La cabecera de la referencia fue retirada. |
| Dueño del lock con pin (589843f9 sobre 384345c0 de la referencia) | `acceleratorDidLock`/`WillUnlock` anotan qué hilo tiene el lock. Solo se suelta para esperar si el hilo actual lo tiene a profundidad 1 y no lo ha fijado (pin). | 2b: ranuras 266/267 de NVGA. El user client propio de NVGA fija el lock, porque lee el núcleo después de la llamada. | Pendiente. La base es de la referencia, así que sirve de referencia: la versión de NVGA se escribe con las mismas reglas, pin incluido, que es nuestro. |
| Copia sin el lock (a1850570, 3.0.20) | El copy engine lee la VRAM a un búfer propio con el lock suelto. Con el lock de vuelta comprueba, copia a la superficie, pone el bit de validez y cierra la copia. Cualquier cambio de recurso, superficie, VRAM o marca descarta el búfer. | 2b + D-A12, cuando el page-off de NVGA pase al copy engine. Ahora NVGA copia por BAR1 bajo el lock. | Pendiente (depende del copy engine). Misma estructura en dos fases. |
| Espera por la surface fence (1d1a5b84, 75961603, 12a30610, e4bb6b1e, 58aac7cb) | Flips, frames copiados y page-offs esperan las escrituras de GPU de WindowServer mediante la fence de NVRM, con cota de 2 s sin el lock y 100 ms con él. | La sustituyen los holds de NVGA (`NVGA_SEL_HOLD`, incremento 2a de A4). Las cotas pasan a 2b: hasta 2 s sin el lock y 100 ms con él. El límite de hold armado (10 s) sigue siendo el de "GPU colgada". | Holds hechos en 2a. Cotas en 2b. |
| Solo WindowServer con cuenta de sistema retrasa al compositor (bddb4d0a) | Los holds que retrasan a WindowServer solo se aceptan de WindowServer con uid < 500. | Regla sobre los holds de NVGA que retrasan al compositor. | NVGMetal la quiere para F4 (00:10Z): se añade con A5/A6. |
| Superficies de dos planos (218d0037, 9787dddb, 8dfb2a3b, 6c5d0e1a; `nvaccel_plane_range.h`) | Cada plano tiene su VRAM y su bit de validez, y su page-off copia solo al rango de bytes de ese plano. Se rechazan un rango aplicado a otra superficie y dos planos que compartan palabras de validez. | 2b. NVGA lee el rango de los getters de IOSurface (la referencia no podía), así que el llamante solo nombra el plano. El `size` con rango del ABI sigue siendo un subrango dentro del plano, comprobado por el núcleo. | El kext implementa sus comprobaciones de plano/rango en `src/nvga_core.c`. `host/reuse/test_plane_range.c` sigue siendo una prueba de referencia del algoritmo de la referencia; no se incluye ni enlaza en producción. |
| Nombre del bloque concedido y `MOVED` (1c33b36e; `nvaccel_surf_keep.h`) | Un grant nombra su bloque; una marca para otro bloque se rechaza. | Ya está en el núcleo de NVGA desde A0 (`block`, `NVGA_ST_MOVED`). | No se importa: duplicaría el núcleo. |
| Staging detrás de un mapper DMA (f4ed5581, 2c87d14a, 27142814) | Detrás de un IOMMU, el copy engine copia solo a través de un búfer mapeado, nunca de las páginas propias de la superficie. | D-A12 (copy engine). En este hackintosh se espera modo 0 (sin mapper), pendiente de medir. | Pendiente, con el copy engine. |
| Guardia de layout (567555d4, 291404e9, 77177198, b99af8af; `nvaccel_layout.h` + `nvrm_layout.h`) | Antes de `probe`, compara el tamaño de cada clase de la familia con `OSMetaClass::getClassSize` y la longitud de las vtables. Solo un tamaño distinto rechaza. | `probe` de NVGA: la capa generada de NVGA es solo de 25G342, así que en otra compilación debe declinar en vez de arrancar. | Pendiente (siguiente incremento). |
| Quedarse cargado tras arrancar (b03ad413) | `OSKextRetainKextWithLoadTag` en el primer arranque, porque sysctls, timers y notificadores apuntan dentro del kext. | `start` de NVGA (tiene un timer de publicación y, desde A5, flips). | Pendiente, pequeño. |
| Zink como OpenGL (84ac9b66, acfd65c6) | En macOS 15.5+, el acelerador publica `IOGLBundleName = NVKZinkGLDriver` (Zink sobre NVK); `nvzink=0` deja el OpenGL de Apple sobre Metal. | A6, la publicación de NVGA. En xnu-nvg, Zink correría sobre el ICD propietario de NVIDIA, no sobre NVK. Qué bundle y cuándo se decide con NVGMetal. | Pendiente (A6). |
| Contadores de espera del lock (78764c1b) | Cuentan y miden las marcas y grants que encuentran el lock tomado. | `nvga-selectors`/`nvga-slots`: los mismos tres contadores en el user client de NVGA. | Pendiente, pequeño. |
| Enlace para 10.12–10.14 (65556a12), búsqueda de NVRM (5c9f3475, c575356d) | Versiones antiguas de macOS y localizar NVRM.kext. | No aplican: NVGA es solo de 25G342 y habla con NVGRM mediante `nvgRmPointers`. | No aplica. |

## Licencia

`referencia/nvaccel_pageoff_recheck.h` se eliminó después de sustituir su uso en el kext y su prueba por código local Apache-2.0.
`reuse/nvaccel_plane_range.h` solo permanece para el test de referencia y no se incluye en las unidades del kext. Los
archivos restantes de `referencia/` son referencias o fixtures de validación; el inventario de includes de `kext/` confirma
que no se enlaza la cabecera de la referencia `nvaccel_lock_owner.h` en producción.
