<!-- SPDX-License-Identifier: GPL-3.0-only -->
# xnu-nvg en Blood (muy experimental)

Experimento por curiosidad. **No entra en el paquete ni lo usa el driver.** Solo vive en la rama `claude/blood-experimental`.

## Qué hay

`mtl/`: port a [Blood](https://github.com/anomalyco/blood) 0.0.27 de siete piezas de lógica pura de NVG-MTL (`metal/core`):
heap_math, fps_limit, frame_stats, game_priority, memmgr, vramgate y surface_rules, con los mismos nombres y ABI C.

## Probar (Linux x86-64, clang, python3)

```sh
BLOOD=/ruta/a/blood experimental/blood/run.sh
```

Pasa seis de los tests C del repo enlazados contra Blood y compara con el C original con entradas aleatorias
(`difftest.c`, unos 44 millones de comprobaciones). `surface_rules` se comprueba solo con esa comparación.

## Límites (30-dic-2026)

- **Kernel: no.** Las funciones aritméticas, enlazadas solas (ELF de Linux), aún piden `_setjmp` y TLS para los traps
  de las funciones exportadas; no sirven tal cual en un kext.
- **Mac Intel:** Blood no se ejecuta en él, pero `mac-bundle.sh` genera en Linux los objetos x86_64 y `run.sh` los enlaza y
  prueba en el Mac. El 30-dic pasó en macOS 26.7.5 (solo CPU, sin usar el driver).
- La aritmética de Blood detiene el programa si desborda, incluso en un paso intermedio. En una biblioteca, el trap
  devuelve 0, que en `nvg_heap_round_size` significa «bien». Pasó al portarlo y lo detectó el test del repo.
- Las cadenas C se leen con `std.Unsafe` y punteros crudos.
