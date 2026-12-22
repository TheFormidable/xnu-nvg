# NVGA-A6. Publicación para WindowServer y guardias de arranque

> **Nota (22-dic-2026):** Documento de diseño de principios de diciembre: explica por qué está hecho así, pero sus frases sobre lo que falta o no se ha probado ya no valen. El estado actual está en el [README](../../../README.md) y lo que falta en [PENDIENTES](../../../docs/PENDIENTES.md).

**Paquete 4 del reparto de NVGAccelerator** (`/mnt/project-files/nvga-reparto/PAQUETES.md`) · **Rama:**
`claude/nvga-a6-publish` sobre `claude/nvga-a4-referencia-reuse` (PR #50) · **Estado:** compilado y probado en la nube; nada
cargado ni ejecutado en la tarjeta. Nada de este documento es operativo hasta su validación física.

Leyenda (la del doc 0): **[DF]** demostrado físicamente, **[DC]** demostrado en CPU, **[C]** leído en código, **[H]** hipótesis,
**[P]** pendiente.

## 1. Qué añade A6

| pieza | dónde | qué hace |
|---|---|---|
| guardia de layout | `kext/nvga_layout.{h,cpp}`, `tools/gen_family_headers.py` | antes de adjuntarse, compara cada clase de la capa generada con el kernel que corre; un tamaño distinto o una clase que falta rechazan |
| quedarse cargado | `kext/nvga_gate.cpp` (`nvga_stay_loaded`) | tras el `start` de la familia, el kext se retiene a sí mismo y no se puede descargar |
| Metal y OpenGL | `kext/nvga_gate.cpp` (`setProperties`) | `nvga_ctl metal on` publica NVGMetal (por defecto) y el OpenGL de Apple juntos, desde una lista cerrada |
| camino legado de WindowServer | `kext/nvga_wsurf.{h,cpp}` | `NVGASurface` y `NVGA2DContext` registran qué se les pide (`nvga-wsurf`); el swap legado va a un sumidero que registra A5 |
| comprobación en la tarjeta | `control/nvga_ctl_publish.c` | `nvga_ctl publish [nvgmetal\|referencia]` lee todo lo anterior de ioreg |

## 2. Guardia de layout

**Por qué.** La capa C++ de NVGA (`kext/gen/iofam2_25G342.h`) se generó desde los kernel collections de 25G342. Si la
familia cambiase de tamaño, los campos de NVGA caerían sobre los de Apple, igual que sus desplazamientos crudos (`+0x88`,
`+0x14` del recurso…), y el resultado sería un pánico tiempo después. La referencia lo resolvió con una guardia en `probe`
(567555d4, 291404e9, 77177198, b99af8af; escrita en este proyecto). NVGA la reutiliza.

**Qué se compara** **[C]**:
- `gen_family_headers.py` añade al final de la capa generada `NVGA_IOFAM_LAYOUT_ROWS` (clase, base, tamaño y ranuras
  de las 27 clases, de `IOService` hacia arriba) y `NVGA_IOFAM_LAYOUT_VTABLES` (la vtable de `IOService` como
  calibración y las de las 17 bases de la familia, por su símbolo exportado; el generador rechaza una que la tabla no
  marque como exportada). Son constantes, así que la prueba de host usa exactamente las filas que compara el kext.
- `nvga_layout.cpp` pide a `OSMetaClass::getMetaClassWithName` el tamaño (`getClassSize`) y la base
  (`getSuperClass`) de cada clase, y lee cada vtable hasta su primera palabra nula.

**Reglas** (más estrictas que las de la referencia, porque la capa de NVGA es de una sola build, D-A2, y no hay forma de
saltarse la guardia):

| hallazgo | reference | NVGA |
|---|---|---|
| tamaño de clase distinto | rechaza (salvo `nvlayout=0`) | **rechaza**, sin excepción |
| clase de la tabla sin registrar | se cuenta | **rechaza**: es una clase que NVGA no puede comprobar |
| ninguna clase comparada | "unknown", sigue | **rechaza** |
| nombre de base distinto | se cuenta | se cuenta y se dice en el texto |
| vtable más corta o más larga | se informa, nunca rechaza | igual (el razonamiento de la referencia, en `reuse/nvaccel_vt_report.h`); el orden de ranuras ya lo prueba `check_vtable_obj.py` fuera de línea y la puerta de build fija la build |

**Orden en `probe`:** `nvga=1` → `nvgaccel=1` → **guardia de layout** → build = 25G342 → XnuNvgRM sobre la misma
función → `IOGraphicsAccelerator2::probe`. La guardia va antes de la puerta de build para que un arranque K1 diga
siempre qué encontró, también en una build que la siguiente puerta rechaza. En el arranque normal (sin `nvga=1`) no se
ejecuta nada de esto.

**Dónde se ve:** en el dispositivo PCI (un `probe` rechazado no deja instancia de NVGA) `nvga-layout` (empieza por `ok:`
o `refused:`) y `nvga-layout-vtables` (`same:`, `differ:` o `not compared:`); en el acelerador, `nvga-layout` otra vez;
y dos líneas `NVGA: layout de la familia` / `NVGA: vtables de la familia` en el log. En 25G342 el texto esperado es
`ok: 27 classes, 17 vtables; macOS 25G342 (Darwin 25.x.y)` **[H: medido solo en la nube con las filas de la tabla]**.

**Reutilizado de la referencia** (todo de Claude según `git blame` en la referencia, la referencia 7ae653db; cabecera Apache-2.0 y línea de
procedencia): la parte pura de `nvrm_layout.h` (`reuse/nvrm_layout_pure.h`) y la de `nvaccel_layout.h`
(`reuse/nvaccel_vt_report.h`), sin cambios, y su prueba (`host/reuse/test_layout_pure.cpp`, 40 brazos; se quita solo el
grupo que comparaba las tres copias de la referencia). La parte de kernel es propia de NVGA (`nvga_layout.cpp`): lee la capa
generada, no las cabeceras reconstruidas a mano de la referencia.

## 3. Quedarse cargado

Como el NVAccel de la referencia desde b03ad413: en el primer `start` que pasa el de la familia, NVGA toma una referencia sobre
su propio kext (`OSKextRetainKextWithLoadTag(kmod_info.id)`) y no la devuelve. El kernel descarga un kext con clases
IOService un minuto después de que desaparezca su última instancia, y `kmutil unload` pide lo mismo; NVGA deja datos
estáticos que los user clients que aún se cierran tras `stop()` escriben (`nvga-slots`, `nvga-selectors`), el veredicto
de la guardia y, desde A4/A5, callbacks entregados a NVGRM y NVGFramebuffer. `nvga-stay-loaded` dice `held` o
`not-obtained`. Un NVGA rechazado en `probe` o antes del `start` de la familia se descarga como siempre.

## 4. Publicación: Metal y OpenGL

Acordado con el hilo de NVGMetal ("Arrancar escritorio acelerado y juego Metal", 2026-12-05 00:20Z) y confirmado por el
integrador:

- **Cuándo:** igual que en A3m, solo tras el login, por root, con `nvga_ctl metal on` (`{"nvga-metal": true}`). Nada se
  publica en `start`: WindowServer, al arrancar en un K1 sin otra GPU, no pregunta a un acelerador sin pantalla por su
  dispositivo Metal. Se mantiene hasta que el hilo de NVGMetal diga otra cosa.
- **Qué plugin:** una lista cerrada en el kext; ninguna ruta llega desde el espacio de usuario.

  | clave | MetalPluginName | MetalPluginClassName | uso |
  |---|---|---|---|
  | `nvgmetal` (por defecto) | `../../../Library/GPUBundles/NVGMetal` | `NVGMTLDevice` | NVGMetal.bundle (ejecutable NVGMetal, id `com.theformidable.xnu-nvg.NVGMetal`) |
  | `referencia` | `../../../Library/GPUBundles/NVMTLDriver` | `NVMTLDevice` | solo diagnóstico (Isaac 22:50Z: nunca como arnés de A4–A6) |

  `{"nvga-metal-plugin": "nvgmetal" | "referencia"}` (root; `nvga_ctl publish referencia`) cambia la elección y, si Metal está
  armado, la vuelve a publicar en el acto. El acelerador publica la clave elegida en `nvga-metal-plugin`.
- **OpenGL:** `IOGLBundleName`, publicado y retirado junto con MetalPluginName, de otra lista cerrada:

  | clave | IOGLBundleName | uso |
  |---|---|---|
  | `apple` (por defecto) | `AppleMetalOpenGLRenderer` | el OpenGL de Apple sobre Metal, es decir, sobre NVGMetal |
  | `zink` | `NVKZinkGLDriver` | Zink como OpenGL, como en la referencia (commits 84ac9b66 y acfd65c6, nuestros) |

  Lista cerrada: `apple` (AppleMetalOpenGLRenderer, por defecto) y `nvgl` (`../../../Library/GPUBundles/NVGGL`,
  gl/gld/nvggl: el GL propietario de NVIDIA, primero como reenvío espía al de Apple). Se elige por root en caliente con
  `{"nvga-gl": "apple" | "nvgl"}` (`nvga_ctl publish nvgl` / `applegl`), que vuelve a publicar si Metal está armado; nunca
  por defecto. El acelerador publica la elección en `nvga-gl`. Si la familia pusiera el `IOGLBundleName` de Apple en
  `start`, NVGA solo lo cambia mientras se elige `nvgl` y lo repone al volver a `apple` o al desarmar Metal.

  Ojo con `zink`: el `NVKZinkGLDriver.bundle` de la referencia ejecuta Zink sobre su Vulkan NVK privado, no sobre el ICD
  propietario ni sobre NVGMetal, así que hoy es una opción de diagnóstico. Zink sobre el ICD propietario necesita un
  bundle nuevo; lo plantea el hilo de NVGMetal en F2. Hoy NVGMetal es solo cómputo (F1): con `apple`, una app que pida
  render recibe su `NSError`, y el OpenGL de Apple no será útil de verdad hasta F2.

## 5. El camino legado de WindowServer

Con el NVAccel de la referencia, WindowServer abría 7 superficies heredadas y un contexto 2D (NVGA-0 §2.6) **[DF]**. Qué les pide
en 25G342 no se ha visto nunca **[P]**, y en Tahoe el contexto 2D de la referencia no implementaba ningún blit (solo dejaba una
línea en el log) mientras el escritorio funcionaba **[C, referencia `nvaccel_stubs.h`]**. Por eso A6 no implementa nada a
ciegas:

- Cada ranura de `NVGASurface` y `NVGA2DContext` responde lo mismo que en A3m (0: falso, sin bits, sin trabajo), se cuenta
  en `nvga-slots` y se registra una vez en el log.
- Además se registran, sin locks, los argumentos que dicen qué se pide (`nvga_wsurf_stat`), publicados cada 2 s en
  `nvga-wsurf`: llamadas por ranura; para `submitSwapCopy`, el tipo de cada recurso (palabra de `+0x14` de
  `IOAccelResource2`, leída en el KC por A4 §7: `0xc0` es una IOSurface); para `blitCopy`/`blitFill`, tipos de origen y
  destino, número de rectángulos (total y máximo), los primeros 8 bytes del primer rectángulo del último blit (su
  layout es desconocido; solo se registra) y el color del último relleno; para `shapeSurface`, máscara, ancho y alto.
- **`submitSwapCopy`** es la única ranura cuyo trabajo se conoce: llevar el contenido de la superficie a pantalla. NVGA
  no tiene display pipe hasta A5, así que lo entrega a un sumidero (`struct nvga_swap_sink`, `nvga_wsurf.h`) que
  registra el paquete 3 con `nvgak::wsurf_set_swap_sink` desde `present_attach`. Se llama con el lock de la familia
  tomado y en el hilo de WindowServer: no puede esperar a la GPU. Sin sumidero se cuenta `swap-no-sink` y no se
  presenta nada, como hoy.

Con la traza del primer K1 con WindowServer sobre NVGA se decide qué implementar de verdad (copias por copy engine,
D-A10 y D-A12).

## 6. En la tarjeta: `nvga_ctl publish` y la secuencia K1

`nvga_ctl publish` (sin root) lee de ioreg y marca cada línea PASS/FAIL/INFO:

1. Dispositivo PCI: `nvga-layout` empieza por `ok:`; `nvga-layout-vtables` (INFO).
2. NVGAccelerator: `nvga-state` = `started`, `nvga-layout` igual a la del PCI, `nvga-stay-loaded` = `held`,
   `IOAccelRevision` = 2, `nvga-metal-plugin` y `nvga-gl` de sus listas.
3. Con `nvga-metal` armado, MetalPluginName, MetalPluginClassName e IOGLBundleName presentes y del plugin y el OpenGL
   elegidos; sin armar, ninguno de los tres.
4. `nvga-wsurf` entero (INFO).

Si NVGAccelerator no está, busca el veredicto que dejó un `probe` rechazado en el dispositivo PCI.

**Secuencia para el próximo K1 con este NVGAccelerator en el auxKC** (instalar en el auxKC necesita el visto bueno de
Isaac; sudo solo lo ejecuta Isaac; todo pasa por el coordinador y el hilo de arranque):

1. Antes del login (SSH): `nvga_ctl publish` → esperado PASS en 1 y 2, "sin Metal ni OpenGL publicados" en 3, y
   `nvga-wsurf` con lo que WindowServer haya pedido ya. `ioreg -r -c NVGAccelerator -l | grep -E 'nvga-|Metal|IOGL'`.
2. Tras el login: `sudo nvga_ctl metal on` y otra vez `nvga_ctl publish` → PASS en 3 con NVGMetal y
   AppleMetalOpenGLRenderer.
3. Tras usar el escritorio unos minutos (y, si el hilo de NVGMetal lo pide, una app Metal de cómputo): `nvga_ctl
   publish` y `ioreg -r -c NVGAccelerator -l` para `nvga-wsurf`, `nvga-slots` y `nvga-selectors`; guardar la salida.
4. `sudo nvga_ctl metal off` → PASS "sin Metal ni OpenGL publicados".
5. Solo si el hilo de NVGMetal lo pide: `sudo nvga_ctl publish referencia` para diagnóstico, y volver a `nvgmetal` al acabar.
   OpenGL de NVIDIA: `sudo nvga_ctl publish nvgl` (con `NVGGL.bundle` instalado, gl/gld/nvggl/nvggl_install.sh) y volver
   con `sudo nvga_ctl publish applegl`. Solo afecta a procesos OpenGL lanzados después.
6. Si `nvga-layout` dice `refused:`, NVGA no está: guardar `ioreg -l -p IOService -r -n` del dispositivo PCI de la GPU y
   `log show --last boot --predicate 'eventMessage CONTAINS "NVGA"'`.

## 7. Comprobado en la nube

- `host/run_host.sh`: lo de antes más `test_layout_pure` (40/40, el de la referencia) y `test_nvga_layout` (26/26: las 27
  clases crecidas y encogidas una a una, cada una ausente, cada vtable más corta y más larga, IOService sin calibrar,
  los textos y sus buffers, y el control de que el veredicto de la referencia habría dejado pasar una clase ausente), con ASan y
  UBSan **[DC]**.
- `kext/host_check.sh`: capa generada al día y vtables de la familia sin cambios (PASS); `nvga_wsurf.cpp` compila con
  los stubs del host.
- `rm/host/run_rm_host.sh` con open-gpu-kernel-modules 620.70.06: 86/86.
- Todas las unidades del kext compilan contra Kernel.framework de MacOSX11.3.sdk (`-mkernel -fapple-kext`);
  `check_kpi.py` sobre la unión de indefinidos: los símbolos nuevos (`OSKextRetainKextWithLoadTag`, `getClassSize`,
  `getSuperClass`, `getMetaClassWithName`, `osrelease`, las 18 vtables) son KPI o de la familia. Los únicos fuera de lista
  (`___cxa_atexit`, `___dso_handle`) ya salían en `NVGAccelerator.cpp` y `nvga_surf.cpp` con esta compilación de la nube
  y no en el Mac (lo comprueba `build_kext.sh`).
- `nvga_ctl_publish.c`: compila con `-Wall -Werror` contra los frameworks de MacOSX11.3.sdk.

**Falta:** compilar en el Mac con `kext/build_kext.sh` y `control/build_kext.sh` (hilo "Primer arranque con NVGRM
propio"), y la secuencia del §6 en un K1.

## 8. Pendiente fuera de este paquete

- `PerformanceStatistics` (utilización y VRAM medidas por el RM; el código de la referencia no es nuestro): necesita controles
  RM en `rm/` (paquete 2) y se publica cuando estén.
- `IOAccelDisplayPipeCapabilities`: solo cuando el display pipe de A5 haga flips de verdad (paquete 3).
- La regla "solo WindowServer con uid < 500 retrasa al compositor": del integrador.
- `MetalPluginName` desde el arranque: cuando el hilo de NVGMetal lo diga (F4).
- Zink sobre el ICD propietario (un bundle nuevo, no el de la referencia): hilo de NVGMetal, F2. La clave `zink` de NVGA ya
  existe; solo cambiaría el nombre del bundle en la lista.
