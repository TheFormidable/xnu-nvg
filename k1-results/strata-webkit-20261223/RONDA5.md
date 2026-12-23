# Ronda 5 (23-dic ~14:06-14:14, tras reinicio21, kext con el diag de page-off)

- Strata 0.2.39, 2 cargas del modelo con el boton (+descarga): negro las dos veces
  (1a: franja superior en x>=512, ~14:07; 2a: tesela lateral y>=512, ~14:09). Sigue tras descargar.
- CORRECCION: el page-off NO queda descartado. El diag solo registra los primeros 256 y luego 1 de cada 256
  (nvga_core.c diag_pageoff), ya agotados a las 12:53. page-off-calls: 6175 (13:03) -> 7097 (14:07) -> 7109 (14:10).
  Siguiente paso: que el diag registre todos los de planos de 1048576/778240 B (o rearmarlo).
- rmt refused 61 sin cambios durante las cargas; 0 Xid.
- "escrita por CPU sin page-off" 120 -> 257 (lineas muestreadas; contador de re-subidas >230000).
- PolyStrata (wt-app): sin negros recorriendo Inicio/Monitor/Modelos; no se cargo modelo (pide bajar 58 GB).
- Pista (sin confirmar): copia de VRAM vieja: el plano se sube antes de que WebKit acabe de pintar y
  WindowServer no vuelve a pedir grant, asi que no se resube hasta que la zona se repinta.
  Siguiente paso: registrar en nvga_surf el seed al grant y al unlock de planos 1048576/778240 B.
- Capturas solo en pantalla/ventana; la IOSurface sigue sin poder volcarse.

## Nube (19:40Z)
- Fallo real hallado y arreglado: una textura solo leida en dos layouts contaba como escrita por la GPU
  (nvg_exec `has_write` de la transicion) -> presentacion la marcaba DIRTY -> una escritura CPU posterior
  no se volvia a subir (nvga_cpu_wrote la rechaza) y un page-off podia pisarla. test_exec: fallaba y ahora pasa.
  SIN confirmar que sea la causa de los negros (validar en el proximo reinicio).
- Kext: registra todos los page-off de teselas (1048576/778240 B) y cada escritura CPU no re-subida.
