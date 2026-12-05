#!/usr/bin/env python3
"""Cruza la API Metal que usan los juegos (api_metal_selectores.tsv de P9) con lo que implementa el frontal de NVGMetal
(salida de nvgmetal_selectores.py) y reparte cada hueco por paquete de NVGMetal.

uso: cruce_nvgmetal.py <api_metal_selectores.tsv> <nvgmetal-selectores.json> <salida-dir>
     escribe <salida-dir>/huecos.tsv y <salida-dir>/huecos.json

Un selector cuenta para el driver si uno de sus dueños probables es un protocolo que implementa el driver (MTLDevice,
colas, command buffers, encoders, recursos, estados...). Los selectores de clases de Apple (descriptores,
CAMetalLayer, MTLCaptureManager, reflexión) no los implementa el driver: se listan como "rasgos" que el driver tiene que
honrar al leer el descriptor, con el paquete que los honra.
Estado por selector del driver: "sí" (lo define una clase NVGMTL que adopta el protocolo), "rechaza" (el método solo
rechaza con motivo), "no" (ninguna clase lo define: en MTLDevice lo decide la base de Apple MTLIOAccelDevice, que suele
acabar en doesNotRecognizeSelector; en el resto es una excepción de Objective-C).
"""
import collections, csv, json, os, re, sys

tsv, sel_json, out = sys.argv[1:4]
nv = json.load(open(sel_json))['protocols']

JUEGOS = {'asphalt:Asphalt8': 'asphalt', 'angry:UnityPlayer.dylib': 'angry'}

# protocolo del SDK -> protocolos NVGMetal que lo realizan (herencia de protocolos de Metal)
REALIZA = {
    'MTLResource': ['MTLBuffer', 'MTLTexture'],
    'MTLAllocation': ['MTLBuffer', 'MTLTexture', 'MTLHeap'],
    'MTLCommandEncoder': ['MTLRenderCommandEncoder', 'MTLComputeCommandEncoder', 'MTLBlitCommandEncoder'],
    'MTLEvent': ['MTLEvent', 'MTLSharedEvent'],
}
DRIVER = {
    'MTLDevice', 'MTLCommandQueue', 'MTLCommandBuffer', 'MTLCommandEncoder', 'MTLRenderCommandEncoder',
    'MTLComputeCommandEncoder', 'MTLBlitCommandEncoder', 'MTLParallelRenderCommandEncoder',
    'MTLResourceStateCommandEncoder', 'MTLBuffer', 'MTLTexture', 'MTLHeap', 'MTLResource', 'MTLAllocation',
    'MTLSamplerState', 'MTLDepthStencilState', 'MTLRenderPipelineState', 'MTLComputePipelineState', 'MTLLibrary',
    'MTLFunction', 'MTLFence', 'MTLEvent', 'MTLSharedEvent', 'MTLCounterSampleBuffer', 'MTLCounterSet', 'MTLCounter',
    'MTLRasterizationRateMap', 'MTLArgumentEncoder', 'MTLIndirectCommandBuffer', 'MTLBinaryArchive',
    'MTLDynamicLibrary', 'MTLCommandBufferEncoderInfo', 'MTLLogContainer', 'MTLDrawable',
}

P = {1: 'P1 texturas/samplers/heaps', 2: 'P2 render', 3: 'P3 sincronización/tiempos', 4: 'P4 presentación',
     5: 'P5 argumentos/indirecto/reflexión', 6: 'P6 capacidades', 7: 'P7 bibliotecas y caché',
     0: 'integrador (núcleo)', 9: 'sparse (core-sparse)', 8: 'depuración/captura'}

def paquete(owner, sel):
    o = owner.split(':', 1)[1]
    s = sel
    if re.search(r'reflection|Arguments$|bufferStructType|members|bufferDataSize|ArgumentEncoder|IndirectCommand|'
                 r'indirectBuffer|NoCopy|gpuResourceID|gpuAddress|useResource|useHeap', s) or \
       o in ('MTLArgumentEncoder', 'MTLIndirectCommandBuffer', 'MTLArgument', 'MTLStructType', 'MTLStructMember',
             'MTLRenderPipelineReflection', 'MTLComputePipelineReflection', 'MTLType', 'MTLPointerType',
             'MTLArrayType', 'MTLTextureReferenceType', 'MTLArgumentDescriptor'):
        return 5
    if o in ('MTLResourceStateCommandEncoder',) or re.search(r'sparse|TextureMappings|TileSize', s, re.I):
        return 9
    if o in ('MTLCaptureManager', 'MTLCaptureDescriptor', 'MTLCaptureScope') or re.search(r'Capture|DebugGroup|Signpost', s):
        return 8
    if o in ('CAMetalLayer', 'CAMetalDrawable', 'MTLDrawable', 'CAMetalDisplayLink') or re.search(r'presentDrawable|Drawable|iosurface|EDR', s, re.I):
        return 4
    if o in ('MTLEvent', 'MTLSharedEvent', 'MTLFence', 'MTLCounterSampleBuffer', 'MTLCounterSet', 'MTLCounter',
             'MTLCounterSampleBufferDescriptor', 'MTLCommandBufferEncoderInfo', 'MTLLogContainer') or \
       re.search(r'Fence|Event|Counter|Timestamp|GPUStartTime|GPUEndTime|kernelStartTime|kernelEndTime|Handler|'
                 r'waitUntil|errorOptions|^error$|^status$|^logs$|encoderInfos|retainedReferences', s):
        return 3
    if re.search(r'CompareFunction|StepFunction|setVertexFunction|setFragmentFunction', s):
        return 2
    if o in ('MTLLibrary', 'MTLFunction', 'MTLCompileOptions', 'MTLFunctionConstantValues', 'MTLBinaryArchive',
             'MTLDynamicLibrary', 'MTLFunctionConstant', 'MTLFunctionDescriptor') or \
       re.search(r'Library|Function|BinaryArchive|ComputePipelineState', s):
        return 7
    if o in ('MTLTexture', 'MTLTextureDescriptor', 'MTLSamplerState', 'MTLSamplerDescriptor', 'MTLHeap',
             'MTLHeapDescriptor') or re.search(r'Texture|Sampler|Heap|Mipmap|replaceRegion|getBytes|Aliasable', s):
        return 1
    if o in ('MTLDevice',) and re.search(r'^supports|^max|Supported$|^name$|registryID|^architecture$|recommended|'
                                          r'hasUnifiedMemory|isLowPower|isRemovable|isHeadless|location|peer|'
                                          r'currentAllocatedSize|readWriteTextureSupport|argumentBuffersSupport|'
                                          r'minimumLinearTextureAlignment|SamplePositions', s):
        return 6
    if o.startswith(('MTLRender', 'MTLDepthStencil', 'MTLStencil', 'MTLVertex', 'MTLParallelRender', 'MTLRasterization',
                     'MTLBlend', 'MTLAttribute', 'MTLBufferLayout', 'MTLStageInput')) or \
       re.search(r'RenderPipeline|DepthStencil|draw|Patch|Tessellation|Viewport|Scissor|Rasterization|Stencil|'
                 r'Winding|CullMode|FillMode|DepthBias|BlendColor|Visibility', s):
        return 2
    return 0

def estado(proto, sel):
    if proto not in DRIVER:
        return None
    reales = REALIZA.get(proto, [proto])
    tiene = [r for r in reales if sel in nv.get(r, {}).get('selectors', [])]
    rech = [r for r in reales if sel in nv.get(r, {}).get('refuses', [])]
    if tiene and len(rech) == len(tiene):
        return 'rechaza'
    if tiene and len(tiene) == len(reales):
        return 'sí'
    if tiene:
        return 'parcial (%s)' % ','.join(tiene)
    return 'no'

usos = collections.defaultdict(lambda: {'juegos': set(), 'ambiguo': False, 'duenos': []})
with open(tsv, newline='') as f:
    for r in csv.DictReader(f, delimiter='\t'):
        j = JUEGOS.get(r['binario'])
        if not j:
            continue
        if 'x86_64' not in r['arquitecturas']:
            continue   # este Mac es x86_64
        u = usos[r['selector']]
        u['juegos'].add(j)
        u['ambiguo'] = u['ambiguo'] or r['ambiguo'] == 'sí'
        u['duenos'] = [d for d in r['duenos_probables'].split(',') if d]

filas = []
for sel, u in sorted(usos.items()):
    driver = [d for d in u['duenos'] if d.startswith('protocolo:') and d.split(':', 1)[1] in DRIVER]
    if driver:
        for d in driver:
            e = estado(d.split(':', 1)[1], sel)
            filas.append({'selector': sel, 'dueno': d, 'tipo': 'driver', 'estado': e,
                          'paquete': P[paquete(d, sel)], 'juegos': sorted(u['juegos']), 'ambiguo': u['ambiguo']})
    elif not u['ambiguo']:
        d = u['duenos'][0] if u['duenos'] else 'clase:?'
        filas.append({'selector': sel, 'dueno': ','.join(u['duenos']), 'tipo': 'rasgo (clase de Apple)',
                      'estado': None, 'paquete': P[paquete(d, sel)], 'juegos': sorted(u['juegos']),
                      'ambiguo': False})

os.makedirs(out, exist_ok=True)
with open(os.path.join(out, 'huecos.tsv'), 'w') as f:
    f.write('selector\tdueno\ttipo\testado_nvgmetal\tpaquete\tjuegos\tambiguo\n')
    for r in filas:
        f.write('\t'.join([r['selector'], r['dueno'], r['tipo'], r['estado'] or '-', r['paquete'],
                           ','.join(r['juegos']), 'sí' if r['ambiguo'] else 'no']) + '\n')
json.dump(filas, open(os.path.join(out, 'huecos.json'), 'w'), indent=1, ensure_ascii=False)

res = collections.Counter()
for r in filas:
    if r['tipo'] == 'driver' and not r['ambiguo']:
        for j in r['juegos']:
            res[(j, r['paquete'], r['estado'].split(' ')[0])] += 1
for k in sorted(res):
    print('\t'.join(k), res[k])
