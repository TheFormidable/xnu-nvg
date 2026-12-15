# final3: pantalla congelada (15-12-2026) — fue un kernel panic en NVGRM

Solo lectura: no se relanzó nada. Resultados de la corrida: `final3-20261215-161810/` (dentro de esta carpeta).

## Cronología (hora local)

| hora | evento | evidencia |
|---|---|---|
| 15:43:46 | arranque anterior | `log show`: `Darwin Kernel Version 24.6.0` |
| 16:18:10–13 | compute normal y compute `NVG_SYSMEM=1`: PASS 44/44 los dos | `compute-resumen.txt` |
| 16:18:21–16:19:25 | tanda-normal completa (40-air, 46, 50-mtl-sondas, 60-gl, 70-cuda) | mtimes |
| 16:19:25 | empieza tanda-sysmem (`NVG_SYSMEM=1`) | `tanda-sysmem/40-air/where.txt` |
| 16:20:02.975 | último registro que llegó a disco (el resto del buffer de logd se perdió con el panic) | `log-completo-ultimos-400.txt` |
| 16:20:17 | `bgra-iuno.txt` termina en PASS (decode hw 4K, libera sus eventos OS/RM) | final: `NVG_OS_EVENT_NATIVE op=free ... index=104607` |
| 16:20:17 | arranca `vtref --sw --frames 60 iuno.mp4` (`tools/tanda/50-mtl-sondas.sh:62`); su salida queda en 0 bytes | `tanda-sysmem/50-mtl-sondas/vtref-iuno-sw.txt` |
| ≈16:20:22 | **kernel panic** (uptime 2195.97 s + arranque 15:43:46) | `Kernel-2026-12-15-163601.panic` |
| 16:35 | reinicio manual de Isaac; informe de panic guardado 16:36:01 | `last reboot` |

En la tanda normal, `vtref-iuno-sw` duró ~5 s (16:19:13→16:19:18): el panic cae dentro de ese paso de la tanda sysmem.

## Pánico (literal)

```
panic(cpu 0 caller 0xffffff801f937bda): Kernel trap at 0xffffff8023bca9af, type = 14=page fault
CR2: 0x0000000000000000 ... RDX: 0x0000000000000000
Panicked task ...: pid 0: kernel_task
0xffffffd3dfbd7800 : com.theformidable.xnu-nvg.NVGRM : _objDynamicCastById_IMPL + 0xf
0xffffffd3dfbd78f0 : com.theformidable.xnu-nvg.NVGRM : _serverShareIterNext + 0x3e
0xffffffd3dfbd7910 : com.theformidable.xnu-nvg.NVGRM : _kdispNotifyEvent_IMPL + 0x98
0xffffffd3dfbd7990 : com.theformidable.xnu-nvg.NVGRM : _kheadHandleRgSemIntr_v04_01 + 0xe9
0xffffffd3dfbd7a00 : com.theformidable.xnu-nvg.NVGRM : _kdispServiceLowLatencyIntrs_KERNEL + 0x1eb
0xffffffd3dfbd7aa0 : com.theformidable.xnu-nvg.NVGRM : _osInterruptPending + 0x26a
0xffffffd3dfbd7e10 : com.theformidable.xnu-nvg.NVGRM : _osIsr + 0x66
0xffffffd3dfbd7e50 : com.theformidable.xnu-nvg.NVGRM : _rm_isr + 0x35
0xffffffd3dfbd7e70 : com.theformidable.xnu-nvg.NVGRM : _gpu_interrupt + 0x56
0xffffffd3dfbd7ea0 : com.theformidable.xnu-nvg.NVGRM : irq_actionP8OSObjectP22IOInterruptEventSourcei + 0x39
... IOInterruptEventSource::checkForWork / IOWorkLoop::runEventSources
com.theformidable.xnu-nvg.NVGRM(620.70.6)[72E9FCBD-2F5F-3533-A06A-C33230CEAA65]
```

## Causa probable

Desreferencia de NULL dentro de NVGRM, en el ISR (workloop de `IOInterruptEventSource`), no en una sonda ni en WindowServer:
interrupción del semáforo RG de la cabeza → `kdispNotifyEvent` recorre la lista de shares de eventos
(`serverShareIterNext`) y una entrada tiene el objeto ya a NULL (`objDynamicCastById(NULL)`, CR2=0).

Lo más coherente con la evidencia: **carrera entre la liberación de eventos RM/OS y el ISR de display**.
El proceso anterior (`bgra iuno`, decode hw) acababa de liberar sus eventos (`NVG_RM_EVENT_FREE_NATIVE` /
`NVG_OS_EVENT_NATIVE op=free` a las 16:20:17) y el ISR, que no parece ir bajo el lock del RM, recorrió la lista
justo cuando se desmontaba. Es intermitente: la misma secuencia pasó en la tanda normal.

No hay evidencia directa de que `NVG_SYSMEM=1` sea la causa: el fallo está en display/eventos, no en el camino
X4 de sysmem. Que ocurriera en la tanda sysmem puede ser casualidad del momento.

La pantalla se quedó congelada sin texto de panic porque el framebuffer es de NVG y quien pinta murió en el ISR.

## Lo que no hay
- Sin `.ips` de WindowServer ni de sondas en esa hora (los `nvgmetal_*.ips` son de 16:05–16:12, corridas anteriores).
- Sin Xid ni NVRM en el log; el log se corta a las 16:20:02.975 (se perdieron los últimos ~20 s).
- `/Users/Shared/xnu-nvg/crash` no existe (solo `env.txt` con `NVG_CRASH_LOG=1`).
- Aparte: `bluetoothd` reiniciándose en bucle ("Failed to talk to secd"), sin relación aparente.

## Archivos
- `Kernel-2026-12-15-163601.panic`, `panic-texto.txt`
- `log-filtrado-arranque-previo.txt` (predicado pedido, 16:19:30–16:20:02), `log-filtrado-sin-flips.txt`
- `log-completo-ultimos-400.txt` (sin filtro, final del arranque anterior)
