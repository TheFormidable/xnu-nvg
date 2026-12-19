# Medición PA4 (commit de NVGMetal en WindowServer) — 19-dic, reinicio13

- Primer intento (17:00): sin sample, porque `sudo -n` pide contraseña. Isaac lo sacó a las 17:02 moviendo una ventana: `ws-sample.txt` (10 s, 8.051 muestras por hilo, 22 hilos, 167.097 en total).
- Log unificado de WindowServer, últimos 10 min: 1.325 líneas de NVGMetal/present, **0** con contadores `reader_waits`, `reader_wait_ns` o `holds` (no se registran en este build).
  - 1.082 `IOSurface N plane N imported` (P1, filas de 1024-3584 B).
  - 213 `another texture on the memory this process imported already`.
  - 3 `idle: kept memories given back`; algunas `ws function` de WindowServer.

Archivos: `ws-log-nvgmetal.txt` (log filtrado), `log-resumen.txt` (líneas agrupadas).

## Sample del 17:02 (ventana en movimiento)

Inclusivo: muestras en las que la función está en la pila. Hilo principal = `ws_main_thread` (8.051); el hilo render-server de CoreAnimation no pasa por NVGMetal.

| Función | Muestras | % de WS (167.097) | % del hilo principal |
| --- | --- | --- | --- |
| nvg_present_commit | 2.559 | 1,53 | **31,78** |
| ↳ k_refresh → nvg_vfd_surface_refresh → native_surf_share → IOConnectCallStructMethod (mach_msg2_trap) | 2.274 | 1,36 | **28,24** |
| ↳ k_state → nvga_call (IOKit) | 64 | 0,04 | 0,79 |
| nvg_cb_commit | 8 | 0,00 | 0,10 |
| collect, nvg_hz_written | 1 cada una | 0,00 | 0,01 |
| commit_main, refresh_used, wait_foreign_writers, alias_barrier, p2_copies, p3_copies, plane_ready | 0 | 0 | 0 (o inlinadas) |
| nanosleep (bajo wait_foreign_writers) | 0 | 0 | 0 |

NVGMetal por hilo: principal 2.838 (35 %); hilos de trabajo propios `submit_main` 7.980, `done_main` 7.327 e `idle_main` 8.051, casi todo esperando (`cond_wait`, `xnvg_kernel_wait`).

Top 10 propias (inclusivo, sobre 167.097; casi todo son hilos dormidos): libnvg_abi `cond_wait` 32.146 (19,2 %), `nvg_guest_poll` 9.455, `nvg_guest_event_poll` 9.433, `nvg_vfd_event_poll` 9.426, NVGMetal `idle_main` 8.051, `submit_main` 7.980, `done_main` 7.327, libnvg_abi `native_event_wait` 7.326, `rmt_xnvg_count_wait` 7.326, `xnvg_kernel_wait` 7.324.

**Conclusión:** en este build el coste de PA4 no está en recorrer superficies ni en el sondeo (`wait_foreign_writers`/`nanosleep` = 0), sino en **la llamada síncrona al kernel `NVG_ESC_SURF_VRAM` por superficie** desde `k_refresh` (28 % del hilo principal, esperando en `mach_msg`). Además, `nvg_vfd_surface_refresh` (`native/vfd.c:4745`) la hace con el candado global `lock` tomado (R4) y recorre los objetos en lineal. Candidatos: refrescar solo las superficies que cambiaron o agrupar en un solo escape, y soltar `lock` antes de IOKit.

`analiza_sample.py` rehace las cuentas: `python3 -I analiza_sample.py ws-sample.txt`.
