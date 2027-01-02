# CUDA en todas las series: comprobación en la RTX 5050 (2-ene-2027)

Commit 4593b155, librerías compiladas en una carpeta aparte, sin instalar. macOS 26.7.5.

- `nvidia-smi --cuda-check` contra esa `libcuda.dylib`: `CUDA_CHECK PASS 1 card(s), sm_120`.
- `tools/tanda/70-cuda.sh DIR api,dylib,vk,img`, 308 s: 63 PASS, 0 FAIL, 1 SKIP (`cig`, el de siempre), 2 INFO. cuInit, 74,6 ms. Son las mismas comprobaciones y resultados que en cand15.2 (68/0/1), menos las 5 de `managed` y `optix`, que no se pidieron.
- 0 Xid antes y después; 47 °C al empezar, 52 °C como máximo.

Lo que esto no dice: el arreglo es para la RTX 4060, que pide el motor de copia de otra forma. En esa tarjeta sigue **no verificado** hasta instalar un paquete que lo lleve.
