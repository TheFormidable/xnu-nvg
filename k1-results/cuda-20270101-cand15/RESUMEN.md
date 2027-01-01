# CUDA en `cand15.2` (1-ene-2027, RTX 5050, macOS 26.7.5, 620.85.02)

Paquete `ed5c3a66`. 0 Xid antes y después; 51 °C como mucho.

## Abrir CUDA y copiar

El mismo programa y las mismas librerías que en [`cand14`](../cuda-20261231-estandar/RESUMEN.md); lo que cambia es el paquete instalado (`139a4caf`: el RM ya no busca páginas de 2 MiB del sistema). Tres corridas:

| | `cand14` | `cand15.2` |
|---|---|---|
| `cuInit` visto por un programa, con nuestro cargador (unos 0,54 s) | 1,43 a 1,60 s | 0,59 a 0,65 s |
| `cuInit` solo (en la tanda) | 0,80 s | 78 ms |
| Contexto | 0,11 s | 0,11 a 0,12 s |
| Memoria fija, hacia la tarjeta y desde ella | 6,67 y 7,16 GB/s | 6,67 y 7,25 GB/s |
| Memoria normal, hacia la tarjeta y desde ella | 6,65 y 7,14 GB/s | 6,64 y 7,23 GB/s |

Copias de 256 MiB, la mejor de las seis de cada corrida.

## La tanda

`tools/tanda/70-cuda.sh DIR api,dylib,vk,optix,managed,img`, 254 s: 68 PASS, 0 FAIL, 1 SKIP, 2 INFO. El SKIP es el de siempre (`cig`: el Vulkan de NVIDIA no ofrece `VK_NV_external_compute_queue`). Un INFO nuevo dice que UVM pidió una vez páginas grandes del sistema, no las hubo y siguió con las normales, que es lo buscado. El otro son los recursos al acabar (83 conexiones con el RM, 778 MB), sin nada sin cerrar que sea nuestro.
