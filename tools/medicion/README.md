# Herramientas de medición

Escritas para nuestra pila: el driver de NVIDIA (NVML, Vulkan y GL 620.85.02) responde, y nosotros solo leemos lo que dice. Solo leen o hacen pruebas cortas en la GPU, sin sudo y sin cambiar ajustes. Las que usan la GPU respetan el cerrojo `~/xnu-nvg-work/.gpu-lock`.

```
~/xnu-nvg/tools/medicion/compilar.sh
```

Compila en `~/xnu-nvg-work/medicion/bin`. Para medirlo todo de una vez (compila y lanza las pruebas de abajo que no piden un juego ni un modelo): `tools/medicion/todo.sh`. Para `nvg-gpu` hace falta el `libnvidia-ml.dylib` de `native/cuda/build_cuda_dylib.sh`.

| Qué mide | Orden |
|---|---|
| Temperatura, potencia y su límite, relojes, P-state, motivos de reloj, ventilador, uso (GPU, memoria, codificador y decodificador), PCIe, VRAM, BAR1 y VRAM por proceso, del NVML de NVIDIA | `bin/nvg-gpu`; `bin/nvg-gpu -l 1` da una línea por segundo; `-j` da JSON |
| FPS mientras juegas: qué frena, la GPU, el procesador o la pantalla | `tools/medicion/fps.sh <proceso o pid> [segundos]` y después `99-resumen.txt` |
| Compilación de pipelines Metal, uno a uno y todos a la vez, comprobando que el resultado es exacto | `bin/bench_pipelines 32 16` |
| Esperar a la GPU: waitUntilCompleted, completion handler, evento con listener y sondeo (latencia y CPU) | `bin/bench_eventos 2000`; para comparar sin el giro corto, lanzarlo también con `NVG_DONE_SPIN_US=0` |
| Coste por llamada del escalador de VideoToolbox (sobre NVGMetal), comprobando el color | `bin/bench_vt` |
| Coste por dibujo de OpenGL (forma de juego de vóxeles), comprobando un píxel | `bin/glbench 4000 300` |
| VRAM con llama.cpp (CUDA) y si se devuelve toda al salir | `tools/medicion/vram_ia.sh MODELO.gguf` |

Diferencias de un volcado de fotograma y oráculo de píxeles: `tools/pixeles`. Estadísticas de shaders: van por el compilador de NVIDIA (AIR→NVVM), no por NAK, así que se miden con la cobertura de shaders.
