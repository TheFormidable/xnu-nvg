# Qué decimos y qué lo prueba

Generado con `tools/prueba/tabla.sh --md` desde `tools/prueba/afirmaciones.tsv`; no editar a mano.

| Prueba | Orden | Para quién |
|---|---|---|
| Corta (unos 5 min) | `tools/prueba/corta.sh` (o `sudo xnvg comprobar`) | cualquier usuario |
| Usuario curioso (unos 12 min) | `tools/prueba/curioso.sh` | antes de publicar; abre apps y pregunta qué ves |
| Dura (2 h) | `tools/prueba/dura.sh` | opcional; puede dejar el equipo sin usar |

| Área | Lo que decimos | Lo prueba | Nota |
|---|---|---|---|
| Arranque | Arranca con el RM 620.85.02 y sin errores de GPU (Xid) | corta y curioso |  |
| Arranque | Enlace PCIe, ReBAR y BAR1 | corta y curioso |  |
| Arranque | Telemetría de la GPU (temperatura, VRAM) | corta y curioso |  |
| Arranque | Arranque desde el disco interno | a mano | docs/B1-B4-INTERNO.md |
| Pantalla | Gamma | corta y curioso |  |
| Pantalla | El driver lee que el monitor admite HDR | corta y curioso |  |
| Pantalla | Apagar y encender la pantalla | corta y curioso |  |
| Pantalla | Cambiar de frecuencia y a 720p | curioso |  |
| Pantalla | Salida HDR10 y color a 10 bits | a mano | tools/pruebas/hdr.sh |
| Pantalla | Rotación | a mano | a ojo en Ajustes |
| Pantalla | Desconectar y conectar el HDMI | a mano | tools/pruebas/hdmi.sh |
| Audio | El puerto de audio HDMI se publica | corta y curioso |  |
| Audio | Se oye por el monitor | curioso | se le pregunta al usuario; en reinicio37 Isaac dice que funciona (27-dic) |
| Audio | Se sigue oyendo tras dormir | a mano | oírlo |
| Energía | Dormir y despertar | a mano | menú Apple > Reposo, y 0 Xid |
| Escritorio | WindowServer en reposo sin gastar CPU ni memoria | corta y curioso |  |
| Escritorio | Superficies del escritorio (IOSurface) en VRAM | corta y curioso |  |
| Escritorio | Captura de pantalla | a mano | Mayús+Cmd+3 |
| Escritorio | Ajedrez, Mapas y Ajustes > Pantallas se abren y se ven bien | curioso | se le pregunta al usuario; en reinicio37 Isaac dice que funciona (27-dic) |
| Metal | Cómputo, render y shaders (AIR a NVIDIA) | corta y curioso |  |
| Metal | Mesh, ICB, argument buffers y texturas | corta y curioso |  |
| Metal | Ray tracing (opcional) | corta y curioso |  |
| Metal | Tile shading y sincronización | curioso |  |
| Metal | MPS Lanczos y MetalFX espacial | corta y curioso |  |
| Metal | Límite de FPS | corta y curioso |  |
| Metal | DLSS en un juego | no verificado | ningún juego de este equipo lo pide |
| Metal | DLSS Frame Generation | a mano | solo MetalTest; HDR RGBA16F no lo admite NVIDIA |
| OpenGL | OpenGL de NVIDIA para las apps | corta y curioso |  |
| Vulkan | Vulkan para apps | corta y curioso |  |
| Vulkan | Smooth Motion en apps Vulkan | corta y curioso |  |
| Vulkan | Minecraft con Vulkan | a mano | jugar y mirar FPS |
| Vídeo | Decodificar H.264, HEVC, AV1 y VP9 con Vulkan Video | corta y curioso |  |
| Vídeo | Decodificar H.264 y HEVC con VideoToolbox | corta y curioso |  |
| Vídeo | Codificar H.264 y HEVC con VideoToolbox | curioso |  |
| Vídeo | Vídeo en QuickTime, y vídeo y WebGL2 en Brave | curioso | se le pregunta al usuario; en reinicio37 Isaac dice que funciona (27-dic) |
| CUDA | CUDA por la librería nativa | curioso | con --cuda |
| CUDA | CUDA no mezcla memoria entre procesos | a mano | cuda_dylib_scrub a solas (necesita media tarjeta) |
| CUDA | API completa de CUDA y OptiX | a mano | tools/tanda/70-cuda.sh, con permiso por arranque |
| CUDA | Motores de IA (llama.cpp, Ollama, Strata, PolyStrata, Basalt) | a mano | abrir cada app |
| Fiabilidad | Con la VRAM casi llena no se corrompe la memoria | curioso |  |
| Fiabilidad | Aguanta horas con todo a la vez | dura (opcional) |  |
| Fiabilidad | Devuelve la memoria al acabar | curioso |  |
| Fiabilidad | Cerrar a la fuerza una app que usa la GPU no rompe nada | curioso |  |
| Fiabilidad | Varias cosas a la vez | curioso |  |
| Fiabilidad | Abrir y cerrar apps muchas veces no acumula memoria | curioso |  |
| Fiabilidad | El informe para avisar de un fallo no lleva usuario ni número de serie | curioso |  |
| Recuperación | La GPU se reconstruye en una app (sin fallo real) | curioso |  |
| Recuperación | Recuperación tras un fallo real, en app y escritorio | a mano | tools/pruebas/recuperacion-app.sh y recuperacion.sh, con alguien delante |
| Instalación | Instalar, volver y quitar en un Mac limpio | **sin prueba** | solo simulado (tools/install/test_xnvg.sh) |
| Fallos | Sin cuadros negros en Strata sin el rodeo de WebKit | **sin prueba** | causa abierta |
| Otros | HiDPI, más de 100 Hz, DSC, VRR, varios monitores, ASPM L1, otras GPU | no verificado | este equipo no lo permite |
| Recuperación | Recuperación activada en el escritorio | corta y curioso |  |

Automáticas: 35. A mano: 13. Sin prueba: 2. No verificado: 2.
