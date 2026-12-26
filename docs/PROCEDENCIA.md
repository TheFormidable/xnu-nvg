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

**Contador: C = 25 pendientes · B = 0 por verificar · 5 reescritos y revisados.**

## C, derivado (25)
Lista para quien reescribe: `tools/reescritura/copiados.txt`.

| Fichero | Qué tiene | Original en la referencia |
|---|---|---|
| `metal/shader/curves/curve_math.h` | copia entera | `nvk/curves/` |
| `metal/shader/curves/curve_float.h` | copia entera | `nvk/curves/` |
| `metal/shader/curves/curve_model_test.c` | copia entera | `nvk/curves/` |
| `kernel/audio/nmhda/Info.plist` | copia entera | `kexts/NMHDA/` |
| `kernel/audio/nmhda/build.sh` | copia entera | `kexts/NMHDA/` |
| `kernel/audio/nmhda/nmhda_gain.h` | copia entera | `kexts/NMHDA/` |
| `kernel/audio/nmhda/nmhda_topology.h` | copia entera (autor: Ersiter) | `kexts/NMHDA/` |
| `kernel/audio/nmhda/nmhda_topology.inc` | copia entera (autor: Ersiter) | `kexts/NMHDA/` |
| `kernel/audio/nmhda/nmhda_volume.h` | copia entera | `kexts/NMHDA/` |
| `kernel/audio/nmhda/nmhda_volume.cpp` | copia entera | `kexts/NMHDA/` |
| `kernel/display/patches/615-viewport-scaling.patch` | copia entera | `kexts/NVRM/patches/` |
| `kernel/audio/nmhda/nmhda.cpp` | copia con cambios (~200 de 299 líneas de código) | `kexts/NMHDA/nmhda.cpp` |
| `kernel/accel/kext/nvga_lock_owner.h` | adaptado | `kexts/NVRM/accel/nvaccel_lock_owner.h` |
| `kernel/nvgfb/src/nvgfb_core.c` | una función (L904-918) | `kexts/NVRMFB/fb/nvrm-fb-safety.h` |
| `kernel/nvgfb/src/nvgfb_audio.inc` | fragmento | `kexts/NVRMFB/fb/` |
| `kernel/nvgfb/src/nvgfb_modes.inc` | fragmento (tamaños girados) | `kexts/NVRMFB/fb/nvrm-fb.cpp` |
| `kernel/nvgfb/src/nvgfb_life.inc` | fragmento (rango de timings) | `kexts/NVRMFB/fb/nvrm-fb.cpp` |
| `tools/install/xnvg-bootguard.sh` | fragmento | `package/install.sh` |
| `metal/core/nvg_as_curve_boxes.comp` | adaptado | `nvk/curves/curve_aabb.comp` |
| `shader/nvvm_graphics/air2nvvm/mathlib/curve_rt.c` | usa el código de curvas copiado | `nvk/curves/` |
| `metal/frontal/NVGMTLTile.m` | método adaptado | `plugin/NVMTLObjects.m` |
| `metal/frontal/NVGMTLFrameGen.m` | método adaptado | `plugin/NVMTLMetalFXDLSS.m` |
| `kernel/accel/kext/nvga_layout.cpp` | estructura adaptada | `kexts/NVRM/nvrm_layout.h` |
| `shader/nvvm_graphics/air2nvvm/src/imageblock.cpp` | traducido (LGPL-3.0-or-later) | `translator/` |
| `shader/nvvm_graphics/air2nvvm/src/lower_simd.cpp` | disposición de carriles (LGPL-3.0-or-later, Anees Iqbal) | `translator/` |

## Solo método, sin texto copiado (no cuentan)
Conservan su nota hasta revisar la traducción: `kernel/xnu/kpi/nvxnu_kpi_iokit.cpp` (publicar "model"),
`metal/core/nvg_render_pass.inc` (tile), `shader/nvvm_graphics/air2nvvm/src/common.h` (declaración de tile),
`shader/nvvm_graphics/air2nvvm/fixtures/imageblock/strided.ll`.

## Retirado del árbol (26-dic)
`research/webgl/` llevaba material derivado de webs ajenas sin licencia: los MSL `msl/r0`–`r2`, los `vsbm/p0` (GLSL y
MSL), los volcados compilados `k1e.tgz` y `msl/runs/**/*.{blob,key,spv}`. Se quitó con un commit normal (sigue en el
historial de git). Quedan solo sombreadores nuestros: las etapas `tv`/`tf`/`tbi`/`tns`, un `vsbm/p0` propio nuevo y
los volcados `pb32*`/`pb55` de las sondas de `pb/`. Los comentarios que citan los ficheros retirados se refieren al historial.

## Material de prueba que viaja en el paquete (propio)
`metal/video/gpu/corpus/`: clips generados con `metal/video/gen_corpus.sh` a partir del patrón sintético `testsrc2` de
FFmpeg. `shader/nvvm_graphics/air2nvvm/fixtures/audit-src/`: fuentes Metal nuestras y su compilación.

## Por aclarar
- `tools/metaltest-dlss/metaltest.patch`: lleva líneas de contexto de MetalTest, que no está aquí; falta su licencia.
- `kernel/uvm/ukc/`: declara la API de Linux con implementación propia; macros, firmas y funciones cortas de
  `list.h` y constantes de `pci_regs.h` coinciden con las cabeceras de Linux (GPL-2.0). No auditado a fondo.

## Reescritos
[Método](REESCRITURA.md). Categoría A tras la revisión de parecido.

| Original | Reescrito | Especificación | Revisión de parecido |
|---|---|---|---|
| `kernel/nvgfb/include/nvgfb_cursor_scale.h` | 26-dic | [nvgfb_cursor_scale.md](reescritura/nvgfb_cursor_scale.md) | hecha (Auditar): solo firmas y especificación |
| `kernel/nvgfb/include/nvrm_audio_match.h` | 26-dic | [nvrm_audio_match.md](reescritura/nvrm_audio_match.md) | hecha (Auditar): solo interfaz y especificación |
| `shader/nvvm_graphics/air2nvvm/fixtures/tile/tile.ll` | 26-dic | [fixtures_ll.md](reescritura/fixtures_ll.md) | hecha (Auditar): solo forma AIR |
| `shader/nvvm_graphics/air2nvvm/fixtures/tile/tile_ms.ll` | 26-dic | [fixtures_ll.md](reescritura/fixtures_ll.md) | hecha (Auditar): solo forma AIR |
| `shader/nvvm_graphics/air2nvvm/fixtures/imageblock/shared.ll` | 26-dic | [fixtures_ll.md](reescritura/fixtures_ll.md) | hecha (Auditar): solo forma AIR |
