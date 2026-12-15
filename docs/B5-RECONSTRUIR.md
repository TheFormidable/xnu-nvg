# B5: reconstruir el dispositivo tras una pérdida (M1, R2)

Decisión de Isaac (15-dic): tras un Xid, NVGMetal hace un VkDevice nuevo y rehace sus objetos en sitio; la app
conserva sus MTLBuffer/MTLTexture y sus direcciones GPU. Opt-in (`NVG_RECOVER=1`) hasta validarlo en la GPU.
El driver de referencia reconstruye el canal dentro de su propio driver; nosotros no tocamos el Vulkan de NVIDIA,
así que se rehace por encima.

## Medido en la GPU (RTX 5050, `metal/core/tools/recover_probe.c`, safe7: 0 FAIL, 0 Xid)
- `bufferDeviceAddressCaptureReplay` = 1; memoria y buffers exportables como OPAQUE_FD.
- Un VkDevice nuevo importa la memoria en las MISMAS direcciones GPU; bytes de CPU y de GPU (device-local) intactos.
- La dirección de CPU vieja de la app vuelve a ver las mismas páginas: `nvg_runtime_rebuild` → `cpu_rebind`
  (fachada `nvg_vfd_cpu_rebind`: alias en la reserva retirada o en el hueco libre; nunca encima de otra cosa).
- Orden obligatorio: exportar fds → destruir el dispositivo viejo ENTERO (comparte cliente RM y VASPACE con el
  nuevo; si no, el VA fijo da 0x1a) → dispositivo nuevo → importar → `cpu_rebind`.

## Etapas
| Etapa | Qué | Estado |
|---|---|---|
| C1 | Modo recover: memoria del asignador exportable + capture replay, tabla `rmem` (clave = primer handle → handle vivo, `nvg_dev_memory`), buffers con captura | hecho (nube) |
| C2 | `nvg_device_rebuild`: puerta (sin envíos), fds, destruir viejo, dispositivo nuevo, layouts/pools, reimportar `rmem`, buffers por rid, chunks, kernels (variantes se rehacen), pq/cq con timelines que siguen | pendiente |
| P1-P7 | Paquetes: callback `rebuild` por ranura NVG_EXT_*; ranura con estado y sin callback ⇒ el dispositivo sigue perdido como hoy | pendiente |
| F1 | Frontal: CB en error DeviceRemoved, el siguiente commit dispara el rebuild | pendiente |
| G1 | GPU: sonda con Xid provocado (`--fault`) y app Metal real | pendiente |

Notas: las imágenes ligadas a memoria exportada necesitan `VkExternalMemoryImageCreateInfo` (VUID 02728): va con P1.
Un buffer sobre memoria importada (IOSurface, puntero host) no es reconstruible por el núcleo: lo rehace su dueño.
