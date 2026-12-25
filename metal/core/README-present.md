# NVGMetal, paquete 4: presentación

Texturas sobre IOSurface, drawables de `CAMetalLayer` y `presentDrawable`, con las superficies y los holds de
NVGAccelerator. Diseño: `2508c38b:docs/historico/diseno/05-iosurface-presentacion.md`. Lado del kernel:
`2508c38b:docs/historico/diseno/NVGA-A4-superficies.md`.

## Qué ofrece

| pieza | fichero | qué hace |
|---|---|---|
| núcleo | `metal/core/nvg_present.{h,c}`, `nvg_present_fmt.c` | textura sobre la VRAM de un plano de IOSurface (import OPAQUE_FD, imagen LINEAR), reglas de plano, holds de escritura por command buffer, estadísticas |
| frontal | `metal/frontal/NVGMTLPresent.m` | `newTextureWithDescriptor:iosurface:plane:` (también los drawables de `CAMetalLayer`), `iosurface`/`iosurfacePlane`, `presentDrawable`, `presentDrawable:atTime:`, `presentDrawable:afterMinimumDuration:` |
| runtime | `native/nvrm_backend.c`, `native/inproc/nvg_ngi.c`, `include/nvg_api.h` | bajo NVGRM (xnvg-v1) el token de superficie del runtime (Stage 145) va a NVGAccelerator: `SURF_VRAM` → `NVGA_SEL_SURF_GRANT`, `SURF_DIRTY` → `NVGA_SEL_SURF_DIRTY` (mismo registro de 40 B); NGI `nvg_runtime_surface` da esas entradas tipadas |
| pruebas | `metal/core/test_pkg_present.sh`, `test_present.c`, `test_present_texture.c` | lavapipe + ASan/UBSan + validación de sincronización |
| sonda GPU | `metal/frontal/tools/nvgmetal_present.m` | para K1 con NVGAccelerator (ver abajo) |

### Ruta de la VRAM

`newTextureWithDescriptor:iosurface:plane:` → `nvg_present_check` (reglas de la referencia, `nvmtl_plane_alias.h`) →
`nvg_present_import_shape` (requisitos de la imagen LINEAR con memoria externa OPAQUE_FD; el driver dice si se puede
importar) → `nvg_surface_vram_fd_v1(surface, plane, bytes)` del facade → `vkAllocateMemory` con
`VkImportMemoryFdInfoKHR` (dentro, vfd hace `SURF_GRANT` de NVGA y el DUP RM) → `nvg_texture_create_on_memory_ex`
(paquete 1) con `row_bytes` = `bytesPerRow` de la IOSurface → `SURF_STATE` para guardar el `block`. Sin imagen privada
ni copia (ruta P1 del doc 05).

NVGA lee la geometría de cada plano de la propia IOSurface: solo viajan el índice del plano y sus bytes
(`bytesPerRow × alto`). Las superficies de dos planos (NV12/'420v') van en VRAM enteras: cada textura es exactamente su
plano (regla de la referencia).

Flip sin copia (acordado con NVGA A5): NVGA decide en el **primer** GRANT/EXPORT de un plano si su VRAM es memoria de
scanout (contigua, KAPI `SCANOUT`). Solo lo es si en ese momento el plano mide exactamente el modo activo de la cabeza,
es pitch con `bytesPerRow` múltiplo de 256 y su formato es 'BGRA', 'RGBA' o 'RGhA' (el 10 bits solo con el rojo en los
bits bajos, RGB10A2Unorm; 'l10r' es BGR10A2 y no se escanea). La memoria ya importada no se mueve, así que la textura de
una superficie de pantalla completa se crea cuando ya tiene su tamaño final. NVGMetal no espera nada antes del flip:
los holds los espera NVGA o la pantalla.

### Escrituras de la CPU (contrato NVGA §9.3)

NVGA no se entera de lo que la CPU escribe en una IOSurface; lo sube a la VRAM en el siguiente grant. Por eso, en cada
commit y antes de todo lo demás, cada plano que el command buffer **usa** (lee o escribe) cuyo `IOSurfaceGetSeed` cambió
desde su último grant se vuelve a conceder (`nvg_surface_refresh_v1` del runtime: `SURF_VRAM` otra vez sobre el mismo
cliente RM, que NVGA responde sin un segundo share). El seed se lee antes de cada grant, así que una escritura que se
cruza con él se sube en el commit siguiente. Si NVGA lo rechaza, el command buffer falla con el motivo (leería píxeles
viejos) y no abre ningún hold. Si el bloque cambió, la textura queda obsoleta y se registra.

Una sola conexión `NVGA_UC_CONTROL` por proceso en el frontal, que no se cierra nunca: cerrar cualquier conexión NVGA de
una tarea revoca todos sus grants y holds, también los del runtime (que usa la suya, también de por vida).

### Holds (v1)

`nvg_present_attach` registra `nvg_present_commit` como gancho de commit del dispositivo (`NVG_EXT_PRESENT`). En cada
commit, antes del submit, por cada plano IOSurface que el command buffer **escribió** (`nvg_hz_written` sobre su
rastreador local): `NVGA_HOLD_OPEN` y luego `NVGA_SEL_SURF_DIRTY` con el `block` del import. Cuando el hilo de
compleción de la cola ve el timeline terminado (despertado, no sondeo): `NVGA_HOLD_CANCEL`, que deja el plano listo.
Un command buffer que solo lee no pregunta nada al kernel. `presentDrawable` presenta al quedar el command buffer
*scheduled*, es decir, con los holds ya abiertos.

El contrato de NVGA pide abrir **y armar** el hold antes de escribir. v1 lo abre sin armar: NVGA lo da por perdido a
los 2 s, así que un command buffer que tarde más deja que un lock de CPU copie antes de tiempo (copia forzada,
registrada por NVGA). Armar exige v2.

CANCEL vale como «escritura terminada» para NVGA (A5): el plano queda listo y el flip sale en el siguiente tick. Por eso
v1 añade al frame la latencia del hilo de compleción. v2 armará el hold (`NVGA_HOLD_ARM_FD` con el timeline) para que la
pantalla espere al semáforo en hardware, sin CPU en el camino; con un único hold armado NVGA hace el flip enseguida.

Duplicados y planos por superficie: `nvmtl_fence_hold` de la referencia (16 superficies por registro; la 17.ª abre otro).

## D1: WindowServer de punta a punta (05-dic)

- **Import exacto.** `nvg_texture_import_requirements` (paquete de texturas) mide la imagen LINEAR que se va a crear
  de verdad, con sus flags, su usage, la lista sRGB y el tiling, antes de pedir nada al kernel. Si su pitch no es el
  `bytesPerRow` de la IOSurface, se rechaza ahí. Si necesita más memoria de la que NVGA concede (`bytesPerRow × alto`
  redondeado a 64 KiB), se rechaza con «alloc X vs granted Y». Cada import registra alloc, granted y el tamaño que
  da NVGA.
- **Entre procesos.** Al hacer commit, cada plano que el command buffer usa y en el que este dispositivo no tiene hold
  propio se consulta a NVGA (`SURF_STATE`). Mientras no esté listo, el commit espera: pausas de 20 µs a 1 ms, hasta
  `reader_timeout_ns`, que por defecto son 2,5 s. Así WindowServer no compone el drawable de una app antes de que la
  GPU de la app termine. Estadísticas: `reader_waits`, `reader_wait_ns` y `reader_timeouts`. v2 (hold armado con el
  timeline) quitará la espera de la CPU.
- **Formatos de CA/WS:** BGRA8 y BGRA8_sRGB sobre 'BGRA', vistas sRGB, RGBA16Float sobre 'RGhA', BGR10A2 sobre 'l10r',
  R8 y RG8 sobre 'L008', '2C08' y los planos de '420v'/'420f'.
- **Recetas de pipelines** (`metal/shader/nvg_shader_recipes.h`). Cada etapa compilada se anota una vez en
  `pipelines/<app>/recipes.nvgrc`, que sobrevive al cambio de identidad. Al abrir el dispositivo, las recetas de la
  ejecución anterior se compilan otra vez en segundo plano, entre las compilaciones de la app. Tras instalar un
  NVGMetal o un driver nuevos, los pipelines de WindowServer ya están cuando los pide.
- **Pruebas de host:** `test_present` 125/125. `test_present_xproc`: dos procesos con un plano; la escritura de la app
  sigue en vuelo 300 ms, la lectura de «WindowServer» espera y ve exactamente el verde de la app; sin espera por holds
  propios; timeout. `test_shader_cache` 102/102.
- **Sonda** `nvgmetal_present`: secciones `formats` y `xproc` (ver arriba).

## Qué rechaza (nil + NSError con el motivo, nunca se finge)

- Sin NVGAccelerator (no hay conexión o el runtime no da el token): ninguna textura IOSurface.
- Tipo distinto de 2D, más de 1 mip/capa/muestra, profundidad > 1, `Memoryless`.
- Formatos que no son "plain" con VkFormat directo (Apple-only, YUV empaquetado, profundidad, comprimidos) o con
  bloque distinto de 1×1.
- Fila que no es múltiplo de 32 B, fila más corta que el ancho, plano fuera de la asignación, planos solapados, más de
  2 planos, bytes por píxel distintos de los del plano, textura mayor que el plano (o distinta en dos planos).
- Un `rowPitch` LINEAR del driver distinto del `bytesPerRow` de la IOSurface (lo comprueba el paquete 1).
- Lo que el driver no puede importar desde un fd opaco (`vkGetPhysicalDeviceImageFormatProperties2` con memoria externa).

Las negativas del kernel en los holds (`LIMIT`, `NO_SURFACE`…) se cuentan en `nvg_present_stats` y se registran una vez
por tipo; el frame se dibuja igual. `MOVED` en `DIRTY` marca las texturas de ese plano como `stale` (hay que rehacerlas).

## Qué falta por validar en GPU (nada de esto se ha ejecutado en la tarjeta)

1. Que bajo NVGRM el `SURF_GRANT` de NVGA y el DUP de vfd den una memoria que el ICD importe (vfd lo registra como heap
   físico del tamaño concedido). En la referencia esta ruta ya funcionó (Stage 145).
2. Que el `rowPitch` LINEAR del driver coincida con el `bytesPerRow` de las IOSurfaces de `CAMetalLayer` (o el
   modificador lineal explícito de `VK_EXT_image_drm_format_modifier`).
3. Que `CAMetalLayer` acepte NVGMTLDevice y cree sus drawables por `newTextureWithDescriptor:iosurface:plane:` (censo,
   doc 10 §3) y que WindowServer los componga.
4. Holds v2: qué objeto exporta el ICD para un timeline (`vkGetSemaphoreFdKHR` OPAQUE_FD) y si es un
   `NV_SEMAPHORE_SURFACE`; hoy vfd solo exporta heaps, así que `NVGA_HOLD_ARM_FD` queda pendiente de esa medida.
5. Coherencia de CPU: un `IOSurfaceLock` tras escribir por GPU necesita el registro de NVGA como caché de dispositivo de
   la IOSurface (hilo "Cachear IOSurface en NVGAccelerator").

### Ruta P3: copia por CPU (sin NVGA)

Tercer escalón de la textura IOSurface: import exacto (P1) → copia con buffer importado (P2) → P3. P3 no pide nada a NVGA:
la imagen es memoria propia del dispositivo y el plano se alcanza con el lock de la IOSurface
(`nvg_present_kernel.cpu_begin/cpu_end`; el frontal usa `IOSurfaceLock` y el seed que devuelve `IOSurfaceUnlock`). Es la
conducta de la referencia: `newTextureWithDescriptor:iosurface:plane:` no devuelve nil por pitch, grant o bind rechazado (SkyLight
aborta con nil); solo por falta de memoria propia o un formato/descriptor que no es una textura 2D simple (un mip, una
capa, una muestra, texel plano de `bytes_per_element` igual al del plano, ancho×bpe ≤ bytes por fila).

- **Entrada**: antes de un command buffer que usa la imagen, si `IOSurfaceGetSeed` no es el de su última sincronización (o
  nunca se sincronizó), las filas del plano se copian bajo lock de lectura a un buffer de staging (filas compactas) y de
  ahí a la imagen con un command buffer propio de presentación enviado antes (como P2). Con el seed igual no se copia.
- **Salida**: al final de un command buffer que escribió la imagen, sus píxeles pasan a un buffer de staging; cuando el
  command buffer completó, el manejador de completado los copia a las páginas del plano bajo lock de escritura (el padding
  de las filas no se toca) y toma el seed que dejó el unlock como el de la imagen. Un lock que falla se cuenta
  (`cpu_out_failed`) y se registra una vez; la imagen queda fuera de sincronía y se vuelve a copiar la próxima vez.
- **Sin copias de CPU** (12-dic, por defecto; `NVG_P3_DIRECT=0` vuelve a las de arriba): si el driver importa las páginas
  del plano (`VK_EXT_external_memory_host`, `nvg_args_buffer_nocopy`, una vez por imagen, desde la página donde empieza el
  plano), la GPU copia directamente entre ellas y la imagen (`bufferOffset` = desplazamiento en la página, `bufferRowLength`
  = bytes por fila / bpe): sin staging ni `memcpy`. La entrada sigue tomando y soltando el lock de lectura (su page-off deja
  el plano al día) antes de grabar la copia. La salida toma el lock de escritura en el commit, para que su page-off caiga
  antes de la escritura de la GPU y no después, y lo suelta en el completado, lo que mueve el seed. Si la importación se
  rechaza, se registra una vez y esa imagen sigue con copias de CPU. La IOSurface se suelta cuando la GPU termina con las
  páginas. Contadores: `cpu_direct_in`, `cpu_direct_out` y `cpu_direct_refused`. Sin validar aún en la GPU.
- **Compartida** (también la imagen de P2, con el mismo caché y los mismos topes: un solo import del plano por clave): una imagen por (superficie, plano, descriptor), que comparten todas las texturas de ellas y que se
  conserva `NVG_PRESENT_P3_KEEP_NS` (2 s, como el caché de importación de la referencia) tras la última, hasta `NVG_PRESENT_P3_KEEP_MAX` (128) imágenes y 64 MiB (una imagen mayor no se conserva):
  CoreAnimation envuelve las mismas superficies en cada frame. La imagen retiene la IOSurface mientras vive.
- **presentDrawable**: el drawable de una textura P3 se presenta cuando sus píxeles ya están en el plano
  (`nvg_present_after_out`, que corre tras las copias de salida); el resto, en el manejador de programado.
- Solo CPU: `nvg_present_attach` acepta un lado del kernel sin NVGA (`vram_fd` NULL): P1 y P2 se saltan ("no
  NVGAccelerator") y P3 atiende todo. Cada superficie por P3 deja una línea en el log con los motivos de las otras rutas.
- Límites conocidos: no hay `replaceRegion` coherente (la próxima copia de entrada lo pisa, como en P2); una escritura de
  otro proceso entre un command buffer que escribe y el fin de su copia de salida se pisa; dos copias por frame de 8 MB a
  1080p BGRA (la ruta lenta, nunca la predeterminada si P1 o P2 sirven).

### Sonda `nvgmetal_present`

`nvgmetal_present BUNDLE [NVGAccelerator] [--frames N] [--no-window]`, compilada por `build_macos.sh` con las demás
(necesita `-framework AppKit`). Comprueba byte a byte: `surface-read` (la GPU ve lo que escribió la CPU),
`surface-write` (un lock ve lo que escribió la GPU), `render-clear` (paquete 2), `nv12` (dos planos) y una ventana con
`CAMetalLayer` que presenta rojo, verde, azul y blanco (un segundo cada uno a 60 fps), lee uno de cada 30 frames y exige
`presentedTime > 0` en al menos el 90 %. Antes de la ventana imprime, sin comprobar, la línea `layer-format` de cada
formato de `CAMetalLayer` (FourCC, bpe y `bytesPerRow` de la IOSurface que da CoreAnimation) para que NVGA mapee qué
formatos escanea sin copia. Última línea `NVGMETAL_PRESENT PASS n/n` o `FAIL`. Necesita los paquetes 1
(texturas y blits) y 2 (render pass) fusionados; solo en una ventana GPU con NVGAccelerator (K1, tras el login).

## Pruebas de host

`sh metal/core/test_pkg_present.sh` (lo lanza `test_core.sh` y la CI). Un doble del lado del kernel aplica las reglas
de NVGA que se usan (una VRAM por plano, que aquí es memoria del propio dispositivo exportada como fd opaco, `block`,
grants, `DIRTY`/`MOVED`, holds con límite) y anota cada petición con el estado del command buffer en ese momento. La
GPU nunca se simula: escrituras y lecturas pasan por la memoria importada en lavapipe. Comprueba: reglas de plano, import
(lo escrito por la imagen importada aparece en la memoria del exportador y al revés), hold y `DIRTY` antes del submit y
liberación tras la compleción, lectura sin hold, `MOVED`, hold rechazado, dos command buffers en vuelo sobre el mismo
plano. Mientras el paquete 1 no esté fusionado, `test_present_texture.c` hace las dos funciones de textura con Vulkan
directamente detrás de la misma firma; cuando exista `nvg_texture.c`, se prueba la real.
