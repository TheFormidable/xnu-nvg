# Metal 4 en NVGMetal

Estado: escrito, **apagado por defecto** (`NVG_METAL4=1`), sin probar en la tarjeta. `supportsFamily:Metal4` no se anuncia.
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

1. Probar `nvgmetal_metal4` en la tarjeta (macOS 26 con aceleración).
2. Claim `FAMILY_METAL4` (`metal/caps/`) con esa evidencia.
3. MetalFX de Metal 4 y Frame Generation de macOS 26 sobre el puente DLSS.
