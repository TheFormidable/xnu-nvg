# Cuelgue al cerrar Ollama (cand15.5, arranque de las 22:38, 1-ene-2027)

- Bloqueo de Apple `fontd` esperándose a sí mismo (respuesta XPC síncrona dentro de la cola de FontWorker) desde ~22:42:43.
  Detrás quedaron Finder, Claude, Ollama y DockHelper. Fuente: informe de cuelgue de macOS (no se sube: lista todo el equipo).
- Sin Xid, sin `_REFUSED` ni `nvg_s3_compile`. WindowServer seguía vivo. Ollama detectó la RTX 5050 con CUDA.
- No hay prueba de que el driver lo cause.
