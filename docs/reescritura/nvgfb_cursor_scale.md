# kernel/nvgfb/include/nvgfb_cursor_scale.h

## Para qué
El cursor de hardware va sobre el raster, después de que el escritorio se haya escalado a él. macOS dibuja el cursor
para el escritorio, así que el driver debe encoger (o ampliar) la imagen y sus medidas; sin ello, un escritorio
5120x2880 sobre un raster 3840x2160 muestra un cursor 4/3 demasiado grande.

## Interfaz (la usan `nvgfb_gc.c` y `host/test_gc.c`)
C puro, solo cabecera, sirve en kext y en host; sin memoria dinámica, sin coma flotante, sin estado ni cerrojos.

- `unsigned nvgfb_cursor_len(unsigned len, unsigned raster, unsigned desktop)`: una longitud en píxeles del escritorio
  pasada a píxeles del raster (factor raster/desktop), redondeada al más cercano (la mitad, hacia arriba) y nunca 0.
  Devuelve `len` tal cual si alguno de los tres es 0 o si raster y desktop son iguales. Sin desbordar con 32 bits.
- `int nvgfb_cursor_resample(unsigned *dst, unsigned dw, unsigned dh, const unsigned *src, unsigned sw, unsigned sh)`:
  remuestrea una imagen ARGB8888 de alfa no premultiplicado, filas seguidas sin relleno, de sw x sh a dw x dh.
  Devuelve 1, o 0 sin tocar nada si un puntero es nulo, una medida es 0 o alguna pasa de 256.

## Resultado del remuestreo
Media por área: cada píxel de destino cubre su rectángulo proporcional del origen, y cada píxel de origen cuenta por la
fracción de área que solapa (también parcial). El alfa de salida es la media de los alfas por área. Cada color es la
media de los colores ponderada por área y por alfa, para que lo transparente no oscurezca ni tiña el borde. Todo
redondeado al más cercano. Si el alfa de salida queda en 0, el píxel entero es 0.

## Pruebas
`kernel/nvgfb/host/test_cursor_scale.c` (caja negra) y `host/test_gc.c`; se corren con `host/run_host_tests.sh`.

## Fuentes públicas
Formato del cursor: clases de cursor de open-gpu-kernel-modules (NVKMS KAPI, superficie ARGB8888). El resto es
aritmética.
