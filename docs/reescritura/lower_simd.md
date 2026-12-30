# `shader/nvvm_graphics/air2nvvm/src/lower_simd.cpp`

Escrita desde `lower.h`, quienes lo llaman, el mensaje de nuestro commit 50e2a276, los fixtures, la especificación de
Metal (funciones `simd_*` y `quad_*`) y la salida del programa anterior usado como caja negra, sin abrir el fichero.

- `vote`/`ballot`: `llvm.nvvm.vote`; el ballot es el modo 3.
- `shfl`: `llvm.nvvm.shfl.*` por elemento de 32 bits (vectores elemento a elemento, 64 bits como dos, menores de 32
  extendidos). Máscara 31 (warp) o `0x1c1f` (quad); las funciones `up`/`down` salen del grupo sin cambiar de carril.
- `reduce`: bucle sobre los carriles activos (`cttz`); con warp completo, `i32` sin prefijo usa `llvm.nvvm.redux`
  tras `syncwarp` (suma, mínimo, máximo, or y xor). Prefijo exclusivo solo para suma y producto.
- `shuffle_and_fill`: desplaza dentro del bloque `modulus` (acotado al ancho) y rellena con el segundo valor.
- `agxMatmad` (`llvm.agx2.{f16,f32}matmad{4x4,8x8}`): `a·b + c` con dos elementos por carril. El elemento (fila, col)
  es la componente `col & 1` del carril cuyos bits son: col[1], fila[0], fila[1], col[2], fila[2]. Otro `llvm.agx*` se
  rechaza con su nombre.

**Cambio de conducta (corrección):** `quad_is_first`, `quad_broadcast_first` y `quad_active_threads_mask` miran los 4
hilos del quad, como dice Metal; antes miraban el warp entero.

Comprobado sin tarjeta, ejecutando la salida nueva y la anterior en un warp simulado de 32 carriles (40 tandas, llenas
y parciales): 151 de 154 casos dan lo mismo; los 3 distintos son los tres `quad_*` de arriba. Los rechazos no cambian.

**Por comprobar en la tarjeta:** sondas de SIMD y los 15 casos de Winograd (matmad).
