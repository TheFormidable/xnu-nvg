# Puerta que compara la tabla (Tahoe 25G450 + Sequoia 24H241): por dónde va

Anotado el 27-dic. Todavía no hay código de la puerta nueva.

## Primer paquete (puerta actual, ya listo)

- `build/tahoe2-usb` en `~/xnu-nvg-work/tahoe-25G450`, commit a1d54dcca. No lleva 06996cb.
- Instalar: `~/xnu-nvg-work/tahoe-25G450/tools/reinicio.sh instalar tahoe2 reinicio37`
- Volver atrás: el mismo comando con `vuelta` al final.
- Pantalla negra o panic: apagar, arrancar el disco interno sin USB (F12), enchufar el USB y
  ejecutar la vuelta atrás. Si no arranca: añadir `nvga=0` a boot-args en el config.plist del USB.
- Ese worktree no se toca ni se recompila: de él salen el paquete y los scripts de instalar.

## Objetivo

La puerta carga si la familia que arranca coincide con la tabla compilada (clases, tamaños,
ranuras y desplazamientos). Si difiere, rechaza y dice qué. Lo que no se pueda verificar no se
adivina. 24H241 se comporta igual que ahora, con prueba de host. Sin boot-args nuevos.

## Hoy

`kernel/accel/kext/nvga_gate.cpp`, `NVGAccelerator::probe`: después de `nvgak::layout_allows`
rechaza si `kern.osversion` no es `NVGA_IOFAM_BUILD` (`nvga_build_matches`).

## Diseño previsto

1. Clases, superclases y tamaños: ya lo hace `kext/nvga_layout.{h,cpp}`.
2. Vtables: comparar las ranuras heredadas de nuestras subclases con las direcciones de los
   símbolos exportados de la familia, con una ranura de calibración. Las privadas no tienen nombre.
   En 26 la lectura actual de las vtables de la familia devuelve 0 ranuras (causa sin ver).
3. Desplazamientos crudos: por cada uno, un testigo (función exportada de Apple + bytes de la
   instrucción que lo usa), comprobado en el arranque.
4. Si una comprobación no se puede hacer: cargar solo en la build propia de la tabla.
5. Prueba de host (`host/test_nvga_layout.cpp`): incluir un campo movido con el mismo tamaño.
6. Mismo criterio en `tools/xnvg comprobar` y en el instalador.

## Desplazamientos que necesitan testigo

- `nvga_cache.cpp`: RES_WORDS 0x30, RES_NWORDS 0xac, RES_TYPE 0x14, RES_CACHE 0xe0,
  RES_MEMORY 0x88, CACHE_SURF 0x10, CACHE_CTX 0x20, CACHE_PLANE 0x54, IOS_SHARED 0x178, MEM_FLAGS
- `nvga_event.cpp`: EM_STAMP_TABLE 0x28
- `nvga_surf.cpp`: IOLock +0x88
- `nvga_wsurf.cpp`: +0x14, WSURF_PRIVATE_MODE 0x11b0, WSURF_BUFFERS 0x11c0 (13)
- `nvga_present_pipe.cpp`: res+0xc8, txn+0x38, txn+0x48, t+0x10, t+0x18, PS_TXN_BYTES 0x1b8
- `NVGAccelerator.cpp` (70-72): p+0x44/0x46/0x47
- `nvga_fam_fbreg.cpp`: DM_FB_COUNT_OFF 0x108, DM_PIPES_OFF 0x88, PIPE_FB_OFF 0x98
- `nvga_agdc.cpp`: tamaño de AppleGraphicsDeviceControl 0x110 (visto 272 en 25G450)

## Herramientas

- `kernel/accel/tools/kc_vtables.py` (`KC(ruta).entry_symbols(bundle)`); usar `python3 -I`.
- IOAcceleratorFamily2 está en `SystemKernelExtensions.kc` (4169 símbolos). IOSurface no está
  ahí: falta buscarlo en la Boot KC.
- `llvm-objdump --start-address` sobre la KC no imprime instrucciones: extraer los bytes de la
  función y desensamblarlos aparte.

## Candidato (después de la puerta)

NVGA por build (25G450 y 24H241) con instalador que elige; incluye reinicio38 y 06996cb;
shaders del sistema de las dos builds; pruebas de host; un solo comando de instalar y otro de
volver; comprobación corta tras reiniciar. Sequoia no se puede probar en esta Mac (no hay
instalación): solo CI y host.
