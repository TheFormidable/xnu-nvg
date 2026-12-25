# Prueba larga de estabilidad, reinicio27 (25-dic 01:36-02:35)

Tanda completa sin 70-cuda ni DPMS (`tanda_final.sh pruebas --solo ...`), y entre rondas Ajedrez y Mapas abiertos y cerrados
3 veces cada uno con quit normal. Pausada por HDR (Isaac), por el vídeo de Brave, por dormir/despertar y por No Man's Sky.
**Parada por Isaac a las 02:35** («que se detenga»), en la ronda 4, durante las apps: Ajedrez y Mapas quedaron cerrados.

| ronda | tanda | s11 (tile, mpslanczos) |
|---|---|---|
| 1 | 82 PASS, 0 FAIL, 11 SKIP (TODO BIEN) | PASS, PASS |
| 2 | 82 PASS, 0 FAIL, 11 SKIP | PASS, PASS |
| 3 | 82 PASS, 0 FAIL, 11 SKIP | PASS, PASS |
| 4 | 82 PASS, 0 FAIL, 11 SKIP | sin hacer (parada) |

- 0 Xid y 0 hash_mismatch desde las 01:36. Assert de NVRM repetido 3 veces durante la tanda (`vaHi <= pMemBlock->end
  @ gpu_vaspace.c:1801` / `virt_mem_allocator_gm107.c:2459`), sin efecto visible.
- WindowServer 159 todo el rato. VRAM 1574 MB al empezar, 1300-1800 MB entre rondas, 1966 MB al acabar (con apps de Isaac).
  RSS de WindowServer 404 -> 397-427 -> 404 MB: sin crecimiento sostenido.
- Objetos del driver (ioclass-tabla.txt): suben y bajan con lo que esté abierto (IOSurface 258, 260, 381, 145, 639 al acabar),
  sin tendencia clara por ronda; la cifra de ahora incluye lo que Isaac tenga abierto, no es una fuga demostrada.
- Despertar 02:13 limpio (nota-0205.txt). Vídeo de Brave a ~2 fps a las 02:01-02:06: no se halló causa; Isaac cerró Brave.
