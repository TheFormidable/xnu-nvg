#!/usr/bin/env python3
"""Porcentaje de paridad de NVG-RMP, NVG-FBR, NVG-ACC y NVG-MTL frente a la referencia (2508c38b:docs/historico/PARIDAD-REFERENCIA.md).
Método fijo y repetible: cada kext tiene la lista de funciones que la referencia ofrece (las que aplican a este equipo:
Ryzen sin VT-d, sobremesa, un monitor SDR, Sequoia 24H241). Cada función lleva dos notas:
  código: 1 hecho (activo, u opt-in porque la norma no enciende nada sin K1: el 5.º campo dice el interruptor),
          0.5 parcial / sin enganchar, 0 no hay
  GPU:    1 validado en un K1 (con dónde), 0.5 validado en parte, 0 sin probar en la tarjeta
% código = suma código / n; % GPU = suma GPU / n. Actualizar la tabla y ejecutar:  mkdir -p build/reports && python3 tools/paridad_pct.py > build/reports/PARIDAD-PORCENTAJE.md"""
import datetime
A = {
 'NVG-RMP': [
  ('Arranque RM/GSP, canales, memoria', 1, 1, 'escritorio acelerado K1 11-dic'),
  ('Eventos, fences y notificaciones del RM (equivalente propio)', 1, 1, 'WS compone, sync 37/37'),
  ('BAR1: mapeos y write-combining por PAT', 1, 1, 'K1 12-dic 10:05: 6,3 GB/s, por defecto (#216)'),
  ('Enlace PCIe / ReBAR (xnvg-pcie)', 1, 1, 'K1 15-dic (tanda-20261215-005607): x8 8 GT/s leído (techo de la ranura/BIOS)'),
  ('ASPM L1', 1, 0, 'L1 en puerto y GPU, deshecho al parar/apagar; K1 15-dic (tanda-20261215-005607): el puerto superior no admite L1 (hardware)', 'nvgaspm=1'),
  ('Reset y recuperación de fallos de canal', 1, 0, 'harness host; sin provocar en K1'),
  ('Suspend/resume con VRAM retenida', 1, 1, 'STANDBY/RESUME del RM, VRAM en archivo temporal paginable, compuerta RMT; K1 13-dic 13:20 (#266), por defecto desde 14-dic (xnvgpm=0 apaga)'),
  ('Detach y apagado limpios', 0.5, 0, 'apagado deshace BAR1/PAT/ASPM; detach cuelga sin datos (falta spindump en el cuelgue)'),
  ('Política de BAR1 grande arranque/apagado', 1, 1, 'K1 15-dic (tanda-20261215-005607): sin xnvgbar1, 8192 MiB en 0x7c00000000 con PAT WC; xnvgbar1 manda'),
  ('Telemetría, NVML y energía (DVFS/boost)', 1, 0.5, 'DVFS ok; boost/NVML bajo carga sin medir'),
 ],
 'NVG-FBR': [
  ('Modos, EDID y modeset (NVKMS)', 1, 1, 'MP242L'),
  ('Flips, vblank y scan-out', 1, 1, 'NVGFB 0.1.10+'),
  ('Cambio de tasa de refresco', 1, 1, 'NVGFB 0.1.8 + NVGA 0.6.29'),
  ('Cursor por hardware', 1, 1, 'por defecto'),
  ('Gamma (LUT)', 1, 0, 'nvgfbgamma=1; K1 15-dic (tanda-20261215-005607): FAIL, gamma-commits 0 tras Night Shift'),
  ('VRR', 1, 0, 'monitor sin VRR: no validable aquí'),
  ('HDR: leer capacidad', 1, 1, 'K1 15-dic (tanda-20261215-005607): nvg-hdr HDR10 BT.2020 301 cd/m2'),
  ('HDR: emitir', 1, 0, 'infoframe ST 2084 + BT.2100 desde kIOFBHDRMetaDataAttribute', 'nvgfbhdr=1'),
  ('DPMS', 1, 1, 'K1 15-dic (tanda-20261215-005607): apagar y encender ok'),
  ('Hotplug', 1, 0.5, 'solo un monitor'),
  ('Rotación y DSR', 0.5, 0.5, 'K1 15-dic (build/siguiente): rotación confirmada a ojo por Isaac; rotación 90/180/270 compuesta por WindowServer (detailed timings, como la referencia; el cabezal no gira); DSR: NVKMS rechazó el escalado del cabezal por KAPI', 'nvgfbxform=1'),
  ('Multi-head', 0.5, 0, 'solo HDMI probado'),
  ('Sueño/despertar', 1, 1, 'cabeza apagada/encendida con el aviso de NVGRM; K1 13-dic 13:20 (#266), por defecto desde 14-dic'),
  ('Cola de bloques VRAM por clase y borrado por CE', 1, 0, 'adaptador: PMA del RM + borrado por CE al liberar (norma adaptador-primero)'),
  ('Audio HDMI/DP (publicación de puertos/ELD)', 1, 0, 'PR #167, host'),
 ],
 'NVG-ACC': [
  ('IOSurface: import/export, page-on/off', 1, 1, 'K1 11-dic'),
  ('Colas, holds y eventos de WS', 1, 1, 'K1 11-dic'),
  ('Copy engine', 1, 1, 'CE PASS'),
  ('Publicación a WS / ruta AGDC', 1, 1, '881/881 cuadros'),
  ('PerformanceStatistics y ritmo de telemetría', 1, 0.5, 'activo; spec 08 sin pruebas'),
  ('Captura / screen sharing', 1, 0.5, 'K1 15-dic (tanda-20261215-005607): screencapture 1920x1080 PASS; OBS/Zoom sin medir'),
  ('RMT / pixconv / shapeSurface', 1, 1, 'nvgRmNewClient en NVGRM; K1 21.º (NotificationCenter con dispositivo)'),
  ('Desalojo de residencia', 0.5, 0.5, 'K1 15-dic (tanda-20261215-005607): MetalTest con NVG_PAGEABLE=1 PASS; adaptador: memoria paginable del driver; falta la reserva de VA que diga el K1', 'NVG_PAGEABLE=1'),
  ('Selección de GPU / multi-GPU', 1, 0, 'gpusel host; una sola GPU'),
  ('Estabilidad en uso largo (0 Xid)', 1, 1, 'K1 15-dic (tanda-20261215-005607): 0 Xid en todo el arranque, WindowServer estable'),
  ('Superficies multiplano (nv12 plano 1)', 1, 0, 'page-off de todos los planos (0.6.31); arreglo sin K1'),
 ],
 'NVG-MTL': [
  ('Compute', 1, 1, 'MetalTest 41/0'),
  ('Render, MRT y blending', 1, 1, '#217 6/6'),
  ('Texturas, samplers, heaps', 1, 1, 'texturas 106/106'),
  ('Sincronización y eventos', 1, 1, 'sync 37/37'),
  ('Presentación / WindowServer', 1, 1, 'escritorio acelerado'),
  ('Argument buffers', 1, 1, 'args PASS'),
  ('Indirect command buffers', 0.5, 0.5, 'K1 15-dic (tanda-20261215-005607): icb 6/6 grupos PASS; codificados por CPU completos; codificación por GPU y rango leído por GPU = fase 2'),
  ('Constantes de función', 1, 1, 'fcx PASS en K1 15-dic; escalares/vectores; struct/array no existen en Metal (rechazo correcto)'),
  ('Teselación', 1, 1, 'por defecto en apps, K1 12-dic'),
  ('Texel buffers', 1, 1, 'texture_buffer_offsets PASS'),
  ('Atómicos de threadgroup', 1, 0.5, 'pb49 medido; MetalTest'),
  ('Precisión (ULP, int64, double)', 1, 1, 'math_precision/int64 PASS'),
  ('Caché de pipelines y archivos binarios', 1, 1, '#218'),
  ('Gestión de VRAM (working set, paginación del driver)', 1, 0.5, 'paginación opt-in'),
  ('Shaders de WindowServer 24H241 (258 funciones)', 1, None, 'ws_gpu'),
  ('MetalFX / DLSS', 0.5, 0, 'no prioridad (Isaac)'),
  ('Ray tracing', 0.5, 0.5, 'en pausa (Isaac); K1 15-dic (tanda-20261215-005607): NVGMETAL_RT 15/16'),
  ('Juego Metal real', 1, 1, 'Angry Birds Reloaded jugable (K1 14-dic) y su vídeo sin negro (e9c2899, Isaac 15-dic)'),
 ],
}
# Surround no cuenta (un monitor, una GPU). Metal 4 no cuenta: MTL4* solo existe en macOS 26 (2508c38b:docs/historico/PENDIENTES.md 3.2). RTD3 (portátiles), DMA/IOMMU (Ryzen sin VT-d),
# DDC/retroiluminación (la KAPI de NVKMS no las expone), fence_table/evwait de la referencia (contrato con NVK) y CUDA
# (la referencia no lo ofrece) tampoco.
import sys
WS = float(sys.argv[1]) if len(sys.argv) > 1 else 0.0   # nota GPU de los shaders de WS (ws_gpu: funciones OK / 258)
print('# Porcentaje de paridad por kext (%s)\n' % datetime.date.today().isoformat())
print('Generado por `tools/paridad_pct.py`; el método está en su cabecera. Código: 1 hecho (activo u opt-in hasta su K1), 0,5 parcial. GPU: 1 validado en K1.\n')
print('| Kext | Funciones | % código | % activo por defecto | % validado en GPU |\n|---|---|---|---|---|')
rows = []
for k, items in A.items():
    c = sum(i[1] for i in items); g = sum((WS if i[2] is None else i[2]) for i in items); n = len(items)
    on = sum(i[1] for i in items if len(i) < 5)
    print('| %s | %d | %d %% | %d %% | %d %% |' % (k, n, round(100 * c / n), round(100 * on / n), round(100 * g / n)))
for k, items in A.items():
    print('\n## %s\n\n| Función | Código | GPU | Interruptor | Nota |\n|---|---|---|---|---|' % k)
    for it in items:
        name, c, g, note = it[:4]; sw = it[4] if len(it) > 4 else 'por defecto'
        g = WS if g is None else g
        print('| %s | %s | %s | %s | %s |' % (name, ('%g' % c).replace('.', ','), ('%g' % round(g, 2)).replace('.', ','), sw, note))
