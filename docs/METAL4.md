# Metal 4 en NVGMetal

Estado (28-dic): **activado por defecto en macOS 26, con `supportsFamily:Metal4`** (instalado con `cand10`, 6/6 en su tanda). En Sequoia las clases MTL4 no existen y nada cambia.

Apagarlo, escritorio incluido: `xnvg ajustes metal4 no` (la línea `NVG_METAL4=0` en `/Users/Shared/xnu-nvg/env.txt`) y reiniciar. Vuelve con `xnvg ajustes metal4 si`.

Probado en la tarjeta (RTX 5050, macOS 26.7.5, bundle sin instalar, sin variables): `metal4` 6/6, `metal4x` 11/11, `metal4rt` 8/8, `tensor` 14/14, `metal4fx` 2/2, `mpsg` 3/3, 0 fallos.

## Procesos del sistema

SkyLight, CoreML, CoreImage y otros preguntan al dispositivo con métodos privados (`supportsMTL4CommandQueue`, `supportsMTL4Compiler`, `supportsMTL4PlacementSparse`, etc.). NVGMetal no los redefine y contestan NO, así que esas rutas siguen en Metal 3; no se ha visto que ninguna cambie por la familia sola, pero WindowServer solo se puede probar instalado. Core Animation, Core Image, SceneKit, SpriteKit y MPSGraph sobre este dispositivo dan la misma imagen con Metal 4 activado y apagado, y ninguno crea una cola Metal 4. NVGMetal escribe `Metal 4: command queue made` en el registro del proceso que sí la cree.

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

## Límites

- Movimiento en ray tracing: anunciado (`supportsPrimitiveMotionBlur`). El driver solo lo da en pipelines de ray tracing (`VK_NV_ray_tracing_motion_blur`) y aquí se trazan con ray queries, así que se emula (`tools/nvgmetal_motion`, `tools/nvgmetal_metal4rt`). Geometría (triángulos, cajas, curvas): cada primitiva es una caja sobre todos sus keyframes y el shader o la función de intersección la resuelve al tiempo del rayo. Instancias (matrices 4x3 o por componentes): quedan fuera de la estructura del hardware y el shader traza cada una con el rayo llevado a su espacio, así que un rayo cuesta más cuantas más instancias se muevan.
- Sin las texturas dispersas de Metal 3 (heaps de tipo sparse).
- Guardado de pipelines: el serializador escribe un archivo y `newArchiveWithURL:` lo carga; el archivo no lleva código (cada pipeline ya queda en la caché en disco del proceso), así que sus búsquedas construyen la pipeline desde el descriptor. Un archivo hecho para GPU de Apple se rechaza y la app compila como sin él. No se generan los scripts de pipelines (la entrada del compilador offline de Apple).

## Mapas de color lógicos, despacho indirecto de hilos y funciones cosidas (28-dic)

- `setColorAttachmentMap:` (Metal 3 y 4): una variante del pipeline por mapa; el traductor manda cada `[[color(n)]]` a su adjunto (`air2nvvm --color-map`) y formato, mezcla y máscara siguen al índice lógico. Las pipelines Metal 4 con estado `Identity` no lo aplican.
- `dispatchThreadsWithIndirectBuffer:`: el tamaño del threadgroup forma parte del kernel compilado, así que el command buffer se parte en tres (lo anterior, el despacho y el resto). Al enviar, en la cola de despacho de la cola Metal 4, se espera a la primera parte, se leen los tamaños escritos por la GPU y se graba el despacho. Coste: una ida y vuelta CPU por cada uno.
- `MTL4StitchedFunctionDescriptor`: biblioteca cosida de Metal 3.

## Ray tracing (28-dic)

Los descriptores MTL4 (triángulos, cajas, curvas, instancias e instancias indirectas) pasan a los de Metal 3 (`NVGMTL4ASDescriptor`) y el encoder de cómputo construye, reajusta, copia y compacta por la ruta de `NVGMTLRayTracing.m`. Movimiento incluido: geometría con keyframes e instancias (`IndirectMotion`) (`tools/nvgmetal_metal4rt`).

Recursos dispersos de Metal 4 (placement sparse, 28-dic): búferes y texturas sin memoria propia cuyas baldosas de 64 KiB la cola mapea sobre un heap de tipo placement (`updateBufferMappings:`, `updateTextureMappings:` y las dos copias de mapeos). El mapeo lo hace el driver (`vkQueueBindSparse`, con un semáforo que lo ordena entre lo enviado antes y después) y lo no mapeado se lee como cero. Límites: solo páginas de 64 KiB (el driver no tiene 16 ni 256), texturas 2D, cubo y 3D de color con una muestra; tras una reconstrucción del dispositivo (recuperación de Xid) quedan sin mapear. (`tools/nvgmetal_metal4sparse`).

Datos por primitiva (`primitiveDataBuffer`, 28-dic): Vulkan no los tiene, así que la estructura copia los de cada geometría al construirse (como Metal) y guarda delante de su tabla por geometría la dirección y el paso; `[[primitive_data]]` en `intersector<>`, `intersection_query<>` y las tablas de funciones de intersección sale de ahí. La copia y la compactación se los llevan.

## Funciones binarias y copias de tensores (28-dic)

- Funciones binarias y enlazadas en todas las etapas (cómputo, vértice, fragmento, tile, object y mesh): se enlazan como las demás, igual que en Metal 3; handles por función o por nombre, tablas por los argument tables de cada etapa y añadidos con `newRenderPipelineStateWithBinaryFunctions:`.
- Si un argument table no se puede enlazar (p. ej. la tabla ya se liberó), el command buffer acaba en error y no se graba nada más en él: antes el dibujo se ejecutaba sin enlazar y la GPU fallaba (dispositivo perdido).
- `copyFromTensor:` en la GPU. El imageblock de cómputo sigue al tamaño del threadgroup, como en Metal 3.
- Probado con `tools/nvgmetal_metal4x`.

## MetalFX de Metal 4 (28-dic)

Los escaladores DLSS propios (temporal y el de ruido, Ray Reconstruction, validado en la tarjeta el 28-dic) sirven también a las factorías `...WithDevice:compiler:` (`encodeToCommandBuffer:` con un command buffer MTL4); lo demás sigue siendo de Apple. `+supportsMetal4FX:` del temporal y del de ruido contesta sí con Metal 4 activado. El espacial de Apple se crea al anunciarse la familia Metal4. Temporal DLSS y Ray Reconstruction por Metal 4: `nvgmetal_metal4fx` 3/3 en la GPU (28-dic).

## Depth bounds (28-dic)

`setDepthTestMinBound:maxBound:` (también en el encoder de Metal 3) es `vkCmdSetDepthBounds` con la función `depthBounds` de la tarjeta; [0, 1] apaga la prueba. Probado en la GPU (`nvgmetal_metal4x` 4/4, 28-dic).

## Frame Generation por MetalFX (28-dic)

`MTLFXFrameInterpolator` y `MTL4FXFrameInterpolator` sobre el interpolador DLSS de `NVGMTLFrameGen.m`. Validado en la tarjeta y **encendido por defecto** (31-dic, `nvgmetal_metal4fx`: cuadro a mitad de camino con movimiento a la derecha y hacia abajo, `motionVectorScale` 32, profundidad normal e invertida). La textura de interfaz que ya viene en el color va a DLSS-G; la que no (lo normal en MetalFX) se dibuja encima del cuadro generado como alfa premultiplicado. Sin probar aún con un juego que lo use.

## Codificador de machine learning (28-dic)

`NVGMTLMetal4ML.m`: un `.mtlpackage` es un grafo MPSGraph; `newLibraryWithURL:`, `newMachineLearningPipelineStateWithDescriptor:` y `machineLearningCommandEncoder` lo ejecutan con MPSGraph sobre este dispositivo, grabado en el command buffer interior (sin el commit que MPSGraph haría para partir redes largas). MPSGraph se abre en ejecución: el bundle no lo enlaza.

- Índices: entradas desde 0 en el orden de la red y luego las salidas. Es una suposición: Apple no lo documenta.
- Nombres y formas salen de métodos privados de `MPSGraphExecutable`; un paquete escrito por MPSGraph no trae nombres (`arg0`, `out0`).
- En la GPU (28-dic, `tools/nvgmetal_mpsg` 3/3): grafo compilado, paquete recargado y ruta Metal 4 completa dan el resultado exacto, sin commit por cuenta de MPSGraph.
- MPSGraph se cae al preparar una multiplicación de matrices de un paquete cargado con `compilationDescriptor:nil`; con un descriptor no (nuestro codificador siempre pasa uno).
- Dos fallos del traductor que cerraban redes (también en Metal 3), corregidos: `gather` (las listas `llvm.used` de la biblioteca enlazada) y `ndArrayIdentity` (textura nula junto a buffers cuando la función enlazada guarda la dirección del struct). Con ambos corre en la GPU un paquete de red real (2002 entradas, 1 salida, cuatro capas en `half`). Contra un cálculo en CPU de su grafo y pesos, seis entradas por el codificador de Metal 4: diferencia máxima 6e-5 (redondeo de `half`).
- `metal-package-builder` de Apple rechaza los modelos con LSTM.

## Pruebas en la GPU

`metal/frontal/tools/metal4_pruebas.sh` corre todas las sondas Metal 4 con el cerrojo de la GPU y el bundle compilado (no instala nada) e imprime solo fallos y veredictos.

## Falta

1. Frame Generation: probarlo con un juego que use MetalFX.

El escritorio con el paquete instalado y Metal 4 encendido funciona desde `cand10`.

## IA de Metal 4: redes dentro de shaders (27-dic)

- Traductor (`air2nvvm/src/lower_tensor.cpp`): argumentos tensor, tensores inline en memoria `thread`, extents, elementos y `matmul2d` (un hilo, simdgroups, transpuestas, acumulación), con bucles. Los shaders sin tensores salen idénticos.
- NVGMetal (`NVGMTLTensor.m`): `MTLTensor` sobre un búfer; se enlaza por `MTL4ArgumentTable`.
- Prueba en la GPU: `tools/nvgmetal_tensor`. Comprobado en la nube: el compilador de NVIDIA acepta los shaders traducidos; `nvgmetal_tensor` PASS 6/6 en la RTX 5050 (28-dic, bundle sin instalar).
- Tensor cores (28-dic, `nvgmetal_tensor` PASS 10/10 en la RTX 5050, bundle sin instalar; 256×256×256 `half`: 0,72 ms con ellos, 6,39 ms con bucles): `matmul2d` compartido por simdgroups enteros, con A y B `half` en memoria de dispositivo, sin transponer y con m, n y k múltiplos de 16, usa las matrices cooperativas de NVIDIA (`HMMA`, comprobado al desensamblar), acumulando en `float`. El resto sigue con bucles.
- Redes completas: codificador ML (abajo).
- CUDA no (exigiría un conversor propio).
