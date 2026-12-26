# Qué decimos y qué lo prueba

Generado con `tools/prueba/tabla.sh --md` desde `tools/prueba/afirmaciones.tsv`; no editar a mano.

| Prueba | Orden | Para quién |
|---|---|---|
| Corta (unos 5 min) | `tools/prueba/corta.sh` (o `sudo xnvg comprobar`) | cualquier usuario |
| Dura (2 h y las comprobaciones) | `tools/prueba/dura.sh` | antes de publicar; puede colgar el equipo |

| Área | Lo que decimos | Lo prueba | Nota |
|---|---|---|---|
| Arranque | Arranca con el RM 620.85.02 y sin errores de GPU (Xid) | corta y dura |  |
| Arranque | Enlace PCIe, ReBAR y BAR1 | corta y dura |  |
| Arranque | Telemetría de la GPU (temperatura, VRAM) | corta y dura |  |
| Arranque | Arranque desde el disco interno | a mano | docs/B1-B4-INTERNO.md |
| Pantalla | Gamma | corta y dura |  |
| Pantalla | El driver lee que el monitor admite HDR | corta y dura |  |
| Pantalla | Apagar y encender la pantalla | corta y dura |  |
| Pantalla | Salida HDR10 y color a 10 bits | a mano | tools/pruebas/hdr.sh |
| Pantalla | Cambio de Hz, rotación y Ajustes > Pantallas | a mano | a ojo en Ajustes |
| Pantalla | Desconectar y conectar el HDMI | a mano | tools/pruebas/hdmi.sh |
| Audio | El puerto de audio HDMI se publica | corta y dura |  |
| Audio | Se oye por el monitor, también tras dormir | a mano | oírlo |
| Energía | Dormir y despertar | a mano | menú Apple > Reposo, y 0 Xid |
| Escritorio | WindowServer en reposo sin gastar CPU ni memoria | corta y dura |  |
| Escritorio | Superficies del escritorio (IOSurface) en VRAM | corta y dura |  |
| Escritorio | Captura de pantalla | a mano | Mayús+Cmd+3 |
| Escritorio | Terminal, Ajedrez y apps de Apple se ven bien | a mano | tools/tanda_final.sh apps |
| Metal | Cómputo, render y shaders (AIR a NVIDIA) | corta y dura |  |
| Metal | Mesh, ICB, argument buffers y texturas | corta y dura |  |
| Metal | Ray tracing (opcional) | corta y dura |  |
| Metal | Tile shading y sincronización | dura |  |
| Metal | MPS Lanczos y MetalFX espacial | corta y dura |  |
| Metal | Límite de FPS | corta y dura |  |
| Metal | DLSS en un juego | no verificado | ningún juego de este equipo lo pide |
| Metal | DLSS Frame Generation | a mano | solo MetalTest; HDR RGBA16F no lo admite NVIDIA |
| OpenGL | OpenGL de NVIDIA para las apps | corta y dura |  |
| Vulkan | Vulkan para apps | corta y dura |  |
| Vulkan | Smooth Motion en apps Vulkan | corta y dura |  |
| Vulkan | Minecraft con Vulkan | a mano | jugar y mirar FPS |
| Vídeo | Decodificar H.264, HEVC, AV1 y VP9 con Vulkan Video | corta y dura |  |
| Vídeo | Decodificar H.264 y HEVC con VideoToolbox | corta y dura |  |
| Vídeo | Codificar H.264 y HEVC con VideoToolbox | dura |  |
| Vídeo | Vídeo en Brave y QuickTime | a mano | a ojo |
| CUDA | CUDA por la librería nativa | dura | con --cuda |
| CUDA | CUDA no mezcla memoria entre procesos | a mano | cuda_dylib_scrub a solas (necesita media tarjeta) |
| CUDA | API completa de CUDA y OptiX | a mano | tools/tanda/70-cuda.sh, con permiso por arranque |
| CUDA | Motores de IA (llama.cpp, Ollama, Strata, PolyStrata, Basalt) | a mano | abrir cada app |
| Fiabilidad | Con la VRAM casi llena no se corrompe la memoria | dura |  |
| Fiabilidad | Aguanta horas con todo a la vez | dura |  |
| Fiabilidad | Devuelve la memoria al acabar | dura |  |
| Recuperación | La GPU se reconstruye en una app (sin fallo real) | dura |  |
| Recuperación | Recuperación tras un fallo real, en app y escritorio | a mano | tools/pruebas/recuperacion-app.sh y recuperacion.sh, con alguien delante |
| Instalación | Instalar, volver y quitar en un Mac limpio | **sin prueba** | solo simulado (tools/install/test_xnvg.sh) |
| Fallos | Sin cuadros negros en Strata sin el rodeo de WebKit | **sin prueba** | causa abierta |
| Otros | HiDPI, más de 100 Hz, DSC, VRR, varios monitores, ASPM L1, otras GPU | no verificado | este equipo no lo permite |
| Recuperación | Recuperación activada en el escritorio | corta y dura |  |

Automáticas: 27. A mano: 15. Sin prueba: 2. No verificado: 2.
