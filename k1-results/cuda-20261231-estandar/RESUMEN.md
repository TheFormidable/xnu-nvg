# CUDA en su sitio de siempre y los motores sin tocar, en cand14 (31-dic-2026, macOS 26.7.5, 620.85.02)

RTX 5050, paquete `cand14` (`1146d540`), con el cerrojo de la GPU y parada a 70 °C. CUDA instalada como la deja `xnvg cuda`, pero en una carpeta de pruebas en vez de `/usr/local`; las órdenes, las de [la guía](../../docs/OTROS-MOTORES.md), en el entorno de una Terminal recién abierta. Ningún Xid en toda la noche.

**Resultado: llama.cpp y Ollama, con el código de su autor sin tocar y solo su opción de CUDA, compilan y generan en la tarjeta. Una app firmada para repartirse fuera de la App Store también la usa. Una app aislada (*sandbox*) todavía no, y abrir CUDA tarda 1,5 s por programa: de las dos cosas se sabe la causa y está escrito el arreglo, que entra en los próximos paquetes.**

## 1. Motores originales

Qwen3.5-9B Q4_K_M, compilados en ese Mac con el `nvcc` de `tools/xnvg-cuda`.

| Motor | Compilar | En la tarjeta | Velocidad | Máxima |
|---|---|---|---|---|
| llama.cpp `b4db4ebf`, `-DGGML_CUDA=ON -DGGML_METAL=OFF` | 655 s | 33 de 33 capas, 4861 MiB | 54,32 t/s | 63 °C |
| El mismo con Metal dentro, y con el NVGMetal del próximo paquete | sin apuntar | 33 de 33 | 54,20 t/s | sin apuntar |
| Ollama `v0.40.25`, `-DGGML_CUDA=ON -DGGML_METAL=OFF` sobre su ajuste `darwin` | 11 min | 31 de 33: deja 1024 MiB libres | 39,7 y 39,5 t/s | 63 °C |

- El llama.cpp con Metal dentro se cierra al abrir con el NVGMetal de `cand14`. Con el arreglo `9b6e987e`, cargado solo para esa prueba, abre y ve la tarjeta dos veces (`CUDA0` y `MTL0`).
- La muestra de la guía compila y corre. Las pruebas del compilador y de `nvidia-smi`, también.
- La app de llama.cpp ya empaquetada (25-dic) sigue funcionando con las librerías nuevas.

## 2. Otros tipos de app

| App | Qué pasa |
|---|---|
| Firmada con *hardened runtime*, sin permisos especiales | Encuentra CUDA y usa la tarjeta, con el SIP que pide este driver |
| Aislada (*sandbox*), con las librerías dentro de ella | `cuInit` da 999: el RM se abre (por `NVGAccelerator`), pero macOS no la deja abrir `XnuNvgUVM`, que no cuelga de un acelerador. La misma app sin aislar funciona |
| Aislada, con las librerías en la carpeta de un usuario | No llega a cargarlas. De `/Library` sí puede leer, y ahí las deja `xnvg cuda` desde `40e6be63` |

## 3. Por qué abrir CUDA tarda 1,5 s

| Parte | Tiempo | Qué es |
|---|---|---|
| Nuestro cargador | 0,54 s | Prepara todas las librerías de Vulkan además de `libcuda` |
| `cuInit` | 0,80 s | Casi todo, en la primera vez que UVM registra la tarjeta. Con otro programa con CUDA abierta, 16 ms |
| El contexto | 0,11 s | |

Lo de `cuInit` son dos búsquedas de memoria en páginas de 2 MiB. Medido con `k1alloc` (tres horas después de arrancar, 1,8 GB libres): pedir 4 o 16 MiB en esas páginas tarda 0,37 s, duerme 24 000 veces y acaba en «no hay»; lo mismo en páginas de 4 KiB, 1,5 ms y ninguna espera. En un `cuInit` se ven 48 000 esperas, las de dos. Con el «no hay», el driver de NVIDIA sigue con páginas de 64 KiB, que es lo que usa hoy. El arreglo (`139a4caf`) contesta que no las hay sin buscarlas: **no validado en la tarjeta**, entra con el próximo paquete.

Lo del cargador, medido paso a paso el 1-ene, tres veces con cada uno (milisegundos):

| Paso | Hoy | Nuevo |
|---|---|---|
| Leer las cuatro piezas del driver, comprobar su suma y ponerlas en memoria | 223 a 287 | 107 |
| Las listas de 54 librerías opcionales | 82 a 86 | 2 |
| Arranque de NVIDIA (su Vulkan) | 76 a 106 | 64 |
| `libcuda` | 132 | 7 |
| Todo, con lo que no está en la tabla | 541 a 636 | 225 a 228 |
| RAM del programa | 313 MB | 33 MB |

El nuevo lee las piezas a la vez y las usa desde su archivo en vez de copiarlas. Un programa da con él lo mismo, y llama.cpp va igual: 54,33 t/s, y 54,35 con el de hoy en la misma prueba. Espera a que esté hecho el paquete `cand15`, para no entrar en él a última hora.

## 4. Copias entre el procesador y la tarjeta

Para comparar con el próximo paquete. 256 MiB, seis copias, la mejor y la media:

| Memoria del procesador | Hacia la tarjeta | Desde la tarjeta |
|---|---|---|
| Fija (`cuMemAllocHost`, pedirla: 41,6 ms) | 6,67 y 6,67 GB/s | 7,16 y 7,16 GB/s |
| Normal (`malloc`) | 6,65 y 6,62 GB/s | 7,14 y 7,06 GB/s |

## 5. Las librerías, copiadas al sistema (1-ene)

`40e6be63`, en la misma carpeta de pruebas. Pasar de la instalación de antes (un enlace a la carpeta de quien la compiló) a la nueva tarda 6 s, y repetir la orden, 1 s. La copia mide 4,9 GB y ocupa 3 MB más: APFS comparte lo que es igual. Un programa compilado con la instalación de antes y otro con la nueva dan lo mismo en la tarjeta.

## Qué no cubre

Instalar CUDA en `/usr/local` de ese Mac, Strata y PolyStrata generando con lo compilado así, y las apps de escritorio. Los registros en crudo no se han subido.
