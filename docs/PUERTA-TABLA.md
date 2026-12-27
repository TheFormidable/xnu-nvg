# Puerta que compara la tabla (Tahoe 25G450 + Sequoia 24H241): por dónde va

Anotado el 27-dic.

## Primer paquete (puerta actual, ya listo)

- `build/tahoe2-usb` en `~/xnu-nvg-work/tahoe-25G450`, commit a1d54dcca. No lleva 06996cb.
- Instalar: `~/xnu-nvg-work/tahoe-25G450/tools/reinicio.sh instalar tahoe2 reinicio37`
- Volver atrás: el mismo comando con `vuelta` al final.
- Pantalla negra o panic: apagar, arrancar el disco interno sin USB (F12), enchufar el USB y
  ejecutar la vuelta atrás. Si no arranca: añadir `nvga=0` a boot-args en el config.plist del USB.
- Ese worktree no se toca ni se recompila: de él salen el paquete y los scripts de instalar.

## La puerta nueva (en el código del candidato, sin probar arrancada)

- Compara con el núcleo que arranca: clases, superclases y tamaños; cada ranura exportada de las
  vtables de la familia contra la dirección del símbolo de la tabla (IOService de calibración); y
  cada desplazamiento crudo mediante un testigo.
- Testigos: `interop/witness-offsets.json` (31, en 29 funciones); `tools/gen_witness.py` saca los
  bytes de la KC de la build y escribe `kext/gen/witness_<build>.h`.
- En la build de la tabla carga como antes, salvo que una ranura o una longitud difiera. En otra
  build solo carga si todo se ha comprobado; si no, dice qué falta. Sin boot-args nuevos.
- La lectura de las vtables de la familia nunca funcionaba (0 ranuras también en 24H241): la
  colección auxiliar pierde el `+16` de un puntero en datos hacia otra colección. Se suma en código y
  `tools/check_data_addends.py` rechaza en la compilación cualquier otro puntero así.
- Un solo NVGA para los dos sistemas: capa 24H241 con los testigos de 25G450 (tablas iguales ranura a
  ranura). En Sequoia es su build; en Tahoe se comprueba entero.
- No se puede comprobar en esta Mac: 24H241 (no hay núcleo de Sequoia aquí). El número de tuberías de
  pantalla (16) no tiene testigo propio: la tabla (+0x88) acaba justo en el contador (+0x108).

## Herramientas

- `kernel/accel/tools/kc_vtables.py` (`KC(ruta).entry_symbols(bundle)`); usar `python3 -I`.
- IOAcceleratorFamily2 está en `SystemKernelExtensions.kc` (4169 símbolos). IOSurface no está
  ahí: falta buscarlo en la Boot KC.
- `llvm-objdump --start-address` sobre la KC no imprime instrucciones: extraer los bytes de la
  función y desensamblarlos aparte.

## Candidato

NVGA por build (25G450 y 24H241) con instalador que elige; incluye reinicio38 y 06996cb;
shaders del sistema de las dos builds; pruebas de host; un solo comando de instalar y otro de
volver; comprobación corta tras reiniciar. Sequoia no se puede probar en esta Mac (no hay
instalación): solo CI y host.
