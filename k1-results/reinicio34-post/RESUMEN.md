# reinicio34, después del arranque (25-dic, 20:51 hora local)

| Qué | Resultado |
|---|---|
| Paquete cargado = build/reinicio34-usb | VALIDADO |
| Xid, hash_mismatch, pánicos, refused, _defaultMode | 0 |
| WindowServer | mismo pid; reposo 0,5–2,7 % CPU |
| Reposo, rotación, Minecraft, Strata (según Isaac y registros) | VALIDADO |
| Minecraft con Smooth Motion (mundo TEST) | VALIDADO: el juego marca 540 fps y se presentan ~1100/s (x2), 0 perdidas, 0 Xid |
| Tanda sin 70-cuda | 81 PASS / 1 FAIL / 11 SKIP. FAIL: 2 rechazos IMPORT_OBJECT_FROM_FD (0x3d06) en WindowServer a las 21:03:26, mientras Isaac usaba apps; causa abierta |
| Vídeo H.264/HEVC 1080p codificar y decodificar | VALIDADO |
| Vulkan por el cargador Khronos | VALIDADO |
| Brave (WebGL2, WebGPU, H.264, HEVC) | VALIDADO |
| Recuperación | no probada (decisión de Isaac) |
