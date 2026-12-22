# gl/: NVGGL, el OpenGL propietario de NVIDIA en las apps

**Estado medido (19-dic-2026):** el OpenGL de las apps usó el GL propietario de NVIDIA 620.70.06 (`libnvidia-eglcore`), servido por `gl/gld/nvggl`. Esta evidencia es histórica y no demuestra aún ejecución de GL sobre 620.85.02. La versión 620.85.02 es ahora el objetivo de build/packaging; se debe repetir la validación de GL con sus bibliotecas extraídas antes de llamarla funcional.
- Lo usan todas las apps salvo los procesos del sistema; validado con Ajedrez, WebGL de Firefox y el proceso GPU de Firefox.
- Se instala con `sudo gl/gld/nvggl/nvggl_install.sh install`, o con `tools/tanda_final.sh instalar`.
- `NVGGL.apps` solo guarda las anulaciones, y `NVGGL_APPLE=1` deja un proceso en el GL de Apple.
- La primera ruta, Mesa Zink, se quitó el 22-dic (su diseño está en [historico](../docs/historico/00-diseno-gl-zink.md)).
- Falta: medir el GL de Apple sobre NVGMetal (G3, el respaldo), y Retina 2x.

| ruta | qué es |
|---|---|
| `gld/nvggl/` | NVGGL: el bundle y la librería que sirven el GL de NVIDIA ([README](gld/nvggl/README.md)) |
| `egl/`, `cgl/` | adaptación de EGL y CGL |
| `macos-24H241/` | nombres exportados de `AppleMetalOpenGLRenderer` (134) y GLEngine (20), leídos en el Mac |

Licencia: Apache-2.0. De la referencia solo se leyó la documentación y la estructura como guía; ningún archivo se copió.
