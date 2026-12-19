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

## Spindump del 17:08 (10 s, muestras de 10 ms, ventana en movimiento)

Hilo principal de WindowServer: 1.001 muestras. `native_surf_share` (escape `NVG_ESC_SURF_VRAM`) está en **572 (57 %)**, de las que 566 están dentro de NVGAccelerator. Simbolizado con atos contra el NVGAccelerator 0.6.52 instalado (mismo UUID) y el kernel (`ws-spin-main-simbolizado.txt`).

| Marco del kernel (bajo `NVGAUserClient::call`) | Muestras | % de las 566 | % del hilo |
| --- | --- | --- | --- |
| **Espera al copy engine**: `nvga_ce_copy_rows` → `nvga_rm_wait` → `thread_block` | 321 | **57** | 32 |
| **Copia por CPU a staging**: `nvga_ce_copy_rows` → `sys_copy` → `IOMemoryDescriptor::readBytes` → `_bcopy` | 113 | **20** | 11 |
| `be_client_of_task` (en `nvga_grant`, corriendo con interrupciones, marcos sin símbolo) | 80 | 14 | 8 |
| Cablear y soltar la memoria del usuario: `a4_copy_rows` → `IOGeneralMemoryDescriptor::prepare/wireVirtual/complete`, `upl_commit_range` | 45 | 8 | 4,5 |
| Otros | 7 | 1 | 0,7 |

Por rutas: `nvga_grant` → `ensure_vram` → `a4_copy_rows` 338 más `be_client_of_task` 80 (418 en total), y `cache_acquire` → `nvga_cpu_unlock` → `a4_copy_rows` 145. En el espacio de usuario, el candado `lock` de `nvg_vfd_surface_refresh` solo se ve en 7 muestras (`__psynch_mutexwait`). No aparecen IOAcceleratorFamily2 ni IOSurface en esta pila, y casi nada de XnuNvgRM: la espera es un `thread_block` dentro de `nvga_rm_wait`.

**Qué se lleva el tiempo:** una subida síncrona por superficie. La CPU copia las filas a un staging (`readBytes`), lanza el copy engine y duerme hasta que acaba. No es un cerrojo ni la familia.

**Ritmo:** el log del kernel escribe `0.6.38 superficie … escrita por CPU sin page-off … se vuelve a subir` una vez cada 1.024 casos (el número final es el contador). Con la ventana en movimiento: 1.024 en 4,4 s a las 17:02:36-40 (unas 230/s), 1.024 en 5,9 s a las 17:07:45-51 (unas 175/s) y 1.024 en 7,7 s a las 17:07:51-59 (unas 135/s). En reposo, 1.024 en unos 130 s. Son unas 130-230 subidas síncronas por segundo, cada una de unos 2-4 ms de hilo principal. Las líneas están en `nvga-escrita-por-cpu.txt`.

Además: 1.912 líneas `AN: superficie N plano N: el id es de otra IOSurface ahora; plano viejo retirado` en 15 min (hasta 383 por minuto).

Archivos nuevos: `ws-spin.txt.gz` (spindump entero), `ws-spin-main-simbolizado.txt`, `simboliza_spin.py`, `nvga-escrita-por-cpu.txt`.
