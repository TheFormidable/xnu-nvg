# brave-traza 22-dic 16:44 (reinicio19), con la traza D5b en el proceso GPU de Brave, 0 Xid

rAF de esta pasada no vale: también --disable-gpu dio 7 fps con huecos de 18 s (ventana tapada o en reposo); la buena
es la de 16:36 (gpu 18/15 fps, sw 65/72). La traza sí vale (2560 command buffers, us p50/p90/p99):
commit->submit 39/62/116; vkQueueSubmit2 24/776/2543; submitted->seen done 552/2542/5723;
completion handlers 1518/3260/11181; commit gap 3908/8039/28056. Sin presents propios (Chrome entrega por IOSurface).
Lectura: unos 16 command buffers por cuadro a 16 fps; cada uno tarda ~2 ms p50 (6 ms p90) de commit a sus handlers,
casi todo en «completion handlers» (1,5 ms) y en ver la compleción (0,55 ms). Si Chrome los encadena, suman los ~60 ms.
Falta saber qué hay dentro de esos 1,5 ms: brave-traza.sh toma ahora una muestra (sample, 8 s) del proceso GPU.
Además el driver NVIDIA reserva y libera un OS event por cuadro (~2080 pares) y guest_entry.c lo imprime en stderr.
