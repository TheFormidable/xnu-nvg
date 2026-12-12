# NVG_SUBMIT_SPIN_US, replaceRegion (#213) y fallo de teselación (K1, RTX 5050, bundle inyectado, sin instalar)

## Giro de envío (bundle 59e3bc03): ronda, valor, CB vacío p50 us, 1 dispatch us, cb/s, escena 20 s FPS, p99 ms, %CPU
```
1 off vacio 92.8 1disp 97.8 cb/s 34563 PASS 155.35 p99 8.344 cpu 26.5%
1 50 vacio 107.1 1disp 90.2 cb/s 36461 PASS 153.89 p99 8.502 cpu 18.1%
1 100 vacio 98.1 1disp 90.0 cb/s 33716 PASS 154.68 p99 8.472 cpu 18.2%
1 200 vacio 105.5 1disp 109.4 cb/s 36581 PASS 154.28 p99 8.427 cpu 18.3%
2 off vacio 94.5 1disp 97.8 cb/s 35342 PASS 156.39 p99 8.333 cpu 17.5%
2 50 vacio 90.6 1disp 88.7 cb/s 39344 PASS 153.54 p99 8.521 cpu 18.7%
2 100 vacio 96.1 1disp 92.3 cb/s 40627 PASS 154.09 p99 8.371 cpu 18.8%
2 200 vacio 100.6 1disp 102.4 cb/s 39263 PASS 153.33 p99 8.371 cpu 17.9%
```
Sin mejora consistente; dejarlo apagado.

## replaceRegion 4096x4096 (GB/s), 3 rondas alternas
- #213 (8208f719): 5,32 5,42 5,24
- instalado (03:55): 3,45 3,83 4,10

## FALLO: NVG_TESSELLATION=1 con caché de pipelines vacía
- storage_texture_write_read: "index 1: got 0 expected 1"; texture_buffer_offsets: "buffer behind the texture, texel 0[3]: got 0 expected 1" (con y sin NVG_TEXEL_BUFFER=0).
- La caché así creada sigue fallando después sin la variable. Con la caché creada en modo normal, activar la teselación pasa: por eso las pasadas anteriores salían bien.
- Modo normal con caché vacía: 40 PASS, 1 FAIL esperado (tessellation_quad); metalfx excluido.
