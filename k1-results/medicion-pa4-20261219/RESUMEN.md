# Medición PA4 (commit de NVGMetal en WindowServer) — 19-dic, reinicio13

- Sample: **no hecho**. `sudo -n sample` pide contraseña y `sample` sin sudo no puede abrir WindowServer (proceso de root). Sin porcentajes por función.
- Escritorio: en reposo durante la medida (17:00, nadie movía ventanas).
- Log unificado de WindowServer, últimos 10 min: 1.325 líneas de NVGMetal/present, **0** con contadores `reader_waits`, `reader_wait_ns` o `holds` (no se registran en este build).
  - 1.082 `IOSurface N plane N imported` (P1, filas de 1024-3584 B).
  - 213 `another texture on the memory this process imported already`.
  - 3 `idle: kept memories given back`; algunas `ws function` de WindowServer.
- Para tener el sample: Isaac corre en Terminal `sudo /usr/bin/sample WindowServer 10 1 -file /tmp/ws-sample.txt` moviendo una ventana, o se habilita `sample` en sudoers.

Archivos: `ws-log-nvgmetal.txt` (log filtrado), `log-resumen.txt` (líneas agrupadas).
