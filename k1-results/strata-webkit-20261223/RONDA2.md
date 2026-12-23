# Cuadrados negros en Strata: segunda ronda (23-dic, 03:12, arranque de 02:57)

Strata 0.2.39 (compilación de `wt-strata`), sin cargar modelo, con cerrojo de GPU. Recorrido: chat, chat nuevo, Descargas, Tareas, Monitor (resumen y detallado, con scroll), Modelos (con scroll), barra plegada, dos tamaños de ventana. Capturas de ventana y de pantalla completa.

- **No se vio ningún cuadrado negro.** El menú «Más» no se abrió (no se puede en segundo plano).
- Con la ventana tapada, las animaciones de WebKit se congelan (se ve el velo sin el panel); al pasarla al frente se dibuja bien.
- `webkit_gpu_check.sh`: PASS antes de abrir Strata; **FAIL** después (2 rechazos: `com.apple.WebKit.GPU` no puede cargar NVGMetal). Confirmado en este arranque.
- En los registros: 0 `rmt refused`, 0 `REFUSED`, 0 errores de command buffer, 0 Xid, sin panic. Sin fallos de IOSurface de WindowServer.
- Aparte, sin relación demostrada con los cuadrados:
  - `strata-desktop`: `ALLOC_MEMORY` 0xc0384627 devuelve errno 95 (`NVG_SYSMEM_RESULT rc=-1`, flags 0x1010 y 0x2010, 4 KiB). Es el X4 de `docs/AUDITORIA-REFERENCIA.md` («hecho en CPU, falta GPU»).
  - Kernel: 514 «host pages of a plane not wired for writing: copied through staging» y 6 «escrita por CPU sin page-off, se vuelve a subir» (nvga_surf.cpp). Hipótesis, sin probar: sin Metal, WebKit.GPU dibuja por CPU y una subida perdida dejaría un bloque negro.

`csrutil status`: configuración propia con `Filesystem Protections: disabled` y authenticated-root desactivado; Preboot está montado con escritura. El paso de Safari puede escribir ahí. No se ejecutó `install`; estado actual: `off`.

Activar (luego salir y volver a abrir Safari/Strata):

    sudo /Users/ike/xnu-nvg-work/wt-cuadros/metal/install/nvgmetal_safari.sh install

Deshacer:

    sudo /Users/ike/xnu-nvg-work/wt-cuadros/metal/install/nvgmetal_safari.sh remove

Comprobar (con Strata recién abierta):

    bash /Users/ike/xnu-nvg-work/wt-cuadros/metal/install/webkit_gpu_check.sh 1
