# NGX en xnu-nvg: problemas conocidos

## 1. Fuga acotada: 2 descriptores (un pipe) por cada NVSDK_NGX_VULKAN_Init

**Estado:** corregida y validada físicamente (2026-12-04). El `fork` de `LaunchNGXUpdater` (core+0xaa562) recibe un
hijo real (`nvg-exec-child`, `posix_spawn`) que intenta el `execvp` y escribe el errno en el pipe como el hijo de Linux;
NGX sigue su camino normal y cierra el pipe. Detalle y desensamblado: [docs/historico/diseno/launch-ngx-updater.md](../../docs/historico/diseno/launch-ngx-updater.md).
No se parchea la librería de NVIDIA.

**Validación física (k1leak1, 12.º arranque K1 sobre NVGRM, RTX 5050, `tools/cuinit/cuinit.sh k1leak1 3479
cycles=3,fdtrace`): PASS, 0 Xid.** Tres líneas `NVG_FORK_EXEC site=LaunchNGXUpdater`, ninguna `NVG_FORK_EXEC_REFUSED`
y ya no aparece `NVG_OPTIONAL_REFUSED fork`. NGX registra «child failed to exec nvidia-ngx-updater, errno=2». Los
descriptores quedan en 32/32/32 en los tres ciclos (antes 34/36/38) y no queda ningún pipe abierto.

**Qué pasa.** En `NGXInitContext`, el core `libnvidia-ngx.so.620.70.06` intenta lanzar `nvidia-ngx-updater` para los
«archivos independientes de la app», aunque `__NGX_DISABLE_UPDATER=1` desactiva la OTA de snippets (el log dice
«OTA disabled by environment» y aun así llama a `LaunchNGXUpdater`). `LaunchNGXUpdater` hace `pipe2`, `fcntl(FD_CLOEXEC)`
y `fork`. xnu-nvg rechaza `fork` en el invitado (`NVG_OPTIONAL_REFUSED fork`), NGX registra «failed to fork process in
order to launch nvidia-ngx-updater!» y sigue, pero su camino de error no cierra el pipe.

**Evidencia (res1c, 2026-12-04, RTX 5050, guarda limpia).** `NVG_NGX_CYCLES=5 NVG_FD_TRACE=1 NVG_PROBE_PHASES=79`:
- En cada ciclo, `pipe2` desde `libnvidia-ngx.so.620.70.06+0xaa520` crea un par que nunca se cierra (46/47, 48/49,
  50/54, 55/56 y 57/58). El otro `pipe2` de cada ciclo (fd 42/43) sí se cierra.
- Los descriptores host suben 2 por ciclo (34, 36, 38, 40, 42). Los sockets (5), los descriptores RM vivos (58) y
  los hilos (3) no cambian entre ciclos.
- La RSS sube +146, +31, +22 y +7 MB entre ciclos, así que tiende a estabilizarse.
- Las funciones NGX pasan en los 5 ciclos: SR, DLAA, modos, RR, FG y MFG.
- Logs: `tools/cuinit/runs/s148-res1c/probe.log` y `tools/cuinit/runs/s148-res1b/probe.log` (líneas `RES_FD`).

**Lo mismo sobre NVGRM (k1cyc1, 12.º arranque K1, 2026-12-04, sin el RM ni el UVM de la referencia).**
`tools/cuinit/cuinit.sh k1cyc1 3479 cycles=3,fdtrace` da rc 1 solo por el detector `NGX_CYCLES LEAK`. Hay 0 Xid y los tres
ciclos pasan enteros. Los fds suben 34, 36 y 38, y cada ciclo deja el par de `pipe2` del mismo llamador del core NGX
(46/47, 48/49 y 50/54, las líneas `NVG_FD op=pipe2 ... caller=...f520`), mientras el otro par (42/43) se cierra.
Sockets (5), `rm_live` (58) e hilos (3) se mantienen estables. Es la misma fuga, no una regresión de NVGRM. Datos: archivo local del laboratorio anterior (ruta no disponible).

**Impacto.** 2 fds por cada NGX Init. Un juego inicializa NGX una vez por proceso. En Linux este camino no se da:
`fork` funciona, el `exec` falla en el hijo (el updater no está instalado) y el padre cierra el pipe.

**Corrección (antes backlog b).** `native/fork_exec_bridge.c` reconoce solo ese sitio (dirección de retorno dentro
del módulo con la SHA-256 verificada) y no ejecuta código del invitado en el hijo: ver
[docs/historico/diseno/launch-ngx-updater.md](../../docs/historico/diseno/launch-ngx-updater.md). Cualquier otro `fork` del invitado se sigue rechazando igual.

## 2. DLSS UltraQuality no disponible

`NGX_DLSS_GET_OPTIMAL_SETTINGS` con PerfQuality 4 (UltraQuality) devuelve render 0x0 en el snippet 310.9.16. Se informa
como no disponible; no es un fallo de xnu-nvg.

## 3. Ray Reconstruction necesita varios cuadros

RR es un denoiser temporal. Con el patrón sintético, la media del azul tarda unos 8 cuadros en entrar en 0.02 de la
referencia, y a los 16 el error medio es 0.005. La sonda usa `NVG_RR_FRAMES=16` y evalúa el último cuadro.
