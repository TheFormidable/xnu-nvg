# reinicio2-post (17-dic): K1 desde la USB con reinicio2-usb

Arranque a las 11:29:02. Cargados:
- NVGRM CE52E7E4: es el build de reinicio2, con la valla ISR 8da6b47; no es el 72E9FCBD del pánico.
- NVGDisplay AB85426F.
- NVGAccelerator 0.6.43.
- NVGFramebuffer 0.1.11.
NVGMetal instalado: frontal a64864b8 (firmado B2). La nvram boot-args es la del perfil K1 de la USB.
Sin pánico desde el arranque: el último .panic es del 15-dic 16:36. WindowServer está vivo y carga NVGMetal; importa IOSurface por NVGA.
La valla ISR no publica contadores ni escribe en el log, así que no hay nada que leer de ella; la prueba es que no ha habido pánico.

Pruebas: las mismas que tools/tanda_final.sh pruebas, pero SIN k1_diario.sh, porque pide sudo y pasos manuales (Enter) de Isaac.
Corrieron todas las tools/tanda/NN-*.sh (10 a 70, CUDA incluida) bajo .gpu-lock (11:34–11:39), con HEAD 32912728.
Resultado: PASS 65, FAIL 4, SKIP 13. checks.txt cuenta 5 FAIL porque grep ' FAIL ' también atrapa la línea SKIP de M36, que contiene "NVGMETAL_RT FAIL".

FAIL:
- FBR Gamma (LUT): gamma-commits 0 -> 0. Ningún commit de gamma en este arranque, porque nada cambió la LUT.
- ACC Captura: screencapture dio 43607 bytes a 1920x1080, probablemente una imagen negra o casi vacía.
- ACC 0 Xid: un Xid 109 (CTX SWITCH TIMEOUT) a las 11:33:34, de recover_probe pid 2455. Fue la sonda de OTRO hilo, mientras yo esperaba el cerrojo, antes de que empezaran estas tandas.
- ACC IOSurface: 13 rechazos de IMPORT_OBJECT_FROM_FD (0x3d06) en WindowServer, el primero a las 11:29:31.

37-acc-pitch: PASS los dos checks. nvga-pitch-rows = driver, y 0 texturas de WindowServer por P3 por culpa del pitch (10 por P3 por otras causas; el 12-dic eran 475).
70-cuda: SKIP uvm, porque NVGRM no se compiló con --uvm.
