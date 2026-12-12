#!/usr/bin/env python3
"""Porcentaje de paridad de NVG-RMP, NVG-FBR, NVG-ACC y NVG-MTL frente a la referencia (docs/PARIDAD-REFERENCIA.md).
Método fijo y repetible: cada kext tiene la lista de funciones que la referencia ofrece (las que aplican a este equipo:
Ryzen sin VT-d, sobremesa, un monitor SDR, Sequoia 24H241). Cada función lleva dos notas:
  código: 1 hecho y activo, 0.5 hecho pero opt-in / sin enganchar / parcial, 0 no hay
  GPU:    1 validado en un K1 (con dónde), 0.5 validado en parte, 0 sin probar en la tarjeta
% código = suma código / n; % GPU = suma GPU / n. Actualizar la tabla y ejecutar:  python3 tools/paridad_pct.py > docs/PARIDAD-PORCENTAJE.md"""
import datetime
A = {
 'NVG-RMP': [
  ('Arranque RM/GSP, canales, memoria', 1, 1, 'escritorio acelerado K1 11-dic'),
  ('Eventos, fences y notificaciones del RM (equivalente propio)', 1, 1, 'WS compone, sync 37/37'),
  ('BAR1: mapeos y write-combining por PAT', 1, 1, 'K1 12-dic 10:05: 6,3 GB/s, por defecto (#216)'),
  ('Enlace PCIe / ReBAR (xnvg-pcie)', 1, 0, 'solo lectura, sin leer en K1'),
  ('ASPM L1', 0.5, 0, 'plan hecho, sin enganchar'),
  ('Reset y recuperación de fallos de canal', 1, 0, 'harness host; sin provocar en K1'),
  ('Suspend/resume con VRAM retenida', 0, 0, 'sin código'),
  ('Detach y apagado limpios', 0.5, 0, 'cuelga en detach de XnuNvgRM'),
  ('Política de BAR1 grande arranque/apagado', 0, 0, 'hueco'),
  ('Telemetría, NVML y energía (DVFS/boost)', 1, 0.5, 'DVFS ok; boost/NVML bajo carga sin medir'),
 ],
 'NVG-FBR': [
  ('Modos, EDID y modeset (NVKMS)', 1, 1, 'MP242L'),
  ('Flips, vblank y scan-out', 1, 1, 'NVGFB 0.1.10+'),
  ('Cambio de tasa de refresco', 1, 1, 'NVGFB 0.1.8 + NVGA 0.6.29'),
  ('Cursor por hardware', 1, 1, 'por defecto'),
  ('Gamma (LUT)', 1, 0, 'nvgfbgamma=1, B5 sin pasar'),
  ('VRR', 1, 0, 'monitor sin VRR: no validable aquí'),
  ('HDR: leer capacidad', 1, 0, 'nvg-hdr sin leer en K1'),
  ('HDR: emitir', 0, 0, 'falta superficie PQ'),
  ('DPMS', 1, 0, 'sin validar en tarjeta'),
  ('Hotplug', 1, 0.5, 'solo un monitor'),
  ('Rotación, DSR, surround', 0, 0, 'sin código'),
  ('Multi-head', 0.5, 0, 'solo HDMI probado'),
  ('Sueño/despertar', 0, 0, 'sin código'),
  ('Cola de bloques VRAM por clase y borrado por CE', 0, 0, 'hueco'),
  ('Audio HDMI/DP (publicación de puertos/ELD)', 1, 0, 'PR #167, host'),
 ],
 'NVG-ACC': [
  ('IOSurface: import/export, page-on/off', 1, 1, 'K1 11-dic'),
  ('Colas, holds y eventos de WS', 1, 1, 'K1 11-dic'),
  ('Copy engine', 1, 1, 'CE PASS'),
  ('Publicación a WS / ruta AGDC', 1, 1, '881/881 cuadros'),
  ('PerformanceStatistics y ritmo de telemetría', 1, 0.5, 'activo; spec 08 sin pruebas'),
  ('Captura / screen sharing', 1, 0, 'sin medir con OBS/Zoom'),
  ('RMT / pixconv / shapeSurface', 0.5, 0, 'PR #100 borrador'),
  ('Desalojo de residencia', 0.5, 0, 'paginación del driver opt-in'),
  ('Selección de GPU / multi-GPU', 1, 0, 'gpusel host; una sola GPU'),
  ('Estabilidad en uso largo (0 Xid)', 1, 0.5, 'Xid 69 de ControlCenter abierto'),
  ('nv12 plano 1 (vídeo sin copia)', 0, 0, 'pendiente'),
 ],
 'NVG-MTL': [
  ('Compute', 1, 1, 'MetalTest 41/0'),
  ('Render, MRT y blending', 1, 1, '#217 6/6'),
  ('Texturas, samplers, heaps', 1, 1, 'texturas 106/106'),
  ('Sincronización y eventos', 1, 1, 'sync 37/37'),
  ('Presentación / WindowServer', 1, 1, 'escritorio acelerado'),
  ('Argument buffers', 1, 1, 'args PASS'),
  ('Indirect command buffers', 0.5, 0, 'fase 1 CPU'),
  ('Constantes de función (struct/array no)', 0.75, 0.5, 'escalares/vectores'),
  ('Teselación', 1, 1, 'por defecto en apps, K1 12-dic'),
  ('Texel buffers', 1, 1, 'texture_buffer_offsets PASS'),
  ('Atómicos de threadgroup', 1, 0.5, 'pb49 medido; MetalTest'),
  ('Precisión (ULP, int64, double)', 1, 1, 'math_precision/int64 PASS'),
  ('Caché de pipelines y archivos binarios', 1, 1, '#218'),
  ('Gestión de VRAM (working set, paginación del driver)', 1, 0.5, 'paginación opt-in'),
  ('Shaders de WindowServer 24H241 (258 funciones)', 1, None, 'ws_gpu'),
  ('MetalFX / DLSS', 0.5, 0, 'no prioridad'),
  ('Ray tracing', 0.5, 0, 'en pausa'),
  ('Juego Metal real', 0.5, 0, 'no ejecutado'),
 ],
}
# Metal 4 no cuenta: MTL4* solo existe en macOS 26 (docs/PENDIENTES.md 3.2). RTD3 (portátiles), DMA/IOMMU (Ryzen sin VT-d),
# DDC/retroiluminación (la KAPI de NVKMS no las expone), fence_table/evwait de la referencia (contrato con NVK) y CUDA
# (la referencia no lo ofrece) tampoco.
import sys
WS = float(sys.argv[1]) if len(sys.argv) > 1 else 0.0   # nota GPU de los shaders de WS (ws_gpu: funciones OK / 258)
print('# Porcentaje de paridad por kext (%s)\n' % datetime.date.today().isoformat())
print('Generado por `tools/paridad_pct.py`; el método está en su cabecera. Código: 1 activo, 0,5 opt-in/parcial. GPU: 1 validado en K1.\n')
print('| Kext | Funciones | % código | % validado en GPU |\n|---|---|---|---|')
rows = []
for k, items in A.items():
    c = sum(i[1] for i in items); g = sum((WS if i[2] is None else i[2]) for i in items); n = len(items)
    print('| %s | %d | %d %% | %d %% |' % (k, n, round(100 * c / n), round(100 * g / n)))
for k, items in A.items():
    print('\n## %s\n\n| Función | Código | GPU | Nota |\n|---|---|---|---|' % k)
    for name, c, g, note in items:
        g = WS if g is None else g
        print('| %s | %s | %s | %s |' % (name, ('%g' % c).replace('.', ','), ('%g' % round(g, 2)).replace('.', ','), note))
