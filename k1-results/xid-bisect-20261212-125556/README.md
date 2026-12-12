# Xid 69: intento de reproducción sin tocar ControlCenter, y micro_cb con #220
- rbrepro.swift (SwiftUI con drawingGroup, ventana propia 6 s, NVGMetal instalado 12:46): 0 Xid en 4 ejecuciones (normal, NVG_TESSELLATION=0, NVG_TEXEL_BUFFER=0, NVG_DONE_SPIN_US=0).
- Sí reproduce: 45-60 fallos "not in the pipeline's binary archives (FailOnBinaryArchiveMiss)" y miles de "path_edges: a render pipeline without a fragment function ... is not supported yet".
- killall ControlCenter: NO hecho (no es un proceso mío; falta permiso de Isaac).
- resumen.txt: micro_cb con #220 inyectado frente al instalado, alternados.
