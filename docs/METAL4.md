# Metal 4 en NVGMetal

Estado: **apagado por defecto** (`NVG_METAL4=1`). Probado en la tarjeta el 27-dic (RTX 5050, macOS 26.7.5): `nvgmetal_metal4` PASS 6/6 (objetos, compilador, cómputo, cola cruzada, feedback, dibujo), 0 Xid. La sonda no cubre toda la API. `supportsFamily:Metal4` no se anuncia.
Solo macOS 26 (en Sequoia las clases MTL4 no existen).

## Diseño

Metal 4 cambia cómo se graba el trabajo, no lo que hace la GPU. Cada objeto Metal 4 va sobre el objeto Metal 3 de
NVGMetal que ya ejecuta el trabajo; el driver de NVIDIA sigue gestionando todo. No toca nvg-core ni los kext.

| Fichero (`metal/frontal/`) | Qué hace |
|---|---|
| `NVGMTLMetal4.m` | interruptor, tablas dirección/ID → objeto, allocator, tabla de argumentos |
| `NVGMTLMetal4Commands.m` | colas, command buffers, encoder de cómputo y copia, encoder de render, counter heap |
| `NVGMTLMetal4Compiler.m` | `MTL4Compiler`: sus descriptores pasan a los de Metal 3 |
| `tools/nvgmetal_metal4.m` | prueba en GPU |

Descartado: una ruta Metal 4 propia sobre nvg-core (duplica los encoders para el mismo trabajo en la GPU).

Las esperas de evento de una cola Metal 4 se hacen en CPU en la cola de despacho de esa cola, así una espera enviada
antes que la señal de otra cola no bloquea.

## No hecho (el command buffer acaba en error)

Construcción de estructuras de aceleración desde el encoder Metal 4, machine learning y tensores, funciones binarias,
`dispatchThreadsWithIndirectBuffer`, mapas de color lógicos, imageblocks en cómputo. Mapeos dispersos: no existen
tampoco en la ruta Metal 3.

## Falta

1. Antes de anunciar `FAMILY_METAL4`: construir estructuras de aceleración desde los descriptores MTL4 y lo demás que hoy se rechaza. El ML (tensores) no está.
2. MetalFX de Metal 4 y Frame Generation de macOS 26 sobre el puente DLSS.

## IA de Metal 4 (investigado el 27-dic, sin implementar)

- Redes completas: el `.mtlpackage` de `metal-package-builder` es por dentro un grafo MPSGraph y `MPSGraphExecutable` crea un objeto a partir de él, pero con 0 entradas y salidas y sin ejecutarlo: **sin demostrar**. MPSGraph ya corre sobre NVGMetal.
- Shader ML: compila; el AIR marca los argumentos `air.tensor` y llama a funciones externas (`__tensorops_impl_matmul2d…`) que habría que dar en air2nvvm, además de crear `MTLTensor`. Núcleos Tensor: matrices cooperativas de Vulkan (`VK_KHR_cooperative_matrix`, `VK_NV_cooperative_matrix2`, `VK_NV_cooperative_vector`, listadas en 620.70.06).
- CUDA: exigiría un conversor propio de los modelos de Apple. Los RT cores no sirven para esto.
- La referencia (9b26f25) no implementa el ML de Metal 4.
