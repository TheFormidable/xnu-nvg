# Recuperación en reinicio30: WindowServer [159] cae tras «not rebuilt» (25-dic, 12:29–12:30 local)

Paquete: reinicio30 (desde `4fd2c2c4`). env.txt: `NVG_CRASH_LOG=1`, `NVG_HANG_TRACE=Claude Helper`, `NVG_RECOVER=1`.
Xid del arranque: 1 (el de la prueba). Recogido en solo lectura.

Ficheros: `ws-nvg.log` (WindowServer, subsistema xnu-nvg o «nvg», 12:28:00–12:30:30), `kernel.log`
(Xid/NVRM/NVGA/NVGFB/XnuNvg, mismo intervalo), `ips-resumen.txt` (resumen del .ips y mapa de direcciones),
`live/` (los 3 ficheros de nvggl-log de esa hora: Dock y Strata, sin líneas de pérdida).

## Secuencia (pid 159)
- 12:29:51.594 fault test asked: una escritura a una dirección de GPU sin mapear
- 12:29:55.621 kernel: IOAccelDisplayPipeTransaction time out after 300ms
- 12:29:58.033 kernel: **Xid 109 CTX SWITCH TIMEOUT**, canal 4, pid 159 (no un Xid 31 de MMU); RM lento 878 ms
- 12:30:13.290–.298 command buffers «device lost (GPU fault)»; 13.297 «fault test: command buffer status 5»
- 12:30:13.312–.322 desmontaje: 34 frees rechazados `NVG_HEAP_FREE_PINNED reason=sparse` + `NVG_FREE_REFUSED errno=16`
- 12:30:13.426 `NVG_DMA_UNMAP_REFUSED dma=0xbeef0202 dma_offset=0x12037f000 size=0 errno=22`
- 12:30:13.739/.747 3× `NVG_OSDESC_REFUSED reason=facade_mapping va=0x1087e3000` → `NVG_HEAP32_REFUSED function=27 errno=22`
- 12:30:13.747 **«device lost, not rebuilt: package slot 4: rebuild failed»** (slot 4 = NVG_EXT_ARGS)
- 12:30:13.747 crash: signal 11 at 0x110; rip en libnvidia-eglcore+0x2ae51d = `mov eax,[0x110]; ud2` (aborto propio de NVIDIA)
- 12:30:14 WindowServer 8005 arranca con NVG_RECOVER=1 y la sesión vuelve al inicio.

Ninguna línea «device rebuilt», «no-copy» ni «capture replay» en pid 159.
