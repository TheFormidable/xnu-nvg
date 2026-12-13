# P3 directo en la GPU (bundle nvgmetal-p3d, sin instalar), K1, 16:08

Dos pasadas de `nvgmetal_present` (`run.sh`): `directo` y `cpu` (NVG_P3_DIRECT=0). En cada una, 52 líneas `ok` y ningún FAIL en la salida que quedó escrita.
Píxeles de entrada y salida correctos en las superficies de 832 B por fila. "the CPU route without CPU copies" sale en `directo` y no en `cpu`.
Las dos acaban en SIGSEGV (objc_release desde objc_autoreleasePoolPop, al final de main): la salida quedó cortada y falta la línea final PASS/FAIL.
Ventana: 120 fotogramas completados en ambas; con tiempo de presentación 120 en `directo` y 0 en `cpu`. Con 0, la comprobación del 90 % falla (la línea no llegó a escribirse).
La caída también ocurre sin P3 directo. Falta saber si ocurre con el bundle instalado. No se midieron tiempo por fotograma ni CPU. MetalTest no se ha pasado.

Causa probable del SIGSEGV: la propia prueba. Creaba la NSWindow bajo ARC y la cerraba con `releasedWhenClosed` en su valor por defecto (YES): una liberación de más, que salta en el autoreleasePoolPop final. Corregido en `nvgmetal_present.m`, junto con la salida línea a línea; compilado, sin volver a ejecutar.
