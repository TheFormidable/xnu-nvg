# B5: reconstruir el dispositivo tras una pérdida (M1, R2)

Decisión de Isaac (15-dic): tras un Xid, NVGMetal hace un VkDevice nuevo y rehace sus objetos en sitio; la app
conserva sus MTLBuffer/MTLTexture y sus direcciones GPU. Desde el 19-dic (ee2e803) va por defecto en las apps (`NVG_RECOVER=0` lo apaga); WindowServer lo toma con `NVG_RECOVER=1` en `/Users/Shared/xnu-nvg/env.txt` (reinicio12, 0 Xid).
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
| C2 | `nvg_device_rebuild`: puerta (sin command buffers abiertos, `can` de cada paquete), fds, destruir viejo, dispositivo nuevo, reimportar `rmem`, buffers, chunks, kernels (variantes se rehacen al usarse), pq/cq con timelines que siguen | hecho (nube, test_device) |
| P sync | Eventos/contadores rehechos en su valor; evento compartido con otro proceso ⇒ sigue perdido | hecho (test_sync) |
| P texturas | Imágenes propias rehechas sobre la memoria importada (vistas, texel, lineales sobre buffer); importes ⇒ su dueño (`nvg_tex_rebind`); paginador activo ⇒ rechazo | hecho (test_textures) |
| P samplers/heap | Samplers con el mismo índice; heap set 2 rehecho con los mismos índices (libres con placeholders); buffers sin copia de la app ⇒ rechazo | hecho (test_textures) |
| P render | Pipelines registradas (variantes se rehacen en el siguiente draw), pools de segmentos y consultas de CB retenidos | hecho (test_render, también NVG_MESH=1) |
| P present | Planos IOSurface reimportados (nueva concesión NVGA, misma reserva), imagen exacta rehecha; ruta de copia rehecha; cachés y páginas de la ruta CPU sueltas; buffer de la app sobre un plano ⇒ rechazo | hecho (test_present, memoria NVGA en 2.º dispositivo) |
| P rt | Estructuras de aceleración vivas ⇒ rechazo (builds del dispositivo perdido); pools de CB retenidos | hecho (test_rt) |
| F1 | Frontal: `nvgRecoverIfLost` al crear cada command buffer → `nvg_frontal_recover` (rebuild + `nvg_s3_ctx_rebind`); NGX arrancado ⇒ rechazo | hecho (bundle compilado en el Mac, NVGMETAL_BUILD PASS) |
| G0 | GPU sin Xid: `metal/core/tools/rebuild_core_probe.c` (`nvg_device_mark_lost` + rebuild en el driver real) | **validado 16-dic r5** (bf38cb9, RTX 5050): 22/0, dos reconstrucciones, mismas direcciones GPU y puntero CPU, bytes Shared/Private y texels conservados, 0 REFUSED, 0 Xid. Lecciones: perfil heap 0x9001000 (e1aa640); import SIN VkExportMemoryAllocateInfo (con él NVIDIA crea memoria nueva en la VA); el import no es re-exportable ⇒ se guarda el primer fd; los fd del ICD son de la tabla de la fachada ⇒ `fd_dup`/`fd_close` de `nvg_rebuild_entry` |
| G1 | GPU: Xid real (`recover_probe --fault`) y app Metal real | **`--fault` PASS 17-dic** (K1 reinicio2-usb, `k1-results/b6-g1-20261217`): Xid 109 solo en la sonda, dispositivo rehecho con las mismas direcciones GPU y CPU, bytes conservados, WindowServer mismo PID. Falta una app Metal real |

Notas: las imágenes ligadas a memoria exportada necesitan `VkExternalMemoryImageCreateInfo` (VUID 02728).
Un buffer sobre memoria importada (IOSurface, puntero host) no es reconstruible por el núcleo: lo rehace su dueño.
Compuerta (24-dic, `NVG_GATE`): mientras se rehace el dispositivo, crear o liberar buffers, texturas, samplers,
heaps, eventos, contadores, kernels y planos desde otro hilo espera (con tope; nunca cuelga). Antes, un hilo que
creaba recursos durante la reconstrucción caía (reproducido en `test_device` con ocho reconstrucciones seguidas).
No validado físicamente.
