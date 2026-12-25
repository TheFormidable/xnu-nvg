# brave-fps-r27: Brave con 5b0504e7 (pool de semáforos) + e8ccaf56 (SURF_STATES)

- Bundle instalado packed 2026-12-25T05:06Z desde wt-diario 4f295aae (contiene ambos); kext NVGA cargado UUID 2A178CF4 = disco.
- Sin Xid nuevo; sin «NVGA without the state of several planes» en el log.
- RESUMEN.txt (00:25): primera pasada; su muestra cayó en la fase quieta (inútil). quieta gpu 0.1 fps (un rAF de 18.9 s, sin explicar).
- RESUMEN-b.txt (01:03): repetición con la muestra en el scroll.

| fps | quieta | scroll | con traza |
|---|---|---|---|
| gpu r26 | 23.7 | 20.2 | 19.8 |
| gpu r27 (00:25) | 0.1 | 33.9 | 52.8 |
| gpu r27b (01:03) | 44.0 | 54.1 | 92.7 |
| ganesh r27b | 63.2 | 84.2 | 95.8 |

CrGpuMain (% de muestras del hilo), r26 → r27b:

| bloque | r26 | r27b |
|---|---|---|
| driver alloc_event→alloc_root | 27.7 | 0 |
| driver open→IOServiceOpen | 7.1 | 0.6 |
| mutex del driver | ~10.5 | 0.7 |
| NVGMetal commit | 27.9 | 12.2 |
| k_refresh | 16.5 | 7.5 (3.6 en nvg_lock_timed_at) |
| k_state | 9.6 | 0.5 |
| Brave/Dawn CPU | 8.2 | 36.9 |
| espera nvg_guest_ioctl_abi (resto driver) | — | 10.3 |
