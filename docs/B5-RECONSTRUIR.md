# B5: reconstruir el dispositivo tras una pérdida (M1, R2)

> **Estado:** validada con fallo provocado en una app y en el escritorio (reinicio35, 26-dic). Lo que sigue a «Medido en la GPU»
> es el diario de cómo se llegó: los «sin validar» de cada apartado son de su fecha. No se ha repetido en macOS 26.

Decisión de Isaac (15-dic): tras un Xid, NVGMetal hace un VkDevice nuevo y rehace sus objetos en sitio; la app
conserva sus MTLBuffer/MTLTexture y sus direcciones GPU. Va por defecto en las apps
desde el 19-dic (ee2e803) y desde el 26-dic también en WindowServer (`nvg_recover_wanted`), tras validarlo allí en
reinicio35. `xnvg ajustes recuperacion no` (`NVG_RECOVER=0` en `/Users/Shared/xnu-nvg/env.txt`) lo apaga; el escritorio
lo toma al reiniciar el Mac. Los paquetes hasta reinicio35 aún piden `NVG_RECOVER=1` para WindowServer.
El driver de referencia reconstruye el canal dentro de su propio driver; nosotros no tocamos el Vulkan de NVIDIA,
así que se rehace por encima.

## Medido en la GPU (RTX 5050, `metal/core/tools/recover_probe.c`, safe7: 0 FAIL, 0 Xid)
- `bufferDeviceAddressCaptureReplay` = 1; memoria y buffers exportables como OPAQUE_FD.
- Un VkDevice nuevo importa la memoria en las MISMAS direcciones GPU; bytes de CPU y de GPU (device-local) intactos.
- La dirección de CPU vieja de la app vuelve a ver las mismas páginas: `nvg_runtime_rebuild` → `cpu_rebind`
  (fachada `nvg_vfd_cpu_rebind`: alias en la reserva retirada o en el hueco libre; nunca encima de otra cosa).
- Orden obligatorio: exportar fds → destruir el dispositivo viejo ENTERO (comparte cliente RM y VASPACE con el
  nuevo; si no, el VA fijo da 0x1a) → dispositivo nuevo → importar → `cpu_rebind`.

## Etapas
| Etapa | Qué | Estado |
|---|---|---|
| C1 | Modo recover: memoria del asignador exportable + capture replay, tabla `rmem` (clave = primer handle → handle vivo, `nvg_dev_memory`), buffers con captura | hecho (nube) |
| C2 | `nvg_device_rebuild`: puerta (sin command buffers abiertos, `can` de cada paquete), fds, destruir viejo, dispositivo nuevo, reimportar `rmem`, buffers, chunks, kernels (variantes se rehacen al usarse), pq/cq con timelines que siguen | hecho (nube, test_device) |
| P sync | Eventos/contadores rehechos en su valor; evento compartido con otro proceso ⇒ sigue perdido | hecho (test_sync) |
| P texturas | Imágenes propias rehechas sobre la memoria importada (vistas, texel, lineales sobre buffer); importes ⇒ su dueño (`nvg_tex_rebind`); paginador activo ⇒ rechazo | hecho (test_textures) |
| P samplers/heap | Samplers con el mismo índice; heap set 2 rehecho con los mismos índices (libres con placeholders); buffers sin copia de la app importados otra vez (25-dic, ver abajo) | hecho (test_textures) |
| P render | Pipelines registradas (variantes se rehacen en el siguiente draw), pools de segmentos y consultas de CB retenidos | hecho (test_render, también NVG_MESH=1) |
| P present | Planos IOSurface reimportados (nueva concesión NVGA, misma reserva), imagen exacta rehecha; ruta de copia rehecha; cachés y páginas de la ruta CPU sueltas; buffer de la app sobre un plano ⇒ rechazo | hecho (test_present, memoria NVGA en 2.º dispositivo) |
| P rt | Estructuras de aceleración vivas ⇒ rechazo (builds del dispositivo perdido); pools de CB retenidos | hecho (test_rt) |
| F1 | Frontal: `nvgRecoverIfLost` al crear cada command buffer → `nvg_frontal_recover` (rebuild + `nvg_s3_ctx_rebind`); NGX arrancado ⇒ rechazo | hecho (bundle compilado en el Mac, NVGMETAL_BUILD PASS) |
| G0 | GPU sin Xid: `metal/core/tools/rebuild_core_probe.c` (`nvg_device_mark_lost` + rebuild en el driver real) | **validado 16-dic r5** (bf38cb9, RTX 5050): 22/0, dos reconstrucciones, mismas direcciones GPU y puntero CPU, bytes Shared/Private y texels conservados, 0 REFUSED, 0 Xid. Lecciones: perfil heap 0x9001000 (e1aa640); import SIN VkExportMemoryAllocateInfo (con él NVIDIA crea memoria nueva en la VA); el import no es re-exportable ⇒ se guarda el primer fd; los fd del ICD son de la tabla de la fachada ⇒ `fd_dup`/`fd_close` de `nvg_rebuild_entry` |
| G1 | GPU: Xid real (`recover_probe --fault`) y app Metal real | **`--fault` PASS 17-dic** (K1 reinicio2-usb, `k1-results/b6-g1-20261217`): Xid 109 solo en la sonda, dispositivo rehecho con las mismas direcciones GPU y CPU, bytes conservados, WindowServer mismo PID. App Metal real: sonda `nvgmetal_recover` + `tools/pruebas/recuperacion-app.sh` preparadas el 25-dic (en seco PASS 6/6 en la tarjeta); **la pasada con fallo real va en reinicio32**, antes de la de WindowServer |

Notas: las imágenes ligadas a memoria exportada necesitan `VkExternalMemoryImageCreateInfo` (VUID 02728).
Un buffer sobre memoria importada (IOSurface, puntero host) no es reconstruible por el núcleo: lo rehace su dueño.
Compuerta (24-dic, `NVG_GATE`): mientras se rehace el dispositivo, crear o liberar buffers, texturas, samplers,
heaps, eventos, contadores, kernels y planos desde otro hilo espera (con tope; nunca cuelga). Antes, un hilo que
creaba recursos durante la reconstrucción caía (reproducido en `test_device` con ocho reconstrucciones seguidas).
No validado físicamente.

## Revisión del 25-dic (antes de repetir la prueba en WindowServer)
Errores encontrados leyendo el camino completo; arreglados, con prueba en la nube. En la tarjeta (RTX 5050, reinicio26, runtime sin instalar, sin fallo provocado, `k1-results/b5-hold-20261225`): `rebuild_core_probe --no-hold` reproduce el fallo (3 y 4 punteros de 4 movidos, `cpu_rebind` 16) y con `cpu_hold` pasa 28/28 en dos reconstrucciones, 0 Xid. **En WindowServer y con un fallo real, sin validar físicamente**:
- **Punteros de CPU.** Entre liberar la memoria vieja y `cpu_rebind`, el rango de CPU viejo era un hueco libre. Los mapeos
  del dispositivo nuevo, otro hilo, o el mapeo nuevo de *otra* memoria de la app podían caer en él: `cpu_rebind` daba 16 y
  el núcleo movía sus punteros en silencio, pero el `contents` que la app guardó quedaba sobre páginas de otro buffer.
  Con memorias liberadas y vueltas a pedir (cualquier proceso con horas de uso; la tabla `rmem` quita por intercambio)
  pasa sin necesidad de otro hilo. Las sondas validadas eran procesos recién arrancados con 2 o 3 memorias. Arreglo:
  `cpu_hold` (fachada `nvg_vfd_cpu_hold`, `nvg_rebuild_entry.cpu_hold`): cada rango se reserva nada más liberarse y solo
  el rebind lo sustituye. Prueba: `test_device` (sin la reserva, 2 de 3 rangos ocupados y punteros movidos; con ella,
  8 reservas y 8 rebinds en dos reconstrucciones), `native/tests/test_cpu_hold.c` (Linux y, con el alias real, macOS en CI).
- **Segunda reconstrucción.** El alias que dejaba la primera seguía mapeado en la dirección vieja y el rebind sin
  sobrescribir daba 16. Ahora la reserva lo sustituye en sitio (`alias=1`), y el alias se quita al liberar su memoria
  (`cpu_unbind`; antes se quedaba para siempre).
- **Carrera de la compuerta.** Un command buffer creado entre la comprobación de «ninguno grabando» y el cierre de la
  compuerta grababa sobre el dispositivo que se destruía. Se vuelve a mirar con la compuerta cerrada.
- **Copias de textura por CPU, cambio de valor de un evento, lectura de contadores y destrucción de pipelines** pasan por
  la compuerta enteras (antes solo crear y liberar).
- **La prueba ya no deja la pantalla en negro por un rechazo conocido.** `nvg_device_rebuild_check` /
  `nvg_frontal_recover_check` dicen, sin tocar nada, si el dispositivo se reconstruiría; el fallo a petición no se
  provoca si no (`fault test not run: ...`) y `recuperacion.sh probar` lo dice (`RECUPERACION NO PROBADA`, salida 3).
- Si aun así una memoria cambia de dirección, queda en el log (`could not stay at their address`) y el guion da
  `RECUPERACION A MEDIAS`.

Riesgos que quedan, sin arreglo (no se pueden cerrar sin la tarjeta o sin rediseño):
- No sabemos si WindowServer tiene algo que rechaza la reconstrucción: buffers sin copia de la app vivos, un evento
  compartido con otro proceso, un buffer sobre un plano de IOSurface, o haber llenado la tarjeta (`recover_off`, que no
  se levanta). La comprobación previa lo dirá sin provocar el fallo.
- El disparo es al crear un command buffer y se rechaza si otro hilo graba uno en ese instante; se reintenta en el
  siguiente. Tras la pérdida WindowServer creó ráfagas a los 0, 4, 30 y 32 s y el vigilante lo mató a los 32 s.
- Durante la reconstrucción (destruir y crear el dispositivo, décimas de segundo) las direcciones de CPU viejas están
  reservadas sin acceso: un hilo de la app que escriba en `contents` en ese rato falla. Antes era un hueco libre.
- Detectar la pérdida tarda unos 12 s (el RM agota su espera) con la pantalla parada; no depende de nosotros.
- Validado en la tarjeta solo con sondas de un hilo. Sin fallo provocado se puede repetir con
  `metal/core/tools/rebuild_core_probe.c` (ahora con memorias liberadas y vueltas a pedir; `--no-hold` enseña el fallo).

## Prueba en WindowServer del 25-dic (reinicio27) y buffers sin copia
Isaac lanzó `recuperacion.sh probar` con `NVG_RECOVER=1` leído por WindowServer. La comprobación previa no provocó el
fallo y la pantalla siguió igual: «411 no-copy buffers over host pages». Texturas, render, sincronización y pantalla
pasaron su comprobación; ese era el único rechazo que se vio (la comprobación paraba en el primero; ahora dice todos).
Son las páginas de las apps que el escritorio usa sin copiar (`newBufferWithBytesNoCopy`, `newTextureWithBytesNoCopy`:
el contenido de las ventanas). Antes cualquier buffer así vivo rechazaba la reconstrucción.

Ahora (`metal/core/nvg_args.c`, «B5: the app's no-copy buffers on a rebuilt device»):
- Las páginas son de la app y no se mueven: solo se pierden su importación y el buffer. `detach` libera cada
  importación, `attach` importa las mismas páginas y rehace el buffer, y `finish` hace que el paquete de texturas rehaga
  las imágenes que estaban sobre una importación (`nvg_tex_rebind_memory`).
- Dirección de GPU: en modo recover la importación y el buffer se piden con capture replay; si el driver lo acepta para
  páginas de host, la dirección se conserva. Si lo rechaza (se pregunta una vez por proceso) o con
  `NVG_NOCOPY_REPLAY=0`, se importa como antes y la dirección cambia al reconstruir: nada del dispositivo la guarda
  (los enlaces se escriben por command buffer), así que solo importa para una dirección que alguien conserva
  (`gpuAddress` leído por la app, un argument buffer, un indirect command buffer: `address_named`). Solo ese caso,
  sin capture replay, sigue rechazando la reconstrucción.
- Crear y soltar buffers sin copia pasa por la compuerta.
- En la nube: `test_textures` 767/0 (buffer sin copia, textura sobre otra importación, dos reconstrucciones, lo que la
  app escribe después de la pérdida) y `rebuild_core_probe` 30/0.
- **En la tarjeta (RTX 5050, reinicio27, runtime instalado, sin fallo provocado, `k1-results/b5-nocopy-20261225`)**:
  `rebuild_core_probe` 39/39 con capture replay (4f729f9cd): el driver da la dirección de captura en la memoria
  (la del buffer es 0), y los tres buffers sin copia vuelven a su misma dirección de GPU en las dos reconstrucciones,
  también el que tiene la dirección «nombrada»; la GPU lee las páginas de la app por ellos y por la textura.
  Con `NVG_NOCOPY_REPLAY=0`, 38/38: las direcciones cambian y todo lo demás igual. 0 Xid.
  **WindowServer con fallo real sigue sin validar físicamente.**

Medido también (línea «device rebuilt», «handle values seen before»): el driver no volvió a dar valores de handle de un
dispositivo anterior (0 en la tarjeta y en lavapipe, sonda de 6 memorias). Importa porque la tabla `rmem` busca por
clave (el handle del primer dispositivo) y un handle nuevo con el valor de una clave viva se confundiría con ella; sin
medir en un proceso largo.


## Prueba con fallo real en WindowServer del 25-dic (reinicio30): FAIL, y por qué

Isaac lanzó `recuperacion.sh probar` (12:29 local). Resultado: WindowServer [159] cayó y macOS reinició la sesión en
unos 3 s (pidió iniciar sesión); no es una recuperación correcta. Registros: `k1-results/b5-ws-fallo-20261225`.

- 12:29:51 se provoca el fallo. El kernel da **Xid 109 (CTX SWITCH TIMEOUT)**, no el 31 de MMU que busca la prueba.
- 12:30:13.29 (22 s después) los command buffers fallan con «device lost» y empieza la reconstrucción.
- El dispositivo se destruye y se crea de nuevo; al menos 13 buffers sin copia se importan otra vez (el anterior al
  fallo, en su dirección de GPU de replay `0xe001810000`).
- 12:30:13.739 la importación de un buffer sin copia en la dirección de CPU `0x1087e3000` se rechaza tres veces
  (replay, plain, plain): `NVG_OSDESC_REFUSED reason=facade_mapping`. `nocopy_attach` devuelve error y la
  reconstrucción entera falla («package slot 4: rebuild failed»). WindowServer sigue con un dispositivo a medias y cae
  dentro del driver de NVIDIA (stub de aborto de libnvidia-eglcore).

**Causa.** Los buffers sin copia de WindowServer son los «stand-in» de SkyLight
(`initStandinWithDevice:bytesNoCopy:`), uno por cuadro. Una importación nombra las páginas por su dirección de CPU. La
fachada solo rechaza por `facade_mapping` una dirección que hoy ocupa un mapeo suyo, y sus mapeos los coloca el kernel
donde no hay nada: esa dirección dejó de tener las páginas originales mientras el objeto buffer seguía vivo (SkyLight
suelta la memoria antes que el objeto). El import del dispositivo perdido sujetaba las páginas; el del reconstruido,
pedido por dirección, encontró otra cosa.

**Arreglo (nvg_args.c, `nocopy_keep`).** Al crear un buffer sin copia en un dispositivo con recuperación, el núcleo
guarda su propio segundo mapeo de esas páginas (`mach_vm_remap` compartido, nunca una copia) hasta que el buffer se
destruye. La reconstrucción importa desde ese mapeo (las mismas páginas que tenía el dispositivo perdido) y solo si
falla prueba la dirección de la app. Los imports internos de present (planos de IOSurface) no lo guardan: su dueño los
rehace desde donde esté el plano.

- Nube: `test_textures` añade un buffer cuya dirección la app entrega antes de la pérdida; sin el arreglo la prueba
  aborta (lectura de la dirección antigua), con él 780/0. `rebuild_core_probe` añade el mismo caso (34/0 en lavapipe).
- **Sin validar en la tarjeta ni en WindowServer** al escribir esto.

Hallazgos de la misma traza que no explican el fallo, pasados al hilo de la fachada:
- 34 `NVG_HEAP_FREE_PINNED reason=sparse` + `NVG_FREE_REFUSED errno=16` al desmontar el dispositivo perdido: el driver
  libera memoria física con binds vivos y la fachada lo rechaza. Quedan objetos sin liberar y sus valores de handle los
  puede volver a usar el driver.
- `NVG_DMA_UNMAP_REFUSED dma=0xbeef0202 memory=0x0 size=0x0 errno=22`: una forma de unmap que la fachada no conoce.
- `osdesc_overlaps_facade` cuenta también mapeos cuyo lado de CPU ya terminó (`io_live=0` tras un munmap del huésped):
  su dirección está libre y puede ser de la app.
- La pérdida tarda 22 s en verse y el fallo provocado da Xid 109.

**Después (mismo día).** Validado en la RTX 5050 sin fallo provocado, runtime instalado de reinicio30
(`k1-results/b5-keep-20261225`): sonda A 46/0 (los 4 buffers sin copia se importan desde el mapeo propio y quedan en
su misma dirección de GPU en las dos reconstrucciones, también el de la dirección entregada), B con
`NVG_NOCOPY_REPLAY=0` 43/0, y el control con el `nvg_args.c` anterior falla en «package slot 4: rebuild failed» con
`NVG_OSDESC_REFUSED` tres veces: el fallo de WindowServer reproducido sin Xid. **WindowServer con fallo real sigue sin
validar físicamente** (se repite en el paquete que lo lleve, con Isaac delante).
`osdesc_overlaps_facade` exige ya `io_live` (prueba de host `RM_OS_DESCRIPTOR_HEAP32_FIXTURE`, falla sin la condición).

Los otros dos rechazos del desmontaje, contrastados con el RM abierto de NVIDIA (open-gpu-kernel-modules 620.85.02) y
cambiados en la fachada (`native/vfd`), con pruebas de host que fallan sin el cambio:
- **Liberar memoria con binds vivos.** El RM desmapea él mismo los mapeos de una memoria que se libera
  (`rs_client.c clientFreeResource_IMPL`: `_clientUnmapInterBackRefMappings`) y la libera. La fachada ya no rechaza
  (`reason=sparse` / `reason=dma`): deshace cada bind por el RM, igual que sus unmaps sueltos, y libera. Sigue fijado
  lo que usa un canal vivo (se comprueba antes de tocar nada). Diferencia que queda: si un unmap devuelve estado de
  error el RM sigue y libera; la fachada para ahí y devuelve ese estado. Pruebas `RM_WORKER_FREE_BOUND_MEMORY_FIXTURE`
  y `RM_WORKER_FREE_SPARSE_BOUND_MEMORY_FIXTURE`.
- **Unmap solo por offset** (sin memoria, tamaño 0) donde la fachada no tiene ningún mapeo: en el RM es «el mapeo
  entero que empieza ahí», buscado solo por el offset (`rs_server.c serverInterUnmapInternal`), y si no hay ninguno
  responde `NV_ERR_OBJECT_NOT_FOUND`. La fachada lo pasa al RM tal cual y devuelve su estado, en la VA heredada, en las
  reservas dispersas y en las VA normales. Prueba `RM_WORKER_DMA_UNMAP_UNTRACKED_FIXTURE`.
- Con el runtime de la cabeza (sin instalar) la sonda sin fallo pasa 46/0 en la tarjeta y no sale ninguna de las marcas
  nuevas ni de las antiguas (`k1-results/b5-app-20261225`): los cambios no alteran el camino normal.
- No sabemos por qué el driver libera en ese orden solo tras el fallo real (la sonda sin fallo no da ningún rechazo),
  así que **no está validado en la tarjeta**: se ve en la próxima prueba con fallo real (líneas `NVG_HEAP_FREE_UNBOUND`
  y `NVG_DMA_UNMAP_UNTRACKED`, y que no quede ningún `NVG_HEAP_FREE_PINNED`). Pide recompilar el runtime del paquete.

## Prueba con fallo real en una app (preparada el 25-dic, para reinicio32)

`metal/frontal/tools/nvgmetal_recover.m`: una app Metal con objetos de larga vida (buffers compartido, privado y dos
sin copia, 8 texturas sobre IOSurface, destino y profundidad, pipelines de render y cómputo) que dibuja un cuadro tras
otro, se provoca ella misma el fallo (la misma escritura a una dirección de GPU sin mapear que `nvgFaultTestIfAsked`) y
debe volver a dar cuadros buenos con los mismos objetos en menos de 90 s, con el contenido de CPU intacto y las
escrituras por los punteros viejos llegando a la GPU. Cubre con un Xid real lo que en WindowServer nunca llegó a correr
(texturas, render, presentación, contexto de pipelines) y el desmontaje del dispositivo perdido por la fachada.

- Sin sudo y sin tocar el escritorio: `sh ~/xnu-nvg-work/recuperacion-app.sh` (usa el bundle instalado; resumen con la
  línea final, «device rebuilt after a GPU fault», las marcas de la fachada, pid de WindowServer y Xid).
- Orden en el paquete: primero esta (si falla no se pierde la sesión) y la última `recuperacion.sh probar`.
- Isaac (25-dic 22:39Z): todo se prueba en el candidato; no se provocó ningún fallo antes de empaquetar.

## Fallo real en una app sobre reinicio34 (25-dic 22:56 local): FAIL, causa y arreglo

Isaac lanzó `recuperacion-app.sh` en reinicio34 (`k1-results/b5-app-20261225/LEEME.md`). El escritorio no se enteró
(WindowServer 159 antes y después; un solo Xid 109, en el canal de la sonda), pero la sonda no se recuperó:
«package slot 3: rebuild failed» y, 0,2 s después, caída dentro de la librería de NVIDIA.

Lo que sí pasó con fallo real por primera vez:

- El paso donde murió WindowServer en reinicio30 (ARGS, buffers sin copia): «2 no-copy buffers imported again (2 from
  the core's own mapping of their pages), 0 at a new GPU address».
- Los dos cambios de la fachada: 8 `NVG_HEAP_FREE_UNBOUND … status=0x0` (el RM aceptó deshacer los binds y liberar) y
  el unmap por offset contestado por el RM con 0x57. Ningún `NVG_HEAP_FREE_PINNED` ni rechazo. Y ya se sabe de dónde
  salía ese orden: presentación libera cada import de IOSurface al soltarse, antes de que el paquete de texturas
  destruya las imágenes que tiene encima.

**Causa.** Al rehacer las texturas se decidía de quién era la memoria de cada una mirando el *valor* de su handle
(`rmem_has`: «¿es una memoria del dispositivo?», comparando también con los handles nuevos). Ese valor es un handle del
dispositivo perdido, y el driver vuelve a repartir esos valores: en el dispositivo nuevo, una de las memorias del
núcleo recibió el valor que tenía el import de una IOSurface. El paquete de texturas tomó esa textura por suya, la
rehízo sobre un bloque del núcleo (la imagen `kind=3` de 64 KiB que aparece antes de cualquier concesión de superficie)
y, cuando presentación fue a devolverle su plano, `nvg_tex_rebind` la encontró ya hecha y falló. Con las ocho
superficies de la sonda falló una; WindowServer tiene cientos.

**Arreglo.** De quién es la memoria se dice al crear el objeto y se guarda; nunca se vuelve a deducir de un handle:

- Texturas: `nvg_tex_new` recibe `NVG_TEX_MEM_IMPORT / _OWN / _DEVICE` y guarda `rb_dev`; `tex_attach` solo rehace las
  de memoria del dispositivo y deja las de imports a su dueño. Un import se enlaza con su handle tal cual, sin pasar
  por `nvg_dev_memory` (que es solo para nombres de memoria del dispositivo).
- Buffers: `foreign` vale `NVG_BUF_IMPORT` (lo rehace su dueño) o `NVG_BUF_PLACED` (rango de un heap: lo rehace el
  dispositivo).
- `rmem_has` busca solo por nombre (clave). Una memoria nueva cuyo handle coincide con el nombre de una memoria
  anterior a la reconstrucción no se usa: se pide otra (`block_alloc`).
- Se dice, sin actuar: «N of M textures on imports had a handle whose value is a memory of the new device now». En la
  tarjeta esa línea confirma (o desmiente) la causa.

**Prueba** (`test_present reuse`, en `test_pkg_present.sh`): lavapipe con un asignador de host (`VkAllocationCallbacks`
al crear la instancia) que guarda los objetos `VkDeviceMemory` liberados y los vuelve a dar, el más antiguo primero;
no se sustituye nada del driver. Sin el arreglo falla igual que en la tarjeta («an IOSurface plane could not be imported
again», «package slot 3: rebuild failed»). Cubre además dos casos que habrían corrompido la imagen *después* de una
recuperación correcta: una memoria nueva del asignador con el valor de un nombre antiguo (el relleno por GPU iba a parar
al bloque antiguo) y un import nuevo con ese valor (la textura de una IOSurface nueva quedaba sobre un bloque del
núcleo). 190 comprobaciones, 0 fallos; cada una de las tres partes del arreglo tiene su control en rojo.

**En la tarjeta, sin fallo de GPU** (26-dic, `k1-results/b5-app-20261225/LEEME.md`; la sonda da su dispositivo por
perdido con `--lose-at` y la reconstrucción que sigue es la real; 0 Xid nuevos y WindowServer intacto en todas):

- Bundle instalado de reinicio34 (`recuperacion-app.sh sinfallo`): 1 FAIL de 4 pasadas, con el error de la prueba de
  Isaac («an IOSurface plane could not be imported again», «package slot 3: rebuild failed», rc=139). Se reproduce
  sin fallo real: depende de qué handles reparta el driver esa vez.
- Bundle con el arreglo, sin instalar (`recuperacion-app.sh arreglo sinfallo`): PASS 9/9 en 8 de 8 pasadas, primer
  cuadro bueno a 0,2 s. En dos de ellas el driver reutilizó handles («2 of 8 textures on imports had a handle whose
  value is a memory of the new device now») y la reconstrucción pasó igual. `rebuild_core_probe` 46/0.

**En la tarjeta, con fallo real** (Isaac, 26-dic 00:03 local, reinicio34, `recuperacion-app.sh arreglo`: el bundle con
el arreglo, sin instalar): **PASS 9/9**. Un Xid (el provocado), dispositivo reconstruido una vez, 0 «rebuild failed»,
2 buffers sin copia en su misma dirección, 8 `NVG_HEAP_FREE_UNBOUND`, 2 `NVG_DMA_UNMAP_UNTRACKED` y ningún rechazo de la
fachada; 2 cuadros perdidos y después los 300 siguientes buenos con los mismos objetos; WindowServer el mismo. Primer
error a los 19,99 s y primer cuadro bueno a los 20,37 s: casi todo es lo que tarda el driver en dar la tarjeta por
perdida; la reconstrucción son 0,4 s.

**Instalado en reinicio35** (64e60060; Isaac, 26-dic, fallo real en las dos):

- App (`recuperacion-app.sh`, 01:51 local): PASS 9/9; un cuadro perdido, primer cuadro bueno a los 10,3 s, WindowServer
  159 intacto, ningún rechazo de la fachada.
- **Escritorio** (`recuperacion.sh probar`, 01:53 local): **RECUPERACION PASS**. Fallo pedido 01:53:43.454, pérdida
  01:54:02.015, reconstruido 01:54:02.542 (generación 1, 4 memorias, 222 buffers). WindowServer 159 antes y después, sin
  volver al inicio de sesión, un Xid (el provocado). La pantalla estuvo parada unos 19 s: casi todo es lo que tarda el
  driver en dar el dispositivo por perdido; la reconstrucción son 0,5 s. Isaac confirmó a ojo que todo se ve normal,
  también una ventana nueva. Repaso de los registros posteriores: `k1-results/b5-ws-pass-20261226/LEEME.md`.

**Por defecto en el escritorio** (26-dic, para el paquete del release): sin línea en env.txt, WindowServer la lleva y lo
dice en el registro (`NVGMetal: recovery after a GPU fault armed`). `reinicio.sh` quita la línea `NVG_RECOVER=1` antigua
al instalar y la escribe en la vuelta a un paquete anterior. NVGMetal con el cambio (422bdfa89), sin instalar: compila
en el Mac y `recuperacion-app.sh sinfallo` pasa 9/9 (26-dic, 03:43 local). Pendiente en la tarjeta: ver esa línea tras una instalación
sin env.txt; el camino de la reconstrucción es el ya validado con fallo real.

**Límites** (el dispositivo sigue perdido, como sin recuperación): NGX arrancado, estructuras de trazado de rayos vivas,
evento compartido con otro proceso, buffer de la app sobre un plano de IOSurface, y VRAM tan llena que no quede para
memoria exportable (`recover_off`: ese proceso, también WindowServer, se queda sin recuperación hasta que rearranca).

**Límite visto: MetalFX/DLSS.** Un proceso con MetalFX cargado arranca NGX (`nvg_frontal.c ngx_wanted`) y
`nvg_frontal_recover` no reconstruye un dispositivo con NGX arrancado («DLSS (NGX) features live on the lost device»):
esas apps (juegos con escalado) no se recuperan de un fallo. No afecta al escritorio (NGX nunca arranca en cuentas de
sistema). La sonda ya no enlaza MetalFX (`build_macos.sh`), que es lo que la hacía fallar con el bundle de la cabeza.

Sigue abierto: cuando una reconstrucción falla, el proceso se queda con un dispositivo a medias y cae dentro de la
librería de NVIDIA (no hay una salida limpia de «se queda perdido»).
