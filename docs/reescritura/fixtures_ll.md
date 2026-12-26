# Entradas de prueba AIR: `fixtures/tile/tile.ll`, `tile/tile_ms.ll`, `imageblock/shared.ll`

En `shader/nvvm_graphics/air2nvvm/`. Las usan `test_tile.sh` y `test_imageblock.sh` (nuestros, se pueden leer). Se
escriben como LLVM IR nuevo, con la forma AIR pública: intrínsecos `air.*`, tipo opaco `metal::_imageblock_base`
(un puntero en addrspace 4) como primer argumento, y metadatos `!air.kernel` con un nodo por argumento (índice, clase,
tipo y nombre). La forma de esos metadatos se puede ver en `fixtures/imageblock/strided.ll`, que es nuestro.

Las líneas `sed` de las pruebas buscan texto literal de las entradas viejas: al escribir las nuevas, ajusta los `sed`
a tus nombres sin cambiar lo que cada uno comprueba.

## tile.ll: kernel de tile con imageblock implícito
- Kernel `tile_k`: imageblock, posición en el threadgroup (vector de dos enteros de 16 bits) y un `constant float&`
  en el buffer 0.
- Imageblock implícito de dos campos, con `air.struct_type_info` y `air.render_target`: color 0 de tipo `half4` y
  color 1 de tipo `float`. En `struct_type_info`: `half4` en el desplazamiento 0 con 8 bytes, `float` en el 8 con 4
  (alineación 8, 16 bytes por muestra).
- Lee los dos campos con `air.load.implicit_imageblock.*` (argumentos: render target, coordenadas, selector de
  muestra, índice de muestra; sin muestreo: selector 0, índice 0), suma el valor del buffer al `float` y guarda los dos
  con `air.store.implicit_imageblock.*`.
- La prueba exige: reflexión con los slots 120 y 121; exactamente 2 cargas y 2 escrituras de superficie; traducción
  también con `--info-local`; rechazo «explicit» si el nodo dice explícito; rechazo «computed» si el número de render
  target de una carga no es constante.

## tile_ms.ll: tile por muestra
- Kernel `tile_ms`: imageblock implícito con un solo campo `half4` (color 0) y la posición en el threadgroup.
- Recorre en un bucle todas las muestras (`air.get_imageblock_samples`, 16 bits), lee el color por muestra (selector 2,
  índice = muestra), le suma al primer componente algo que dependa de la muestra y lo escribe en la misma muestra.
- La prueba exige: se traduce con 4 muestras y `--heap-index raw` y contiene escrituras de superficie; rechazo
  «per sample» si el acceso no es por muestra (selector 0 con índice variable).

## shared.ll: imageblock explícito sin parámetro de salto
- Kernel `k`: imageblock explícito (`air.imageblock_data_size` 8, un campo `half4`), buffer 0 de escritura `half4*` y
  la posición en el threadgroup.
- Cada hilo obtiene con `air.imageblock_data` (coordenadas, color 0, muestra 0) su celda, escribe una constante
  `half4`, hace una barrera de threadgroup (`air.wg.barrier`), lee la celda (0,0) y la copia al buffer.
- La prueba exige, con `--local-size 8,8,1`: reflexión con la memoria compartida `nvmtl.imageblock` de 8192 bytes,
  global de 2048 enteros en addrspace 3, dos accesos con el índice limitado a 1023, ningún resto de
  `air.imageblock_data`; con `--info-local --link-auto` estado correcto; y rechazo que mencione
  `air.imageblock_data_size` si el metadato no lo trae.
