# `shader/nvvm_graphics/air2nvvm/src/tile_function.cpp`

Quien escribe no abre ese fichero, su historial (`module.cpp` antes del 1-ene) ni la referencia. Puede leer `common.h`,
los demás `src/*.cpp`, `test_tile.sh`, `fixtures/tile/` y la especificación de Metal.

**Interfaz.** `void lowerTileFunction(Module &M, const std::string &entry, unsigned tw, unsigned th, unsigned samples,
bool optional)`, en `a2n`. La llama `translate.cpp` antes de todo lo demás. Errores con `fail(clase, texto)`.

**Qué hace.** Vulkan no tiene memoria de tile. Cada función de tile se ejecuta como kernel, un threadgroup por tile de
`tw`x`th`, y los colores del pase llegan como texturas de lectura y escritura.

**Entrada.** El kernel `entry` (o el único, si viene vacío) de `air.kernel`, con un argumento `air.imageblock` implícito,
y llamadas AIR de leer y guardar en el imageblock implícito. Las formas exactas están en los fixtures: al leer, color,
coordenada, frecuencia y muestra; al guardar, el valor va delante.

**Salida.** El mismo kernel, con el mismo nombre y atributos, sin el argumento del imageblock. Detrás de los argumentos
que quedan: una textura por cada color usado, de menor a mayor, y la posición del threadgroup (`uint2`). Los metadatos
de argumentos quedan numerados de acuerdo con eso. La textura del color n va en la posición `kTileTextureBase + n` y es
`texture2d` (o `texture2d_ms` si `samples` > 1) de `half` o `float`, `read_write`.
- El píxel de un acceso es la posición del threadgroup por el tamaño del tile más la coordenada.
- Leer menos de cuatro componentes toma los primeros; guardar menos pone los demás a cero.
- Con varias muestras, el acceso usa la muestra pedida. La consulta del número de muestras pasa a ser `samples`.

**Se rechaza, con un mensaje que diga la causa:** imageblock explícito (`explicit`), índice de color calculado
(`computed`), frecuencia distinta de por muestra con `samples` > 1 (`per sample`), tipos que no sean `half` o `float`,
un color usado con los dos tipos, color 8 o mayor, consultas de ancho y alto, accesos desde otra función, el imageblock
usado como objeto y una función sin ningún acceso. Entre comillas de código, lo que busca `test_tile.sh`.

**`optional`.** Solo reflexión: si no hay una única entrada con imageblock implícito, vuelve sin cambiar nada.

**Pruebas.** `test_tile.sh` pasa con el fichero viejo y debe pasar con el nuevo. En la tarjeta: sonda de tile, «sin
validar» hasta el paquete.

**Hecho (1-ene).** Escrito sin abrir el fichero, el historial de `module.cpp` ni la referencia. No consta que quien lo
escribió hubiera leído antes esa parte de `module.cpp`, pero el registro completo de su trabajo anterior ya no existe. El
programa anterior se usó solo como caja negra: en 20 variantes de los fixtures (1 a 8 muestras, 1 a 4 componentes, otras
coordenadas y colores, `--info-local`) la salida optimizada hace lo mismo, y rechaza las mismas entradas con otras
palabras. Cambia el nombre de las texturas en la reflexión (`tile_color<n>`); nada del repositorio lo busca.
