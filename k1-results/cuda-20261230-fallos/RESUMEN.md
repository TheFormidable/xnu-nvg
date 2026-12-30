# CUDA con fallos y partes sin cubrir, 30-dic-2026

`tools/pruebas/cuda-fallos.sh`, lanzado por Isaac (03:33, hora del Mac) en el arranque de las 02:36, driver 620.85.02 y programas de `9d69774f` (las pruebas, de `claude/nvga-24H241`). WindowServer el mismo en los cuatro pasos.

| Paso | Resultado |
|---|---|
| paridad (11 secciones: memset, 2D, 3D, globales, esperas de stream, prioridad, grafos, cooperativo, *advise*, funciones en el stream, memoria virtual) | PASS, 0 fallos, todas ofrecidas por el driver |
| paginas (16384 páginas, 3 rondas) | PASS, 0 palabras mal, núcleo más lento 0,07 s, 0 Xid |
| matar (SIGKILL con el núcleo en marcha) | PASS: el proceso desapareció en 0,1 s (el driver cortó su núcleo) y uno nuevo funcionó 1,0 s después; 0 Xid |
| ilegal (escritura en `0xdeadbe0000`) | PASS: error 700, un proceso nuevo funciona y el vecino hizo 49 pasadas sin fallos |

El único Xid es el provocado: `Xid 31 ... name=fault ... MMU Fault ... faulted @ 0xde_adbe0000, FAULT_PDE ACCESS_TYPE_VIRT_WRITE`. Sin `assert`. En el proceso que falla, un contexto nuevo no funciona (error 700): hay que relanzarlo, como documenta CUDA.
