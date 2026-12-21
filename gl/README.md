# gl/: NVGGL, el OpenGL propietario de NVIDIA en las apps

**Estado medido (19-dic-2026):** el OpenGL de las apps usó el GL propietario de NVIDIA 620.70.06 (`libnvidia-eglcore`), servido por `gl/gld/nvggl`. Esta evidencia es histórica y no demuestra aún ejecución de GL sobre 620.85.02. La versión 620.85.02 es ahora el objetivo de build/packaging; se debe repetir la validación de GL con sus bibliotecas extraídas antes de llamarla funcional.
- Lo usan todas las apps salvo los procesos del sistema; validado con Ajedrez, WebGL de Firefox y el proceso GPU de Firefox.
- Se instala con `sudo gl/gld/nvggl/nvggl_install.sh install`, o con `tools/tanda_final.sh instalar`.
- `NVGGL.apps` solo guarda las anulaciones, y `NVGGL_APPLE=1` deja un proceso en el GL de Apple.
- La ruta Mesa Zink de las secciones de abajo fue el primer diseño y queda como histórico.
- Falta: medir el GL de Apple sobre NVGMetal (G3, el respaldo), y Retina 2x.

| ruta | qué es | estado |
|---|---|---|
| `vkloader/` | `libvulkan.1.dylib` de NVGGL: las entradas de loader que Zink resuelve (`vkGetInstanceProcAddr`, `vkCreateInstance`, ...), respondidas con el `vkGetInstanceProcAddr` del driver vía `nvg_runtime_vk`. Sin loader Khronos, sin capas, sin fallback | hecho, prueba de host (`sh gl/vkloader/test_loader.sh`, ASan/UBSan y TSan); el proveedor NGI solo compila aquí y corre en el Mac |
| `caps/` | requisitos de Zink por versión de GL (`gl-requirements.json`) contra los datos medidos del driver (`check_gl_claims.py`); `gl-claims-620.70.06.json` es el techo de lo que se puede reclamar | hecho: ningún nivel refutado, candidato máximo GL 4.6, **0 reclamos activos** |
| `zink/` | `build_zink.sh` y `mvk-shim`: Mesa Zink sin parchear (25.3.6), cabeceras MoltenVK que no definen `MVK_VERSION` | compila en el Mac |
| `gld/` | GL3a: `gen_dispatch.py` genera de `gliDispatch.h` y `CGLMacro.h` del SDK (solo cabeceras públicas) los thunks que llenan la tabla de despacho de un contexto con las entradas de Mesa/Zink, y `dispatch-map.json` con los miembros que ningún nombre GL alcanza | hecho con cabeceras de prueba (`sh gl/gld/test/run.sh`); sin correr contra el SDK real |
| `macos-24H241/` | nombres exportados de `AppleMetalOpenGLRenderer` (134) y GLEngine (20), leídos en el Mac | dato para GL3 |

Pruebas: `python3 -I gl/caps/test_check_gl_claims.py`, `python3 -I gl/caps/check_gl_claims.py`, `sh gl/vkloader/test_loader.sh`
(las tres están en la CI de host).

Licencia: Apache-2.0. Del referencia solo se leyó la documentación y la estructura como guía; ningún archivo se copió.
