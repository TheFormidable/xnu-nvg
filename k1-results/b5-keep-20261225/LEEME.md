# B5: buffers sin copia reimportados desde el mapeo propio del núcleo (25-dic, 12:54–12:55)

Sonda `metal/core/tools/rebuild_core_probe.c` de `c7e175766`, compilada con la línea de su cabecera (sin avisos;
`nvg_args.c` con `<mach/mach.h>`/`<mach/mach_vm.h>`) contra el runtime INSTALADO (reinicio30). Sin fallo de GPU:
la sonda marca la pérdida por software. Cerrojo 12:54:27–12:55:41. Xid del kernel 1 antes y 1 después (el de la
prueba de recuperación de las 12:29:58).

| pasada | resultado | reconstrucción 1 | reconstrucción 2 |
|---|---|---|---|
| A (por omisión) | 46 checks, 0 failed: PASS | 4 reimportados (4 del mapeo propio), 0 en dirección nueva | igual: 4 (4), 0 |
| B (`NVG_NOCOPY_REPLAY=0`) | 43 checks, 0 failed: PASS | 4 (4), 4 en dirección nueva (plain) | 4 (4), 0 |
| control (`nvg_args.c` de `4f729f9cd`) | 18 checks, 1 failed: FAIL | `nvg_device_rebuild: -1 (package slot 4: rebuild failed)` | no llega |

- A: ok «no-copy buffer over pages the app will let go of», «the app gives that address away (0x123099000)»,
  «before the loss the GPU still reads those pages through the buffer»; en las dos reconstrucciones «the GPU reads
  the same pages through the no-copy buffer whose address the app gave away» y «that buffer at the same GPU address
  (0xe002a30000, was 0xe002a30000)»; «the 3 no-copy buffers at the same GPU addresses (3 kept)».
- B: las direcciones cambian en la reconstrucción 1 (info «moved … (imported plain)»); al final ok «imported plain,
  an address the app holds refuses the rebuild beforehand».
- Control: 3× `NVG_OSDESC_REFUSED reason=not_mapped va=0x10df14000 bytes=0x10000`; es la misma firma que tumbó
  WindowServer en la recuperación de reinicio30 (`b5-ws-fallo-20261225`, allí `facade_mapping`). A y B: ninguna.
- `NVG_CPU_REBIND`: 10 en A y 10 en B, todas rc=0.
