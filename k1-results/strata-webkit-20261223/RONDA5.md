# Ronda 5 (23-dic ~14:06-14:14, tras reinicio21, kext con el diag de page-off)

- Strata 0.2.39, 2 cargas del modelo con el boton (+descarga): negro las dos veces
  (1a: franja superior en x>=512, ~14:07; 2a: tesela lateral y>=512, ~14:09). Sigue tras descargar.
- "diag: page-off of a small plane": 257 en ambas tomas, ninguno desde las 13:15 salvo 1 linea (13:15:50).
  => DESCARTADA la hipotesis de que un page-off pisa la tesela.
- rmt refused 61 sin cambios durante las cargas; 0 Xid.
- "escrita por CPU sin page-off" 120 -> 257 (lineas muestreadas; contador de re-subidas >230000).
- PolyStrata (wt-app): sin negros recorriendo Inicio/Monitor/Modelos; no se cargo modelo (pide bajar 58 GB).
- Pista (sin confirmar): copia de VRAM vieja: el plano se sube antes de que WebKit acabe de pintar y
  WindowServer no vuelve a pedir grant, asi que no se resube hasta que la zona se repinta.
  Siguiente paso: registrar en nvga_surf el seed al grant y al unlock de planos 1048576/778240 B.
- Capturas solo en pantalla/ventana; la IOSurface sigue sin poder volcarse.
