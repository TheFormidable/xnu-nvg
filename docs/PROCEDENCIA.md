# Procedencia

Dónde viene cada fichero que no es solo nuestro. Comparación automática del 26-dic contra la referencia (todo su
historial), el fork, el traductor LGPL, los módulos abiertos de NVIDIA y las cabeceras de Linux, más las notas de las
propias cabeceras. No es una revisión humana ni detecta toda traducción; el historial antiguo de este repo no se ha
comparado. Casi todo el código se escribió con asistencia de IA y no se puede descartar que el modelo conociera la
referencia.

## Categorías
- **A, independiente**: sin parecido detectado. Es todo lo que no aparece en B ni en C.
- **B, reescritura por verificar**: reescrito con IA; conserva el aviso hasta la revisión de parecido.
- **C, derivado**: conserva partes de la referencia; mantiene aviso y licencia. La excepción NVIDIA no lo cubre.

No se quita el aviso de un derivado solo porque se haya reescrito.

**Contador: C = 1 pendiente · B = 0 por verificar · 19 reescritos y revisados.**

## C, derivado (1)
- `shader/nvvm_graphics/air2nvvm/src/tile_function.cpp` (traducción de las funciones de tile). El 1-ene se comparó a mano
  con la referencia: está escrito sobre LLVM IR y no en texto, pero sigue sus mismos pasos y rechazos, con varios mensajes
  casi iguales. Era una adaptación entre lenguajes, que la comparación por tokens no ve. Se separó de `module.cpp` con su
  aviso y se reescribe desde [tile-function.md](reescritura/tile-function.md).

El 30-dic los trozos copiados de seis ficheros mixtos pasaron a ficheros propios (solo movidos) con su especificación; el
resto de esos ficheros solo coincide en firmas y estructuras de las API de Apple, y por eso ya no llevan el aviso.

## Comparados a mano el 1-ene: independientes
Llevaban una nota de «método» y ya no: `kernel/xnu/kpi/nvxnu_kpi_iokit.cpp` (publicar "model": coincide solo la llamada de
IOKit), `metal/core/nvg_render_pass.inc` (tile: misma idea, otra estructura; las texturas gemelas son nuestras) y
`shader/nvvm_graphics/air2nvvm/fixtures/imageblock/strided.ll` (prueba propia).

## Escrito por nosotros en un fork de la referencia (no cuenta)
`metal/core/nvg_texrc.h`, `kernel/accel/kext/nvga_layout_pure.h` y `kernel/accel/kext/nvga_vt_report.h`, con sus pruebas: todas sus
líneas son de TheFormidable o Claude según `git blame` en ese fork. El 1-ene pasaron de `reuse-own/` y `reuse/` a su sitio
definitivo, y se borraron las otras 16 cabeceras de esas carpetas, que el driver no usaba.

## Retirado del árbol (26-dic)
`research/webgl/` llevaba material derivado de webs ajenas sin licencia: los MSL `msl/r0`–`r2`, los `vsbm/p0` (GLSL y
MSL), los volcados compilados `k1e.tgz` y `msl/runs/**/*.{blob,key,spv}`. Se quitó con un commit normal (sigue en el
historial de git). Quedan solo sombreadores nuestros: las etapas `tv`/`tf`/`tbi`/`tns`, un `vsbm/p0` propio nuevo y
los volcados `pb32*`/`pb55` de las sondas de `pb/`. Los comentarios que citan los ficheros retirados se refieren al historial.

## Material de prueba que viaja en el paquete (propio)
`metal/video/gpu/corpus/`: clips generados con `metal/video/gen_corpus.sh` a partir del patrón sintético `testsrc2` de
FFmpeg. `shader/nvvm_graphics/air2nvvm/fixtures/audit-src/`: fuentes Metal nuestras y su compilación.

## Borrado sin reescribir (30-dic)
NMHDA (`kernel/audio/nmhda/`) y su enlace en NVGFramebuffer salieron en 313009f6; para recuperarlos: `git revert 313009f6`.
El audio HDMI/DP lo lleva VoodooHDA, **sin probar en Sequoia**.

## Por aclarar
- `tools/metaltest-dlss/metaltest.patch`: lleva líneas de contexto de MetalTest, que no está aquí; falta su licencia.
- `kernel/uvm/ukc/`: declara la API de Linux con implementación propia; macros, firmas y funciones cortas de
  `list.h` y constantes de `pci_regs.h` coinciden con las cabeceras de Linux (GPL-2.0). No auditado a fondo.

## Reescritos
[Método](REESCRITURA.md). Categoría A tras la revisión de parecido. La comparación es por tokens: no detecta una
traducción entre lenguajes; para eso vale que quien escribió no abrió el original.

| Original | Reescrito | Especificación | Revisión de parecido |
|---|---|---|---|
| `kernel/nvgfb/include/nvgfb_cursor_scale.h` | 26-dic | [nvgfb_cursor_scale.md](reescritura/nvgfb_cursor_scale.md) | hecha (Auditar): solo firmas y especificación |
| `kernel/nvgfb/include/nvrm_audio_match.h` | 26-dic | (retirado el 30-dic con NMHDA) | — |
| `shader/nvvm_graphics/air2nvvm/fixtures/tile/tile.ll` | 26-dic | [fixtures_ll.md](reescritura/fixtures_ll.md) | hecha (Auditar): solo forma AIR |
| `shader/nvvm_graphics/air2nvvm/fixtures/tile/tile_ms.ll` | 26-dic | [fixtures_ll.md](reescritura/fixtures_ll.md) | hecha (Auditar): solo forma AIR |
| `shader/nvvm_graphics/air2nvvm/fixtures/imageblock/shared.ll` | 26-dic | [fixtures_ll.md](reescritura/fixtures_ll.md) | hecha (Auditar): solo forma AIR |
| `metal/shader/curves/curve_math.h` | 30-dic | [curvas.md](reescritura/curvas.md) | hecha (GPL, 30-dic): solo operaciones vectoriales básicas |
| `metal/shader/curves/curve_float.h` | 30-dic | [curvas.md](reescritura/curvas.md) | borrado, sin sustituto |
| `metal/shader/curves/curve_model_test.c` | 30-dic | [curvas.md](reescritura/curvas.md) | hecha (GPL, 30-dic): solo inclusiones y andamiaje |
| `metal/core/nvg_as_curve_boxes.comp` | 30-dic | [curvas.md](reescritura/curvas.md) | hecha (GPL, 30-dic): solo interfaz con `nvg_rt.c` y fórmula pública |
| `shader/nvvm_graphics/air2nvvm/mathlib/curve_rt.c` | 30-dic | [curvas.md](reescritura/curvas.md) | hecha (GPL, 30-dic): solo firma y formato de la tabla (nuestros) |
| `kernel/display/patches/615-viewport-scaling.patch` (ahora `viewport-scaling.patch`) | 30-dic | [display-615.md](reescritura/display-615.md) | hecha (GPL, 30-dic): coincide el contexto de NVIDIA (MIT) y los nombres obligados |
| `kernel/accel/kext/nvga_lock_owner.h` | 30-dic | [lock-owner.md](reescritura/lock-owner.md) | hecha (GPL, 30-dic): solo firmas de sus llamadores |
| `kernel/accel/kext/nvga_layout.cpp` | 30-dic | [layout-kext.md](reescritura/layout-kext.md) | hecha (GPL, 30-dic): solo inclusiones y declaraciones que exigen las tablas generadas |
| `shader/nvvm_graphics/air2nvvm/src/imageblock.cpp` | 30-dic | [imageblock.md](reescritura/imageblock.md) | hecha (GPL, 30-dic): sin parecido con la referencia ni el traductor |
| `kernel/nvgfb/src/nvgfb_vibrance.inc` | 30-dic | [nvgfb_vibrance.md](reescritura/nvgfb_vibrance.md) | hecha (GPL, 30-dic): solo la firma; pesos BT.709 públicos |
| `kernel/nvgfb/src/nvgfb_rotsizes.inc` | 30-dic | [nvgfb_rotsizes.md](reescritura/nvgfb_rotsizes.md) | hecha (GPL, 30-dic): solo nombres de IOKit |
| `kernel/nvgfb/src/nvgfb_timing.inc` | 30-dic | [nvgfb_timing.md](reescritura/nvgfb_timing.md) | hecha (GPL, 30-dic): coinciden campos de Apple y valores límite (datos) |
| `tools/install/xnvg-bootguard-ws.sh` | 30-dic | [xnvg-bootguard-ws.md](reescritura/xnvg-bootguard-ws.md) | hecha (GPL, 30-dic): solo órdenes de NVRAM de nuestro protocolo |
| `metal/frontal/NVGMTLTileBindings.inc` | 30-dic | [NVGMTLTileBindings.md](reescritura/NVGMTLTileBindings.md) | hecha (GPL, 30-dic): coinciden las firmas de Metal y sus reenvíos de una línea |
| `metal/frontal/NVGMTLFrameGenHistory.inc` | 30-dic | [NVGMTLFrameGenHistory.md](reescritura/NVGMTLFrameGenHistory.md) | hecha (GPL, 30-dic): solo nombres de propiedades e interfaz |
| `shader/nvvm_graphics/air2nvvm/src/lower_simd.cpp` | 30-dic | [lower_simd.md](reescritura/lower_simd.md) | hecha (GPL, 30-dic): sin parecido con la referencia ni el traductor |
