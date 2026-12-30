# `kernel/accel/kext/nvga_layout.cpp`

Escrita desde `nvga_layout.h`, sus usos en `nvga_gate.cpp` y las tablas de `kext/gen`, sin abrir la anterior.

Una vez por arranque: registro de clases (`getMetaClassWithName`: tamaño y base de cada fila), vtables y símbolos por
enlace (`__asm__`), sin sumandos en datos (el +2 se hace en código), y `nvga_layout_decide`. Publica `nvga-layout` y
`nvga-layout-vtables` en el dispositivo PCI y deja una línea en el registro. `layout_unproven` solo devuelve nulo si
todo se comparó y están todos los testigos y tamaños de `gen/witness_*.h`.

**Por comprobar en la tarjeta:** `ioreg` muestra `nvga-layout` «ok: …» y el acelerador se adjunta; en un macOS que no
sea el de la tabla, el registro no dice «no se ha podido comprobar».
