# PR 221 (claude/no-fragment, 20dad03c) probado por inyección en K1, sin instalar
- Ventana RenderBox (2 por variante): instalado = miles de "without a fragment function"; rama = 0, pero 60 FailOnBinaryArchiveMiss (path_edges falla con nvg_no_fragment, no dibuja); rama + parche = 0 y 0.
- MetalTest sin metalfx: rama 41/0 (7 UNSUPPORTED), rama + parche 41/0.
- Escena: rama 125 FPS (1% low 5.5; otro hilo corría ws_gpu a la vez), rama + parche 152 FPS. Antes con 3842ac52: 152 y 145.
- Xid durante las pruebas: ninguno de rbrepro, MetalTest ni ControlCenter (sí Xid 109 de ws_gpu, del otro hilo).
- Sin captura de la ventana: screencapture no tiene permiso y solo da el fondo.
- libair2nvvm.a no se recompiló: las fuentes solo difieren en un comentario.
