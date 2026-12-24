# Lentitud al abrir «Nueva pestaña» (Brave)

Para después de reinicio15. Prueba de GPU: toma el cerrojo `~/xnu-nvg-work/.gpu-lock`. Usa un Brave aislado (perfil en `/tmp/brave-pestanas`), no el perfil de Isaac.

```
~/xnu-nvg/tools/pestanas/pestanas.sh
```

Por defecto: 10 pestañas una a una + ráfaga de 8, 3 repeticiones, modos `gpu` (nuestra pila) y `sw` (`--disable-gpu`). Argumentos: `SEQ RAFAGA REPETICIONES "modos"`.

Mide por pestaña el retraso hasta el renderer, FCP y load (desde la orden); por fase, CPU de los procesos GPU/renderer/browser y fluidez (rAF 3 s). Durante la ráfaga toma `sample` del proceso GPU y del browser (pilas). Guarda contexto del arranque (env.txt, kexts, boot-args, nvg-gpu, carga, térmica) y el log NVG/Xid de cada vuelta.

Salida en `~/xnu-nvg-work/k1-results/pestanas-FECHA/` con `RESUMEN.txt`. Comparar dos arranques o ajustes: `tools/pestanas/comparar.py DIR_A DIR_B`.

Cómo leerlo: si `gpu` va mucho peor que `sw`, la causa está en nuestra pila; mirar las pilas de `*.sample-gpu.txt`. Para separar `env.txt` (NVG_CRASH_LOG, NVG_HANG_TRACE), repetir con esas líneas quitadas y comparar con `comparar.py`.

## Páginas a pocos fps (`traza.sh`)

`~/xnu-nvg/tools/pestanas/traza.sh [URL] ["modos"]`: fps de la página quieta y con scroll, y traza de Chromium, con varias configuraciones: `gpu`, `sw`, `gl` (ANGLE sobre el GL de NVIDIA, sin NVGMetal), `ganesh` (sin Graphite), `sincomp`, `sinvsync`. El modo que recupera los fps señala la capa; `*.resumen.txt` dice qué paso de cada cuadro tarda.
