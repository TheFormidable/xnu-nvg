# Porcentaje de paridad por kext (2026-12-14)

Generado por `tools/paridad_pct.py`; el método está en su cabecera. Código: 1 hecho (activo u opt-in hasta su K1), 0,5 parcial. GPU: 1 validado en K1.

| Kext | Funciones | % código | % activo por defecto | % validado en GPU |
|---|---|---|---|---|
| NVG-RMP | 10 | 95 % | 85 % | 45 % |
| NVG-FBR | 15 | 93 % | 83 % | 37 % |
| NVG-ACC | 11 | 95 % | 91 % | 55 % |
| NVG-MTL | 18 | 92 % | 92 % | 69 % |

## NVG-RMP

| Función | Código | GPU | Interruptor | Nota |
|---|---|---|---|---|
| Arranque RM/GSP, canales, memoria | 1 | 1 | por defecto | escritorio acelerado K1 11-dic |
| Eventos, fences y notificaciones del RM (equivalente propio) | 1 | 1 | por defecto | WS compone, sync 37/37 |
| BAR1: mapeos y write-combining por PAT | 1 | 1 | por defecto | K1 12-dic 10:05: 6,3 GB/s, por defecto (#216) |
| Enlace PCIe / ReBAR (xnvg-pcie) | 1 | 0 | por defecto | solo lectura, sin leer en K1 |
| ASPM L1 | 1 | 0 | nvgaspm=1 | L1 en puerto y GPU, deshecho al parar/apagar |
| Reset y recuperación de fallos de canal | 1 | 0 | por defecto | harness host; sin provocar en K1 |
| Suspend/resume con VRAM retenida | 1 | 1 | por defecto | STANDBY/RESUME del RM, VRAM en archivo temporal paginable, compuerta RMT; K1 13-dic 13:20 (#266), por defecto desde 14-dic (xnvgpm=0 apaga) |
| Detach y apagado limpios | 0,5 | 0 | por defecto | apagado deshace BAR1/PAT/ASPM; detach cuelga sin datos (falta spindump en el cuelgue) |
| Política de BAR1 grande arranque/apagado | 1 | 0 | por defecto | ventana por _CRS sin xnvgbar1 (calcula 0x7c00000000 en el fixture); xnvgbar1 manda |
| Telemetría, NVML y energía (DVFS/boost) | 1 | 0,5 | por defecto | DVFS ok; boost/NVML bajo carga sin medir |

## NVG-FBR

| Función | Código | GPU | Interruptor | Nota |
|---|---|---|---|---|
| Modos, EDID y modeset (NVKMS) | 1 | 1 | por defecto | MP242L |
| Flips, vblank y scan-out | 1 | 1 | por defecto | NVGFB 0.1.10+ |
| Cambio de tasa de refresco | 1 | 1 | por defecto | NVGFB 0.1.8 + NVGA 0.6.29 |
| Cursor por hardware | 1 | 1 | por defecto | por defecto |
| Gamma (LUT) | 1 | 0 | por defecto | nvgfbgamma=1, B5 sin pasar |
| VRR | 1 | 0 | por defecto | monitor sin VRR: no validable aquí |
| HDR: leer capacidad | 1 | 0 | por defecto | nvg-hdr sin leer en K1 |
| HDR: emitir | 1 | 0 | nvgfbhdr=1 | infoframe ST 2084 + BT.2100 desde kIOFBHDRMetaDataAttribute |
| DPMS | 1 | 0 | por defecto | sin validar en tarjeta |
| Hotplug | 1 | 0,5 | por defecto | solo un monitor |
| Rotación y DSR | 0,5 | 0 | nvgfbxform=1 | rotación 90/180/270 compuesta por WindowServer (detailed timings, como la referencia; el cabezal no gira); DSR: NVKMS rechazó el escalado del cabezal por KAPI |
| Multi-head | 0,5 | 0 | por defecto | solo HDMI probado |
| Sueño/despertar | 1 | 1 | por defecto | cabeza apagada/encendida con el aviso de NVGRM; K1 13-dic 13:20 (#266), por defecto desde 14-dic |
| Cola de bloques VRAM por clase y borrado por CE | 1 | 0 | por defecto | adaptador: PMA del RM + borrado por CE al liberar (norma adaptador-primero) |
| Audio HDMI/DP (publicación de puertos/ELD) | 1 | 0 | por defecto | PR #167, host |

## NVG-ACC

| Función | Código | GPU | Interruptor | Nota |
|---|---|---|---|---|
| IOSurface: import/export, page-on/off | 1 | 1 | por defecto | K1 11-dic |
| Colas, holds y eventos de WS | 1 | 1 | por defecto | K1 11-dic |
| Copy engine | 1 | 1 | por defecto | CE PASS |
| Publicación a WS / ruta AGDC | 1 | 1 | por defecto | 881/881 cuadros |
| PerformanceStatistics y ritmo de telemetría | 1 | 0,5 | por defecto | activo; spec 08 sin pruebas |
| Captura / screen sharing | 1 | 0 | por defecto | sin medir con OBS/Zoom |
| RMT / pixconv / shapeSurface | 1 | 1 | por defecto | nvgRmNewClient en NVGRM; K1 21.º (NotificationCenter con dispositivo) |
| Desalojo de residencia | 0,5 | 0 | NVG_PAGEABLE=1 | adaptador: memoria paginable del driver; falta la reserva de VA que diga el K1 |
| Selección de GPU / multi-GPU | 1 | 0 | por defecto | gpusel host; una sola GPU |
| Estabilidad en uso largo (0 Xid) | 1 | 0,5 | por defecto | Xid 69 de ControlCenter abierto |
| Superficies multiplano (nv12 plano 1) | 1 | 0 | por defecto | page-off de todos los planos (0.6.31); arreglo sin K1 |

## NVG-MTL

| Función | Código | GPU | Interruptor | Nota |
|---|---|---|---|---|
| Compute | 1 | 1 | por defecto | MetalTest 41/0 |
| Render, MRT y blending | 1 | 1 | por defecto | #217 6/6 |
| Texturas, samplers, heaps | 1 | 1 | por defecto | texturas 106/106 |
| Sincronización y eventos | 1 | 1 | por defecto | sync 37/37 |
| Presentación / WindowServer | 1 | 1 | por defecto | escritorio acelerado |
| Argument buffers | 1 | 1 | por defecto | args PASS |
| Indirect command buffers | 0,5 | 0 | por defecto | codificados por CPU completos; codificación por GPU y rango leído por GPU = fase 2 |
| Constantes de función | 1 | 0,5 | por defecto | escalares/vectores; struct/array no existen en Metal (rechazo correcto) |
| Teselación | 1 | 1 | por defecto | por defecto en apps, K1 12-dic |
| Texel buffers | 1 | 1 | por defecto | texture_buffer_offsets PASS |
| Atómicos de threadgroup | 1 | 0,5 | por defecto | pb49 medido; MetalTest |
| Precisión (ULP, int64, double) | 1 | 1 | por defecto | math_precision/int64 PASS |
| Caché de pipelines y archivos binarios | 1 | 1 | por defecto | #218 |
| Gestión de VRAM (working set, paginación del driver) | 1 | 0,5 | por defecto | paginación opt-in |
| Shaders de WindowServer 24H241 (258 funciones) | 1 | 0,94 | por defecto | ws_gpu |
| MetalFX / DLSS | 0,5 | 0 | por defecto | no prioridad (Isaac) |
| Ray tracing | 0,5 | 0 | por defecto | en pausa (Isaac) |
| Juego Metal real | 1 | 0 | por defecto | solo hardware: falta ejecutarlo |
