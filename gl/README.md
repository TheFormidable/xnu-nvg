# gl/: NVGGL, el OpenGL propietario de NVIDIA en las apps

**Estado (28-dic-2026):** el OpenGL de las apps usa el GL propietario de NVIDIA (`libnvidia-eglcore`), servido por `gl/gld/nvggl`, sobre 620.85.02; pasa las tandas en la RTX 5050 (reinicio36, Sequoia).

- Lo usan todas las apps salvo los procesos del sistema; validado con Ajedrez, WebGL de Firefox y el proceso GPU de Firefox.
- Se instala con `sudo gl/gld/nvggl/nvggl_install.sh install`, o con `tools/tanda_final.sh instalar`.
- `NVGGL.apps` solo guarda las anulaciones, y `NVGGL_APPLE=1` deja un proceso en el GL de Apple.
- La primera ruta, Mesa Zink, se quitó el 22-dic (su diseño está en el historial de git).
- Falta: Retina 2x (el monitor no lo permite) y presentar sin la copia extra (PC3).

| ruta | qué es |
|---|---|
| `gld/nvggl/` | NVGGL: el bundle y la librería que sirven el GL de NVIDIA ([README](gld/nvggl/README.md)) |
| `egl/`, `cgl/` | adaptación de EGL y CGL |
| `macos-24H241/` | nombres exportados de `AppleMetalOpenGLRenderer` (134) y GLEngine (20), leídos en el Mac |

Licencia: GPL-3.0-only. De la referencia solo se leyó la documentación y la estructura como guía; ningún archivo se copió.
