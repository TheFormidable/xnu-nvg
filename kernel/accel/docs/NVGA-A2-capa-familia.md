# NVGA fase A2: la capa C++ de IOAcceleratorFamily2

> **Nota (22-dic-2026):** Documento de diseño de principios de diciembre: explica por qué está hecho así, pero sus frases sobre lo que falta o no se ha probado ya no valen. El estado actual está en el [README](../../../README.md) y lo que falta en [PENDIENTES](../../../docs/PENDIENTES.md).

Estado: generada y comprobada en la nube, y compilada y enlazada en el Mac (§9). Nada de esta fase funciona todavía: el
kext rechaza todo hasta A3.

## 1. Qué resuelve

IOAcceleratorFamily2 no tiene cabeceras públicas. Para que NVGAccelerator herede de sus clases, la vtable que compila
nuestro kext tiene que coincidir ranura por ranura con la que espera la familia instalada. Una sola ranura desplazada
hace que la familia llame al método equivocado. A2 genera esas declaraciones desde la tabla de la build
(`interop/iofam2-25G342.json`) y comprueba el resultado sobre el objeto compilado. No se usa a mano ningún layout.

## 2. Qué añade la tabla en A2 (`tools/iofam_contract.py`)

- **Superclase de cada clase.** Sale del constructor de su MetaClass: es la instrucción `lea|mov rdx, [rip+X]` que carga
  el `gMetaClass` de la superclase antes de llamar a `OSMetaClass::OSMetaClass`.
- **Clases intermedias y raíces.** La tabla incluye las vtables intermedias de la familia (IOAccelSurface,
  IOAccelContext2, IOAccelSubmitter2, IOAccelMemory, IOAccelEventMachine2, IOAccelDisplayMachine e
  IOAccelDisplayPipe). También incluye las raíces del kernel (OSMetaClassBase, OSObject, IORegistryEntry, IOService e
  IOUserClient) y la de IOGraphicsFamily (IOAccelerator), con su tamaño:
  - OSObject: 0x10.
  - IORegistryEntry: 0x28.
  - IOService: 0x88.
  - IOUserClient: 0xd8.
  - IOAccelerator: 0x88, sin ranuras propias.
- **Nombre de las ranuras puras.** Se toma de una subclase que las implementa, sea de la propia familia o de los
  drivers de Apple del mismo KC (AMDRadeonX4000/5000/6000, AppleIntel\*Graphics y AppleParavirtGPU). La ranura
  pertenece al ancestro más alto que ya la tiene, así que cualquier descendiente de ese ancestro vale. Resultado en
  25G342: **todas las puras tienen nombre salvo 2**, las ranuras 327 y 333 de IOAccelLegacySurface (§5).
- **Símbolos de enlace.** Para cada clase se comprueba que la familia exporta el constructor `C2EPK11OSMetaClass`, el
  destructor `D2Ev`, `gMetaClass` y `__ZTV`. Los exporta en todas.
- **Corrección de `kc_vtables.py`.** Las vtables del propio kernel en el KC de arranque son punteros absolutos, no
  punteros encadenados de formato 11. Antes se decodificaban mal y salían desplazadas 0x100000.

## 3. El generador (`tools/gen_family_headers.py` → `kext/gen/iofam2_25G342.h`)

- **Declaraciones por clase.** Cada clase declara, en orden de ranura, los virtuales que introduce y todas las
  sobrescrituras que hace la familia. Si faltara una sobrescritura, una ranura que NVGA no toca apuntaría al método del
  abuelo y no al de la familia. Las sobrescrituras llevan `override`, así que una firma mal escrita es un error de
  compilación y nunca una ranura nueva.
- **Tamaños.** Cada clase reserva su tamaño real con una cola opaca y lo fija con `static_assert`. En modo SDK también
  se comprueba con `static_assert` que el tamaño de las raíces del SDK coincide con el de la build.
- **Tipos de retorno.** El mangling de Itanium no registra el tipo de retorno. Los métodos de raíz que la familia
  sobrescribe (27) llevan el tipo de las cabeceras públicas de IOKit (`ROOT_RET`), y el compilador del SDK lo verifica.
  El resto devuelve `nvga_ret_t` (uint64_t). En x86_64 SysV un entero, un puntero, un bool o un void viajan en rax, así
  que es exacto para el ABI. Un float o un struct por valor no lo serían (riesgo 6, §6).
- **`NVGA_IOFAM_PURE_<Base>`.** Declara cada ranura todavía pura de la base, para que la clase NVGA las defina todas.
- **`NVGA_IOFAM_FORWARD_<Base>`.** Sobrescribe cada ranura cuyo símbolo de la familia no está exportado (D-A2) con
  `Base::método(...)`. Con `-fapple-kext` esa llamada cualificada lee la ranura de `__ZTV<Base>`, que sí está exportado,
  así que el símbolo privado nunca se referencia.
- **Modo nube.** Con `-DNVGA_HOST_STUBS=1` la cabecera declara también las raíces a partir de la misma tabla, y así se
  compila sin el SDK. En el Mac las raíces salen del Kernel.framework.

## 4. La comprobación (`tools/check_vtable_obj.py`, `kext/host_check.sh` en CI)

La herramienta lee las relocalizaciones Mach-O de `__ZTV<clase>` en el objeto compilado, sin desensamblar nada, y
compara cada ranura con el símbolo que la tabla da a la base en esa misma ranura. Las únicas diferencias admitidas son:

- el destructor y `getMetaClass` propios;
- los reenvíos de ranuras privadas;
- las puras implementadas;
- con `--obj`, las sobrescrituras de NVGA, que se listan.

También falla si el objeto referencia un símbolo de la familia que no está exportado.

- **Sonda:** una subclase vacía de cada una de las 14 bases. **PASS: las 14 coinciden en todas sus ranuras.**
  IOGraphicsAccelerator2 tiene 350 ranuras: 345 iguales, 2 de destructor y 3 reenviadas.
- **Kext:** las 10 clases NVGA. **PASS.** Ninguna pura queda abierta, ninguna referencia es privada, y las únicas
  sobrescrituras propias son `probe`, `start` y `stop` de NVGAccelerator.

`host_check.sh` comprueba además que `kext/gen/` está al día: regenera la cabecera y la compara con la que hay en el
repositorio.

## 5. Las dos ranuras puras sin nombre (IOAccelLegacySurface 327 y 333)

Ningún driver de Apple en 26.7.3 deriva de IOAccelLegacySurface. Por eso esas dos ranuras no tienen nombre posible en el
KC. Lo que se sabe:

- **327.** Se llama sobre `this` desde `IOAccelLegacySurface::submit_swap` y `submit_scanout_swap`, con 8 argumentos:
  - `rsi = this+0x10e8`;
  - `rdx`, `rcx` = dos recursos;
  - `r8 = this+0x1350`;
  - `r9d` = flags del swap;
  - en la pila: el índice del swap, `0` y un puntero de `this+0x1050[idx]+4`.

  No se mira el valor de retorno. Es el envío del swap (la presentación de la superficie de WindowServer), así que A5 lo
  implementa. La referencia lo llama `setSyncCommand`, pero es una conjetura suya que este análisis no confirma.
- **333.** Ninguna llamada directa en la familia. En A2 queda como marcador, que registra y devuelve 0.

El generador las declara como `nvga_unnamed_slot327/333(void*, void*, void*, void*, uint64_t × 4)`, que coincide con
los registros de la llamada observada. NVGA tiene que sobrescribirlas (son puras), y su nombre mangled es el de NVGA,
así que nunca tiene que enlazar con nada de la familia.

## 6. Riesgos nuevos (6 y 7 en §9 del diseño)

- **Riesgo 6 (tipo de retorno).** Si alguna ranura que NVGA implementa devolviera un float o un struct por valor (sret),
  `nvga_ret_t` rompería el ABI. Ninguna de las 45 lo parece: el oráculo de la referencia no tiene ninguno así, y las llamadas
  vistas usan rax. Antes de implementar cada una en A3–A5 se mira cómo usa el retorno quien la llama.
- **Riesgo 7 (SDK frente a KC).** Una raíz del SDK 26.5 podría declarar una ranura reservada con otro nombre. Por ejemplo,
  la ranura 12 de OSMetaClassBase es `Dispatch(IORPC)` y no `_RESERVEDOSMetaClassBase3`. La sonda en modo SDK lo
  detecta, porque compara los nombres exactos.

## 7. El kext (A2)

- `kext/NVGAccelerator.{h,cpp}` define 10 clases sobre la capa generada. Las fábricas devuelven objetos NVGA. GL, CL y
  vídeo se rechazan (D-A10). Las demás puras registran una vez y devuelven 0.
- `kext/nvga_gate.cpp` define `probe`, que solo acepta si se cumplen las tres condiciones:
  - el boot-arg `nvga=1`;
  - `kern.osversion` es igual a la build de la tabla;
  - XnuNvgRM está adjunto a la misma función PCI.

  Incluso entonces, en A2 `start()` lo registra y devuelve false.
- `kext/Info.plist.in` empareja la función de pantalla NVIDIA en la categoría IOAccelerator con IOProbeScore 3000.
  Depende de IOAcceleratorFamily2 2.0.0, IOGraphicsFamily, IOPCIFamily y los kpi. No lleva MetalPluginName hasta A6.
- `kext/build_kext.sh` (solo Mac) compila, enlaza, valida con `plutil`, lista los indefinidos, ejecuta `kextlibs` y
  repite las dos comprobaciones con las cabeceras reales del SDK.

## 8. Cómo se regenera para otra build de macOS

1. Lote A1 en el Mac: copiar los dos KC.
2. `iofam_contract.py BOOT SYSTEM BUILD interop/iofam2-BUILD.json --compare <reference accel>`.
3. `gen_family_headers.py` sobre la tabla nueva.
4. `host_check.sh`.
5. Lote A2 en el Mac.

El kext solo hace probe en la build cuya tabla compiló.

## 9. Lote del Mac (2026-12-04, commit 24c50f4, SDK 26.5, clang 21)

- **Primer intento (cc9a497).** Falló porque la rama del SDK no declaraba IOPCIDevice, IOFramebuffer, IORangeAllocator
  ni IOSurface. Ahora se declaran como `class` en los dos modos.
- **Compilación y enlace.** 0 errores y 0 avisos con `-Wall -Werror`. El binario del kext tiene sha 1ee46eb0….
- **Comprobaciones con las cabeceras reales del SDK.** La sonda de las 14 bases y el objeto del kext dan **PASS con 0
  errores**, con los mismos recuentos que en la nube. Por ejemplo, NVGASurface tiene 334 ranuras: 322 iguales, 7
  implementadas, 2 reenviadas, 2 de destructor y 1 de `getMetaClass`.
- **Símbolos indefinidos.** El binario deja 753. Contrastados con las tablas de símbolos de los KC de 25G342, **los 753
  están definidos y exportados**:
  - 331 por el kernel;
  - 422 por IOAcceleratorFamily2;
  - ninguno es privado y ninguno falta.

  `kextlibs` no sirve en macOS 26 porque los binarios viven en los KC. Que cada símbolo del kernel pertenezca a los kpi
  declarados en `OSBundleLibraries` solo se confirma al cargar el kext, en A3.
- La puerta de A2 (§8 del diseño: 0 indefinidos privados) **se cumple**. Datos en `nvga-a2-mac2.tgz` (proyecto).
