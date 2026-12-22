# NVGA-P7. Blits y copias heredadas de WindowServer

> **Nota (22-dic-2026):** Documento de diseño de principios de diciembre: explica por qué está hecho así, pero sus frases sobre lo que falta o no se ha probado ya no valen. El estado actual está en el [README](../../../README.md) y lo que falta en [PENDIENTES](../../../docs/PENDIENTES.md).

**Paquete P7 del reparto de NVGAccelerator** · **Rama:** `claude/nvga-p7-wsurf` sobre `claude/nvga-a4-referencia-reuse`
(7c7eea8) · **Estado:** compilado y probado en la nube; nada cargado ni ejecutado en la tarjeta. **Apagado por defecto**
(boot-arg `nvgawsurf=1`); decisión de Isaac del 05-dic, 01:09Z: "Implementar ya, apagado por defecto". Nada de este
documento es operativo hasta su validación física en un K1.

Leyenda (la del doc 0): **[DF]** demostrado físicamente, **[DC]** demostrado en CPU, **[C]** leído en código (el
SystemKC de 25G342), **[H]** hipótesis, **[P]** pendiente.

## 1. Qué añade P7

| pieza | dónde | qué hace |
|---|---|---|
| acceso del kernel a un plano | `src/nvga_core.{h,c}` (`nvga_kernel_access`, `nvga_kernel_wrote`, `stats.kernel_writes`) | el plano en VRAM para que el kernel lo lea o escriba, con las reglas de ocupado del núcleo; aprobado por el integrador como cambio aditivo |
| blit 2D del RM | `rm/nvga_rm.{h,c}`, `rm/nvga_ce.c` (`nvga_rm_blit`) | copia o relleno pitch-linear dentro de la VRAM de NVGA, por el copy engine de P2 con BAR1 de respaldo; fuera del backend, como la API de P2 |
| rectángulos | `kext/nvga_wsurf_plan.h` | qué bytes del plano toca un rectángulo de WindowServer, con recorte; C puro, probado en el host |
| ranuras | `kext/nvga_wsurf.cpp` | `NVGA2DContext::blitCopy` (360) y `blitFill` (361) escriben la VRAM cuando `nvgawsurf=1` |
| contadores | `kext/nvga_wsurf.h`, `kext/nvga_gate.cpp` | lo que se hizo y por qué se rechazó lo demás, en `ioreg` `nvga-wsurf` |

`kext/NVGAccelerator.h` gana `nvgak::a4_rm` y `kext/nvga_cache.h` gana `nvgak::owner_held`: dos accesores aditivos del
kext, sin cambio de ABI.

## 2. Lo leído en el SystemKC (25G342)

- **[C]** `IOAccel2DContext2::blit` (0x14b67fbc) toma el lock de la familia (`lock_busy` y luego `acceleratorDidLock`,
  vtable 0x850) antes de llamar a `blitCopy(event, src, dst, rects = cmd+0x10, n = cmd[+4])` (vtable 0xb40) y
  `blitFill(event, color = cmd[+0xc], dst, rects, n)` (vtable 0xb48), y lo suelta con `acceleratorWillUnlock` (0x858).
  Las ranuras devuelven `void`.
- **[C]** Los recursos son el recurso de una superficie heredada (+0x11c0, `findSurfaceForID`,
  `getFullScreenSurface`) o `IOAccelDisplayMachine::getFramebufferResource`.
- **[C]** `IOAccel2DBlitRectStruc` mide 12 bytes: seis int16 `{src_x, src_y, dst_x, dst_y, ancho, alto}`. Los rellenos de
  Intel y AMD toman las palabras 2 y 3 como destino; `isCopyOfSourceNecessary` de AMD compara el solape de x (0 y 2,
  ancho 4) y de y (1 y 3, alto 5).
- **[C]** `AppleParavirtGPU` no hace nada en `blitCopy` ni en `blitFill`: ignorar el `IOAccelEvent` es lo que hace un
  driver de Apple.
- **[C]** `copyFromBuffer` (ranura 300): `IOAccelSurface::surface_read` y `IOAccelGLContext2::read_buffer` la llaman y,
  si devuelve 0, copian ellos mismos por CPU con `IOAccelSurface::copyFromBufferWithCPU`. Devolver 0 ya es la copia
  completa por CPU; por eso P7 no la reimplementa (la copia por GPU necesitaría la memoria de sistema del cliente mapeada
  en la GPU, que NVGA no tiene). `copyFromBufferWithCPU` no devuelve un valor útil (los caminos de error ponen 0 y el
  de éxito deja lo que devolvió el último unlock).
- **[C]** `copyToBuffer` (301) y `copyToBufferWithCPU` no tienen llamadores en el SystemKC de 25G342.
- **[C]** `submitSwapCopy` (302) la llama `IOAccelLegacySurface::submit_swap`; ya va al sumidero de A5 desde A6.

## 3. Qué hace un blit con `nvgawsurf=1`

1. La puerta se lee una vez, en el primer blit (`PE_parse_boot_argn("nvgawsurf")`); sin ella, las ranuras se comportan
   como en A6 (se cuentan, registran sus argumentos y no escriben nada). `ioreg` `nvga-wsurf` → `blits` = `on`/`off`.
2. Los dos recursos tienen que ser `NVGAResource` ligados a un plano del núcleo (`nv.id != 0`: la caché de dispositivo de
   una IOSurface, NVGA-A4 §6). Cualquier otro (el recurso del framebuffer, la memoria de una superficie heredada que no
   es de NVGA) se rechaza y se cuenta como `blit-unbound`.
3. El hilo tiene que tener el lock de la familia (`nvgak::owner_held`); si no, `blit-unlocked` y nada más. NVGA nunca lo
   toma aquí: la familia ya lo tiene.
4. Bajo ese mismo lock, y con el pin de NVGA (un page-on no puede soltarlo): `nvga_kernel_access` del destino con
   escritura y del origen con lectura (una sola vez, con escritura, si son el mismo plano). Ocupado → `blit-busy`; otra
   negativa → `blit-access` y su estado en `blit-last-access`.
5. Cada rectángulo se recorta a lo que cae dentro de los dos planos (`kext/nvga_wsurf_plan.h`): un origen negativo mueve
   el otro lado con él; lo que queda vacío se salta (`blit-empty`), lo recortado se cuenta (`blit-clipped`). Un formato
   que P7 no conoce o dos formatos distintos en una copia → `blit-format`; un plano cuyo pitch o bytes no lo contienen →
   `blit-geometry`.
6. `nvga_rm_blit` por rectángulo. Un fallo → `blit-failed`, su estado en `blit-last-rm`, y la llamada para ahí.
7. Si se escribió algún rectángulo: `nvga_kernel_wrote` (la VRAM del destino pasa a ser la única copia válida) y
   `blit-done`/`blit-done-rects`. Al final, `cache_words` del destino y del origen: las palabras de validez de la familia
   siguen al núcleo.

Formatos: una copia mueve bytes tal cual entre planos del mismo formato: `BGRA`, `RGBA`, `l10r`, `w30r`, `0x20`
(4 bytes) y `RGhA` (8). Un relleno escribe el color como un píxel de 32 bits **solo en `BGRA`**, donde la palabra
`0xAARRGGBB` es en little-endian B G R A **[H]**: es como la toman los motores 2D de los fabricantes, pero nadie lo ha
medido en este kernel; `fill-color` lo registra para comprobarlo en el K1. Otros formatos se rechazan, no se adivinan.

## 4. Contrato del núcleo (`nvga_core.h`)

- `nvga_kernel_access(g, surface, plane, write, &rm_memory, &desc)`: con `write=1`, ocupado si hay un escritor
  pendiente o cualquier lock de CPU; con `write=0`, ocupado si hay un escritor pendiente o un lock de CPU de escritura.
  Después, `ensure_vram` (page-on si la VRAM no es la copia válida).
- `nvga_kernel_wrote(g, surface, plane)`: válido = solo VRAM; cuenta `kernel_writes`.
- access → blit → wrote ocurren bajo **una sola** retención del lock de la familia. Si el blit falla, no se llama a
  wrote. Un plano que está en pantalla puede ser origen o destino: la pantalla puede mostrar el cuadro mientras se escribe.
- Un access sin wrote deja la validez como estaba (probado).

## 5. Copy engine y BAR1 (`nvga_rm_blit`)

- Modo como `be_copy`: BAR1 salvo con `nvgace=1` (modo AUTO: copy engine si está arriba, BAR1 si no).
- Copy engine (métodos C7B5): copia por líneas con `OFFSET_IN/OUT`, `LINE_LENGTH_IN`, `LAUNCH_DMA` 0x04000186; relleno
  con el patrón memset de UVM: `SET_REMAP_CONST_B` y `SET_REMAP_COMPONENTS` (DST_X = CONST_B, tamaño de componente y un
  componente) y `LAUNCH_DMA` 0x04000586. Varias líneas por envío y espera de la línea de tiempo al final: el blit está
  terminado cuando la ranura vuelve.
- Copias en el mismo plano que se solapan: pitches iguales, orden de abajo arriba cuando el destino va después, y por la
  memoria de paso cuando el desplazamiento horizontal es menor que el ancho (como `memmove`).
- Si el copy engine se rompe: una copia entre memorias distintas se rehace por BAR1; una copia en el mismo plano que ya
  envió algo **no** se rehace (podría haber escrito la mitad) y devuelve el error.
- BAR1: ventanas `NV04_MAP_MEMORY` de hasta 16 MiB alineadas a página; en el mismo plano, una ventana que cubre ambos
  lados y el orden de `memmove`.
- Contadores del RM: `blit_ce`, `blit_bar1`, `blit_lines` en `nvga_ce_stats`.

## 6. En la tarjeta (K1), cuando el coordinador lo programe

No requiere nada nuevo instalado aparte del kext de esta rama. Orden propuesto, con WindowServer sobre NVGA:

1. Primero con `nvgaccel=1 nvga=1` y **sin** `nvgawsurf`: `ioreg -r -c NVGAccelerator -l | grep -A60 nvga-wsurf`. Dice si
   WindowServer llama a `blitCopy`/`blitFill`, cuántos rectángulos, de qué tipo son los recursos (`blit-src-type`,
   `blit-dst-type`: 0xc0 = IOSurface) y el primer rectángulo (`blit-rect0`, 4 int16 en little-endian). `blits` = `off`.
2. Si los recursos son IOSurface: arrancar con `nvgawsurf=1` (BAR1). Leer `blit-done`, `blit-unbound`, `blit-busy`,
   `blit-format`, `blit-failed`; `nvga-copy` del RM para `blit_bar1`. Mirar la pantalla: lo que WindowServer copie o
   rellene debe verse igual que con la composición por CPU.
3. Después con `nvgawsurf=1 nvgace=1` (copy engine) y comparar `blit_ce` y la pantalla.

Si `blit-unbound` se lleva todo (los recursos son el framebuffer o superficies heredadas sin IOSurface), P7 no escribe
nada y la siguiente pieza es la de §7.

## 7. Lo que P7 no hace

- **El framebuffer y las superficies heredadas sin IOSurface** **[P]**: sus recursos no son planos del núcleo. Para
  escribirlos haría falta que la memoria de la superficie heredada sea un plano de NVGA (asignación propia en
  `shapeSurface`) o importar la memoria de escaneo de NVGFramebuffer. Se decide con lo que diga el paso 1 de §6.
- **`shapeSurface`** (306): sigue registrando máscara y tamaño; es el siguiente paso si §6.1 muestra superficies
  heredadas sin IOSurface.
- **El `IOAccelEvent`**: no se señala; el blit es síncrono (como el no-op de AppleParavirtGPU, que tampoco lo toca).
- **`copyFromBuffer`/`copyToBuffer`**: ver §2; la familia ya copia por CPU.

## 8. Comprobado en la nube

- Núcleo: `host/run_host.sh` → `nvga core: 227/227` (incluye `test_kernel_access`: page-on, la marca, ocupado de
  lectura y escritura, ocupado hasta que se alcanza el semáforo de un hold, asignación rechazada, page-on fallido).
- Rectángulos: `test_nvga_wsurf_plan` → 121949/121949, con 63840 rectángulos contra una fuerza bruta píxel a píxel; la
  cabecera compila también como C++.
- RM: `rm/host/run_rm_host.sh` → `nvga ce: 3405/3405` (copias entre memorias, en el sitio hacia abajo, arriba y con
  desplazamiento, rellenos de 4, 2 y 1 bytes, modo BAR1, rechazos, cuelgue del copy engine, scroll BAR1 de 1300 líneas
  × 16 KiB en varias ventanas, modo CE sin canal) y `nvga rm: 118/118`.
- Kext: todas las unidades compilan contra Kernel.framework de MacOSX11.3; `check_kpi` sin símbolos nuevos fuera de
  KPI (solo los dos conocidos de la nube, `___cxa_atexit` y `___dso_handle`); `kext/host_check.sh` PASS. Marco de
  `ws_blit`: 280 bytes (`-fstack-usage`).

## Ranura 327 de la superficie heredada (0.5.7, 05-dic)

`IOAccelLegacySurface::submit_swap` de 25G342 (0x1586f) llama a la ranura 327, que no tiene nombre en el KDK, cuando
el recurso de atrás del swap es distinto del recurso del framebuffer. Los argumentos son: el evento de la superficie
(+0x10e8), el recurso de atrás, el recurso del framebuffer y otros más. La respuesta no se mira, y después la familia
marca los dos recursos con ese evento. Es la copia del swap en la ruta de scanout. Desde 0.5.7 va al mismo sumidero
que `submitSwapCopy` (ranura 302): se muestra el primer recurso IOSurface (tipo 0xc0) de los dos y cualquier otra cosa
se rechaza. nvga-wsurf cuenta `slot327`, `slot327-presented`, `slot327-a-type` y `slot327-b-type`. No está validado
en la tarjeta.
