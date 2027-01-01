# `shader/nvvm_graphics/air2nvvm/src/imageblock.cpp`

Escrita desde `test_imageblock.sh`, los fixtures, nuestro commit 3c3c0bf8 y la salida del programa anterior usado como
caja negra, sin abrir el fichero.

Un imageblock explícito de kernel es el arreglo de threadgroup `nvmtl.imageblock`. Celda (x, y) = y·paso + x, con tope
`celdas − 1`; paso = ancho del threadgroup × N; N = múltiplo del tamaño del threadgroup en las coordenadas (`tid` 1,
`k·tptg + tid` k_max+1, máximo 32). Celdas = min(1024·N², 16384 / bytes de celda), al menos 1.
`get_imageblock_width/height` = tamaño del threadgroup. Se rechaza: producto de dos valores que dependen del hilo o de
uno de ellos por algo sin cota, dirección de celda guardada en memoria o usada fuera de load/store/GEP/select/phi, y
falta de `air.imageblock_data_size`.

`air.write_imageblock_slice_to_texture_2d[_array]` (`texture.write(slice, [region,] coord)`) se abre en dos bucles en
el hilo que la pide: lee el miembro de cada celda de la región y lo escribe con `air.write_texture_2d`. Sin región, el
bloque entero. La región se cuenta desde la celda (0, 0), sea cual sea la celda de la que salió la dirección: un slice es
ese miembro en todo el imageblock. Los componentes que el miembro no tiene valen 0, 0, 1. Lo usan los desenfoques de
QuartzCore en 26 (3) y 27 (33).

Igual salida que antes en los dos fixtures y en las formas `k·tptg + tid`. Distinta solo en formas que antes se
rechazaban (contador que no empieza en 0 o salta de 2 en 2, ahora aceptadas) o rebuscadas.

**Por comprobar en la tarjeta:** sonda `mpslanczos`.
