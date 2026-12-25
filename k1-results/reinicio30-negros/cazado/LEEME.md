# Negro cazado en reinicio30 (25-dic 12:16, 0 -> 405 por mil)

Cargado: NVGAccelerator 4131B4D1-86E5-365D-BE00-1D766CDB2841; xnvg=1. `WebKitDebugAcceleratedDrawingEnabled` NO existe en ai.strata.desktop.

negro.jpg (1920x1080): negro en x 240, y 64, 1440x880 = toda la zona web de Strata; solo se ven la cabecera y las tarjetas de Habilidades. despues.jpg: sin negro (0 celdas), se repinta sola o al cambiar de app (la captura no dice cual).

Volcado (sys_black.txt, 205 planos): las teselas de Strata (416/512 x 380/512) con `sys-black 256 zero 256`: los cuatro bytes a cero, o sea nunca pintadas o vaciadas, NO pintadas de negro opaco, pese a escrituras de CPU contadas (wr 12-44) y subidas por WindowServer (U,G). No se sabe cual de esos planos es el fondo visible: tambien hay capas transparentes o teselas viejas que son cero con normalidad.

Las capturas no se suben (repo publico).
