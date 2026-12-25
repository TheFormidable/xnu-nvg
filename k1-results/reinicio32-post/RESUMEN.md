# reinicio32, comprobación tras el arranque (solo lectura)

Arranque 2026-12-25 18:17:18, paquete 8a2176fa. Sin abrir apps, sin GPU, sin escribir env.txt.

| Comprobación | Resultado |
|---|---|
| Paquete cargado (kexts por UUID, NVGMetal, dlssg, sonda NGX, NVGGL, vtplugin) | PASS |
| boot-args nvgfbhdr=1 nvgfbbpc=10 revcpu=0 | PASS |
| Xid, pánicos, hash_mismatch, refused | 0 |
| WindowServer | un pid desde 18:17:21 |
| Recuperación | NVG_RECOVER=1 leído 18:17:25 |
| Pantallas / HDR | sin "_defaultMode is nil"; HDR10 validado; Isaac lo ve en todas las frecuencias |
| Audio HDMI | encendido 18:19:47 |
| Smooth Motion | capa y json instalados |
| Rodeo WebKit | WebKitDebugAcceleratedDrawingEnabled = 0 |

Informativo: NVGFB anota 4 veces "probe +500 ms: no stable local scanout" en los cambios de modo, sin efecto visible.
