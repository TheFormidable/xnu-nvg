# Medida P3 / page-on, K1 24H241, 2026-12-12 (NVGAccelerator 0.6.31, 14 min tras arrancar)

Sin sudo, sin instalar, sin reiniciar, sin matar procesos. Nadie movió ventanas: **falta la medida con movimiento/scroll**.
"Quieto" = sin tocar nada, pero la ventana de Claude estaba abierta y repintando (esta misma sesión).

- WindowServer: 41,2 % y 34,0 % de CPU (muestras 2 y 3 de `top`; la 1 no da CPU por intervalo). Claude Renderer 14,5 / 6,7 %, Claude GPU 7,8 / 2,8 %, kernel_task 6,2 / 5,7 %.
- page-on/page-off en 61 s: **0/s**. Totales desde el arranque: page-on 414 (751 MiB, 289 ms, máx. 12 ms), page-off 137 (216 MiB, 64 ms, máx. 2 ms), 0 fallos.
- ~26-28 flips/s; setCurrent 153-170/s; deviceCacheForIOSurface 102-113/s, todas "only +0x10 moved, no page-on".
- Planos de IOSurface distintos (pid+id+plano) desde el arranque, por los mensajes de NVGMetal: P1 106, P2 0, P3 44 (182 texturas P3; 180 por pitch, 2 por import rechazado). Los ids se reutilizan: es aproximado.
- P2 = 0 porque `metal/frontal/NVGMTLDevice.m:298` pone `NVG_PRESENT_NO_COPY_ROUTE=1` por defecto (dejaba ventanas viejas en el K1).
- El pitch de la memoria está alineado a 64 y el driver pide 128.

Ficheros: `rutas.md` (proceso/formato/tamaño/motivo), `p1.txt`, `tasas-idle.txt`, `idle-top.txt`, `idle-ioreg-*.txt.gz`, `log-*.txt`, guiones.
Los mensajes salen al crear la textura, no por fotograma: no miden cuánta CPU gasta cada superficie P3.
