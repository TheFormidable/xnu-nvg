# Cuadrados negros en Strata: tercera ronda (23-dic, 03:21-03:33, arranque de 02:57)

## Reproducido una vez, sin modelo (03:21:50)
Strata 0.2.20 (compilación `wt-app`), VRAM 1,8 de 8 GB. Bloque negro de 512 px reales de ancho (tesela de WebKit, recortada por el borde de la ventana) con solo el rectángulo repintado del botón «Elegir un modelo». En pantalla y en la captura de ventana. Apareció al clicar en la barra lateral estando la ventana recién pasada al frente. Redimensionar la ventana lo quitó.

## Lo que NO lo reproduce
- `sonda_teselas.m` (IOSurface 512x512 escritas por CPU en CALayer): 800 cuadros con repintado parcial y 1500 recreando búferes, copiando el anterior con bloqueo de solo lectura y alternando purgeable: 0 píxeles cambiados en CPU, 0 negros en pantalla. (El caso `kIOSurfacePurgeableEmpty` no llegó a darse.)
- Modelo Qwen4-35B AD-Uncensored IQ2_XXS en VRAM (libre mínima 515 MB), cargado 3 veces y generando, con la ventana de Strata recorriendo pantallas y redimensionando: 0 negros (detector sobre captura completa cada ~4 s). Cargado con `strata-poly` por línea de órdenes, no desde el botón de Strata (su desplegable no se maneja en segundo plano).

## Registros
- 03:30:46 y 03:30:50, con la VRAM llena: `rmt refused` de WindowServer, `RM_MAP_MEMORY_DMA` 0x7f0000 estado 0x1f (`gpu_vaspace.c:1801`). `libnvg_abi` instalada trae el reintento con 64 KiB (`dma_map_fit`); no hay un segundo rechazo del reintento. Su línea va a stderr, así que el éxito no está visto directamente.
- 0 Xid, 0 errores de command buffer, 0 page-on/page-off fallidos, sin panic. `page-off-calls` 1616 -> 1734; `page-on-calls` 28263 -> 57385.

## Observado aparte
- En Modelos y Monitor la mitad baja de la barra lateral se ve con un degradado gris. No sé si es del diseño o de dibujo.

## Estado
Causa NO encontrada; no hay arreglo de driver todavía. La referencia no tiene un arreglo de teselas negras (su GPU de WebKit dibuja por software, como aquí).
Siguiente: repetir con el paso de Safari puesto (RONDA2.md): si WebKit.GPU usa NVGMetal y desaparece, la causa está en la ruta por CPU. Si vuelve a salir sin él, volcar la IOSurface de la tesela antes de redimensionar.
