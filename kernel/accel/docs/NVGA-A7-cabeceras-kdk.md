<!-- SPDX-License-Identifier: Apache-2.0 -->
# NVGA fase A7: las cabeceras de la familia desde los Kernel Debug Kits

> **Nota (22-dic-2026):** Documento de diseño de principios de diciembre: explica por qué está hecho así, pero sus frases sobre lo que falta o no se ha probado ya no valen. El estado actual está en el [README](../../../README.md) y lo que falta en [PENDIENTES](../../../docs/PENDIENTES.md).

Estado: generadas y comprobadas en la nube para 25G342 (macOS 26.7.3) y 24G517 (macOS 15.7.4). No se ha probado
nada en un Mac con macOS 15.

## 1. Resumen

A2 sacaba la tabla de interoperabilidad (`interop/iofam2-25G342.json`) de los kernel collections (KC) del Mac. A7
obtiene la misma tabla de los Kernel Debug Kits (KDK) públicos de Apple. Para eso no hace falta ningún Mac, y así se
puede hacer para cualquier build que tenga KDK.

- **25G342: el KDK y el KC dicen lo mismo.** Coinciden las 24 clases, las 5881 ranuras (nombre, si es pura, si está
  exportada, a qué método equivale la ranura pura y dónde se vio), las superclases, los 61 tamaños, las 632
  superclases de familia y drivers, los 37 métodos privados y las 6 raíces. `compare_tables.py --strict` da 0
  diferencias. La cabecera generada desde la tabla del KDK es idéntica, byte a byte, a `kext/gen/iofam2_25G342.h`,
  salvo la línea 3, que dice de dónde sale.
- **macOS 15.7.4 (24G517) y 26.7.3 (25G342) tienen el mismo ABI en la capa de NVGA.** También coinciden en toda la
  familia: las 125 vtables, los 2970 símbolos exportados, los 538 importados y todos los tamaños. Las raíces del
  kernel coinciden en vtables y en campos. Lo único que cambia es el código: 190 funciones tienen otra longitud.
  `kext/gen/iofam2_24G517.h` solo difiere de la de 25G342 en las cadenas de build (§7).
- **DWARF.** El KDK trae dSYM del kernel y de IOGraphicsFamily, pero **no de IOAcceleratorFamily2** ni de los drivers
  de GPU. Hay layout de campos para las raíces (OSMetaClassBase, OSObject, IORegistryEntry, IOService, IOUserClient e
  IOAccelerator), pero no para las clases IOAccel\*: de ellas solo se conoce el tamaño, como antes, salvo los tres
  campos que A8 necesita, que salen de su código (§12). El DWARF de las raíces confirma sus vtables ranura a ranura y
  los 26 tipos de retorno de `ROOT_RET` que declara. Además, permite comparar el SDK con el kernel real (§6).

## 2. Sala limpia

Las únicas fuentes son estas:

- los binarios de Apple de los KDK;
- el SDK público MacOSX11.3.sdk (Kernel.framework);
- el código de xnu-nvg.

No se ha leído nada del driver de referencia (ni `iofam/`, ni `re/`, ni el árbol `theformidable`). `iofam_contract.py
--compare` lee las cabeceras de la referencia como oráculo, y en A7 no se ha usado.

Las descargas se tratan como datos no fiables:

- cada una va a su propia carpeta nueva;
- nada de lo que traen se ejecuta;
- en particular, los `.py` que trae cada dSYM (`Contents/Resources/Python`) no se tocan;
- los scripts que las leen son del repositorio y se ejecutan con `python3 -I`.

En git no entra ningún binario de Apple. Solo entran las tablas, con nombres de símbolo, tamaños y hashes, igual
que la de A2.

## 3. Qué trae cada KDK

Espejo público: `https://github.com/dortania/KdkSupportPkg/releases/download/<build>/Kernel_Debug_Kit_<versión>_build_<build>.dmg`.

| | 24G517 (15.7.4) | 25G342 (26.7.3) |
|---|---|---|
| dmg | 924 749 967 B | 1 181 028 172 B |
| SHA-256 del dmg | `ecdaee639a8a57a5776e7b9216373ec84906fc399fe94538375ac5e2d06c9ef2` | `219f27c7e039b6ab3426496e0d5852d55a31d00b3d3984d855cba04377c5dba0` |
| IOAcceleratorFamily2 | 485, x86_64 kext bundle, sin strip | 487.4.4, x86_64 kext bundle, sin strip |
| SHA-256 de la familia | `9fa2cbc1…0f40` | `da76e6bc…358f` |
| kernel (release) | `ce7ce6f0…5bc4` | `a91aad0d…be53` |
| IOGraphicsFamily | 599 (`5807f23a…e491`) | 600 (`c7d8c95a…485d`) |
| KPI (System.kext/PlugIns/IOKit) | 24.6.0 | 25.6.0 |

Las dos builds tienen el mismo contenido:

- **Formato.** Un dmg HFS+ que contiene `KernelDebugKit.pkg`. Es un xar con dos componentes: `KDK.pkg` (payload
  pbzx con cpio) y `KDK_SDK.pkg`.
- **`System/Library/Kernels`.** El kernel x86_64 (`kernel`, MH_EXECUTE con tabla de símbolos completa: 23 794
  símbolos definidos), sus variantes development y kasan, los kernels arm64e de cada SoC y sus dSYM. Está
  `kernel.dSYM` (DWARF del kernel x86_64).
- **`System/Library/Extensions`.** Los kexts de la build, sin strip:
  - 672 en 15.7.4 y 718 en 26.7.3;
  - IOAcceleratorFamily2 (26.7.3) tiene 4169 símbolos definidos y 538 indefinidos, con relocalizaciones clásicas:
    12 743 externas y 2260 locales;
  - entre ellos están los drivers de GPU: AMDRadeonX4000/5000/6000, AppleIntelICLGraphics, AppleIntelKBLGraphics y
    AppleParavirtGPU (este último universal);
  - IOGraphicsFamily e IOPCIFamily son universales x86_64 + arm64e;
  - están `System.kext/PlugIns`, con los conjuntos de símbolos KPI (BSDKernel, IOKit, Libkern, Mach, Unsupported y
    Private).
- **dSYM de kexts.** Hay 19 en 15.7.4 y 18 en 26.7.3, entre ellos IOGraphicsFamily, IOPCIFamily, IOHIDFamily,
  IOStorageFamily e IONetworkingFamily. **No hay dSYM de IOAcceleratorFamily2, de IOSurface ni de ningún driver de
  GPU.** En el DWARF de IOGraphicsFamily solo aparecen `IOAccelerator` (0x88, sin miembros propios) e
  `IOAccelerationUserClient`.
- **Lo que no trae.**
  - `KernelCollections` solo tiene manifiestos `.plist`, ningún KC.
  - `KDK_SDK.pkg` solo trae cabeceras de plataforma (sptm, CodeSignature, TrustCache) y bibliotecas arm64. No trae
    las cabeceras de IOKit.

## 4. Método

`tools/kdk_fetch.sh BUILD WORKDIR` hace todo el proceso:

1. Descarga el dmg y comprueba su SHA-256.
2. Abre el HFS+ y el xar con 7z.
3. Decodifica el pbzx con `tools/kdk_pbzx.py`, que solo usa lzma y gzip de la biblioteca estándar.
4. Desempaqueta el cpio.
5. Ejecuta `kdk_contract.py` y los dos generadores de cabeceras.

En 24G517 el proceso completo, repetido desde cero en una carpeta nueva, reproduce la tabla y las dos cabeceras byte
a byte.

### 4.1 Vtables de un binario sin enlazar (`tools/kdk_macho.py`)

Un kext del KDK todavía no está dentro de un KC. Por eso sus vtables no llevan punteros encadenados (formato 11, como
en `kc_vtables.py`), sino que cada palabra es una de estas dos cosas:

- **una relocalización externa**, cuyo símbolo es el nombre. Así aparecen los métodos del kernel y
  `___cxa_pure_virtual`;
- **un puntero local** (rebasado por una relocalización local), que se resuelve con la tabla de símbolos propia, que
  está completa.

Las direcciones de las relocalizaciones cuentan desde el primer segmento (`__TEXT`). Un kext bundle no es
split-seg, así que no se aplica la regla de dyld para x86_64 (que cuenta desde el primer segmento escribible). En el
kernel las vtables son punteros absolutos.

### 4.2 La tabla (`tools/kdk_contract.py`)

Usa los mismos algoritmos que `iofam_contract.py`, y comparte con él las listas `BASES`, `INTERMEDIATE`, `ROOTS` y
`ROOT_SUPER`:

- **Tamaño de cada clase.** Es el `mov ecx, imm32 ; call` del constructor de su MetaClass.
- **Superclase.** Es el `gMetaClass` que ese constructor carga en `rdx`. En un kext es un `mov rdx, [rip+GOT]`, y la
  entrada GOT lleva una relocalización externa.
- **Exportado.** Un símbolo está exportado si tiene `N_EXT`.
- **Nombre de las ranuras puras.** Sale de las subclases de la familia y de los drivers de GPU que trae el KDK.
- **Raíces.** Salen del kernel y de IOGraphicsFamily.

La salida tiene el esquema de A2, ampliado de forma compatible: los consumidores de la tabla de A2 la leen sin
cambios, y `gen_family_headers.py` solo ha cambiado en la línea de procedencia (§8). Las claves nuevas son:

- `source: "kdk"`, `kdk_dmg`, `kdk_dmg_sha256`, `family_version` y `binaries` (SHA-256 de cada binario leído);
- por cada raíz, a partir del DWARF:
  - `dwarf_size`;
  - `fields`: cada miembro con nombre, tipo, offset y acceso (y, en los bit-fields, bit de inicio y anchura); las
    bases aparecen como `<base>`;
  - `virtuals`: para cada ranura, el nombre enlazado (linkage) y el tipo de retorno, según `DW_AT_vtable_elem_location`.

El DWARF se lee con `llvm-dwarfdump --name=<Clase> -c`.

### 4.3 Comprobaciones cruzadas del DWARF

- **Virtuales.** De los virtuales que el DWARF da a las raíces, 312 están en la misma ranura que el símbolo de la
  vtable. Las excepciones son las esperadas:
  - el destructor: el DWARF da D4 y la vtable D1 (6 casos en 26.7.3; en 15.7.4 el DWARF no da nombre de enlace al
    destructor);
  - las 9 puras de OSMetaClassBase: el DWARF da su nombre;
  - la ranura 12 de OSMetaClassBase: el binario la sigue llamando `_RESERVEDOSMetaClassBase3` y el DWARF ya la llama
    `Dispatch(IORPC)`. Es justo lo que el generador ya suponía para los stubs de host.
- **Tamaños.** El tamaño DWARF de cada raíz es igual al de su MetaClass.
- **`ROOT_RET`.** `gen_family_headers.py` comprueba los tipos de retorno de `ROOT_RET` contra el DWARF cuando la tabla
  lo trae, y aborta si alguno no coincide. Coinciden los 26 que las raíces declaran.

## 5. 25G342: KDK frente a KC

`compare_tables.py interop/iofam2-25G342.json interop/iofam2-25G342-kdk.json --strict` da **0 diferencias, ni
siquiera informativas**. Coinciden:

- clases, `super_chain`, `kind`, tamaños y `link_symbols`;
- en cada ranura: nombre, pura, exportada, `owner`, `impl_method`, `impl_symbol` e `impl_seen_in`;
- las raíces: tamaño, superclase, número de ranuras y nombre de cada una. El KC ya las nombraba todas, así que nadie
  usa `seen_as`;
- `sizes_all`, `supers` y `private_slot_methods`.

Conclusión: el KDK de una build basta para generar la capa de esa build, y la procedencia no cambia el resultado.
`kext/host_check.sh` lo comprueba en cada ejecución. La cabecera de 25G342 sigue generándose desde la tabla del KC,
que es la del Mac real: así `kext/gen/iofam2_25G342.h` no cambia.

## 6. Campos de las raíces y el SDK

`kext/gen/iofam2_<build>_fields.h` contiene estas macros:

- `NVGA_IOFAM_ROOT_SIZES`;
- `NVGA_IOFAM_FIELD_ROWS(X)`, que da para cada miembro: clase, nombre, offset, bit de inicio y anchura en los
  bit-fields, acceso y tipo;
- un `NVGA_IOFAM_OFF_<Clase>_<miembro>` por cada miembro que no es bit-field.

Son solo constantes y compilan en C y en C++. Las de las raíces sirven de referencia y alimentan
`check_fields_sdk.py`. Al final van los campos de IOAcceleratorFamily2 sacados de su código (§12), que
`nvga_fam_fbreg.cpp` incluye. Las de 24G517 y 25G342 solo difieren en la procedencia.

`tools/check_fields_sdk.py TABLE --sdk MacOSX11.3.sdk` calcula con clang (`-fdump-record-layouts`) el layout que da el
SDK a cada raíz y lo compara por nombre con el del DWARF. Resultado, igual en las dos builds: **PASS**.

- **Tamaños.** Los de las cinco raíces coinciden: 0x8, 0x10, 0x28, 0x88 y 0xd8.
- **Miembros.** Todos los miembros que el SDK nombra están donde los pone el kernel: `retainCount`; los tres de
  IORegistryEntry; 12 de IOService; `reserved` de IOUserClient.
- **Solo en el kernel.**
  - IOService: `__resv1`, `__machPortHoldDestroy` y `__resv2`.
  - IOUserClient: entre 0x90 y 0xd8 el kernel declara públicos `mappings`, `sharedInstance`, `closed`, `__ipcFinal`,
    los bit-fields `defaultLocking*`/`opened`, `__ipc`, `owners`, `lock` (IORWLock en línea) y `filterLock`.
- **El hueco de IOUserClient en el SDK.** El SDK 11.3 cubre esos bytes con `void *__reserved[9]`. Para el kext esos
  campos son opacos, y debe seguir siendo así: el SDK no los puede nombrar.

## 7. Diferencias entre macOS 15 y macOS 26

| | 24G517 (15.7.4) | 25G342 (26.7.3) |
|---|---|---|
| IOAcceleratorFamily2 | 485 | 487.4.4 |
| Clases de la capa, superclases, ranuras, tamaños | = | = |
| Vtables de toda la familia (125) | = | = |
| Exportados / importados de la familia | 2970 / 538 | 2970 / 538 (los mismos) |
| Raíces: vtables (17/35/127/266/300/266) y campos | = | = |
| `__text` de la familia | 0x57a8e | 0x574a0 |
| Funciones con otra longitud | 190 | |
| Funciones solo en 15 | 69: casi todas son trozos `.cold.N` (división caliente/frío) y `waiting_for_fEnabled_after_displayModeChange` (estática) | 0 |

`compare_tables.py interop/iofam2-25G342-kdk.json interop/iofam2-24G517.json --strict` da 0 diferencias. Las dos
cabeceras generadas solo se distinguen en la procedencia, en `NVGA_IOFAM_BUILD` y en el texto de los
`static_assert`. El ABI que ve NVGA está congelado entre 15.7.4 y 26.7.3 en x86_64. Lo que sí cambia es el
comportamiento interno de la familia: 190 funciones han cambiado de longitud. Entre ellas está la espera de
`fEnabled` tras un cambio de modo de pantalla, que en 26 ya no aparece como función propia.

**Importaciones del kext en 15.** `tools/kdk_kpi.py` comprueba los símbolos que importan los objetos de NVGA. Se
probaron los 6 C++ y los 2 C que compilan sin el árbol de NVIDIA, compilados en modo SDK. Cada símbolo debe
exportarlo la build a un kext de terceros, a través de los conjuntos KPI de `System.kext/PlugIns` o de los `N_EXT`
de las cuatro familias de `OSBundleLibraries`. Resultado en las dos builds, para 967 símbolos:

| Origen | Símbolos |
|---|---|
| kpi.IOKit | 290 |
| kpi.Libkern | 87 |
| kpi.Mach | 8 |
| kpi.BSDKernel | 2 |
| IOAcceleratorFamily2 | 544 |
| IOSurface | 16 |
| IOPCIFamily | 1 |

Ninguno es exclusivo de `kpi.Private`. Los que no resuelve ninguna de estas fuentes son de dos tipos:

- símbolos que definen los objetos no compilados aquí: `nvga_rm.c`, `nvga_ce.c` y `nvga_present.cpp`;
- `___cxa_atexit`/`___dso_handle`. Los emite el clang 18 de Ubuntu para los destructores globales de
  `NVGAccelerator.cpp` y `nvga_surf.cpp`. Apple clang no los emite: el lote del Mac pasa `check_kpi.py`, cuya lista no
  los incluye.

## 8. Qué implica para soportar macOS 15

1. **Capa C++: ya sirve.** `kext/gen/iofam2_24G517.h` pasa la sonda de `check_vtable_obj.py`. Las 17 bases coinciden
   ranura a ranura. Como el contenido es el de 25G342, también vale el resultado del kext (las 14 clases NVGA, PASS
   en modo host y en modo SDK). El test de host de la guardia A6 (`host/test_nvga_layout.cpp`) pasa también con las
   filas de 24G517.
2. **La puerta 3 de `nvga_gate.cpp` lo impide hoy.** Exige `kern.osversion == NVGA_IOFAM_BUILD`, y `nvga_env.h`
   incluye `gen/iofam2_25G342.h` directamente. Hay dos salidas, y ninguna se ha implementado (A7 no toca el kext):
   - **(a) Un kext por build.** Se elige la cabecera al compilar.
   - **(b) Una lista de builds aceptadas.** Se añade, por ejemplo, `NVGA_IOFAM_BUILDS "24G517" "25G342"` con las builds
     cuya tabla es idéntica según `compare_tables.py --strict`, y la guardia A6 sigue midiendo los tamaños en
     ejecución. Esta es la opción recomendada: una tabla idéntica ya está demostrada, y una build nueva solo entra si
     la comparación sale limpia.
3. **Comportamiento: hay que probarlo en un Mac con 15.** Lo que A3–A5 dan por hecho de la familia (cambio de modo,
   page-on/off, caché de dispositivo de IOSurface, transacciones de display pipe) solo se ha visto en 26.7.3. El ABI es
   el mismo, pero 190 funciones han cambiado.
4. **Lo que A7 no cubre:**
   - las importaciones de `nvga_rm.c`, `nvga_ce.c` y `nvga_present.cpp` (necesitan open-gpu-kernel-modules 620.70.06);
   - NVGRM/XnuNvgRM (K1) en 15;
   - el lado de usuario (plugin Metal, WindowServer), que no viene en el KDK;
   - las vtables de IOSurface: solo se comprueba que sus símbolos existen.
5. **Ranuras puras sin nombre.** Las ranuras 327 y 333 de IOAccelLegacySurface siguen sin nombre en las dos builds:
   ningún driver de Apple deriva de esa clase. Están en A2 §5.

## 9. Reproducir

```sh
# la tabla y las cabeceras de una build (WORKDIR nuevo; necesita curl, 7z, cpio, python3, c++filt, llvm-dwarfdump)
kernel/accel/tools/kdk_fetch.sh 24G517 /tmp/kdk-24G517
# comparar dos tablas (KC frente a KDK, o dos builds)
python3 -I kernel/accel/tools/compare_tables.py kernel/accel/interop/iofam2-25G342.json \
    kernel/accel/interop/iofam2-25G342-kdk.json --strict
# campos de las raíces frente al SDK (MacOSX11.3.sdk: Kernel.framework y los usr/include/Availability*.h a los que
# enlaza)
python3 -I kernel/accel/tools/check_fields_sdk.py kernel/accel/interop/iofam2-24G517.json --sdk <MacOSX11.3.sdk>
# la sonda en modo SDK desde Linux
python3 -I kernel/accel/tools/check_vtable_obj.py kernel/accel/interop/iofam2-24G517.json \
    kernel/accel/kext/gen/iofam2_24G517.h --sdk <MacOSX11.3.sdk> \
    --cflags "-target x86_64-apple-macos11 -Wno-overriding-option"
# importaciones del kext frente a una build (objetos compilados en modo SDK)
python3 -I kernel/accel/tools/kdk_kpi.py <WORKDIR>/KDK obj/*.o
```

Builds del espejo:

- **Confirmadas** (HTTP 200): 25G342 (26.7.3), 24G517 (15.7.4), 24G419 (15.7.3) y 24G84 (15.6).
- **Sin KDK en el espejo** (404): 24G222, 24G231, 24G325, 24G312, 24G617, 24G624 y los tags 24H\* probados.

Se eligió 24G517 por ser la 15.x más reciente que se encontró.

SDK usado en la nube: `MacOSX11.3.sdk.tar.xz` del espejo público phracker/MacOSX-SDKs, SHA-256
`cd4f08a75577145b8f05245a2975f7c81401d75e9535dcffbb879ee1deefcbf4`. El lote del Mac (A2 §9) usa el SDK 26.5.

## 10. Pruebas (en la nube, 2026-12-05)

- **`kext/host_check.sh`: PASS.**
  - La cabecera de 25G342 sigue igual.
  - La sonda (17 bases) y el kext (14 clases) pasan en modo host.
  - Pasos nuevos de A7:
    - KC frente a KDK sin diferencias;
    - `iofam2_24G517.h` y las dos cabeceras de campos están al día;
    - las cabeceras de campos compilan en C y en C++, y ningún offset supera el tamaño de su clase;
    - la sonda de 24G517 pasa.
- **`host/run_host.sh`: PASS**, sin cambios.
- **Modo SDK (MacOSX11.3.sdk, clang 18, `-target x86_64-apple-macos11`):**
  - las sondas de 25G342 y 24G517 dan PASS;
  - `NVGAccelerator.cpp`, `nvga_gate.cpp`, `nvga_surf.cpp`, `nvga_wsurf.cpp`, `nvga_layout.cpp` y `nvga_cache.cpp`
    compilan con `-Wall -Werror`;
  - las 14 clases NVGA de `NVGAccelerator.o` dan PASS frente a las tablas de 25G342 y de 24G517;
  - `check_fields_sdk.py` da PASS en las dos builds.
- **`kdk_kpi.py`:** ningún símbolo falta ni es solo privado en 24G517 ni en 25G342, salvo lo explicado en §7.

## 11. Ficheros

- `tools/kdk_fetch.sh`: descarga, comprobación y desempaquetado.
- `tools/kdk_pbzx.py`: decodificador del payload pbzx.
- `tools/kdk_macho.py`: lectura de vtables de un binario sin enlazar.
- `tools/kdk_contract.py`: la tabla desde un KDK.
- `tools/compare_tables.py`: comparación de dos tablas.
- `tools/gen_fields_header.py`: genera la cabecera de campos.
- `tools/check_fields_sdk.py`: compara los campos con el SDK.
- `tools/kdk_kpi.py`: comprobación de importaciones contra una build.
- `tools/iofam_fields_asm.py`: campos de IOAcceleratorFamily2 desde su código (§12).
- `tools/gen_family_headers.py`: cambia la línea de procedencia (KC o KDK) y añade la comprobación de `ROOT_RET`
  contra el DWARF. Su salida para la tabla del KC no cambia.
- `interop/iofam2-24G517.json` e `interop/iofam2-25G342-kdk.json`.
- `kext/gen/iofam2_24G517.h`, `kext/gen/iofam2_24G517_fields.h` y `kext/gen/iofam2_25G342_fields.h`.
- `kext/host_check.sh`: pasos de A7.

## 12. Campos de IOAcceleratorFamily2 desde su código (A8 H7)

Sin dSYM de la familia, sus clases solo tienen tamaño y vtable. El registro tardío de framebuffers de A8
(`nvga_fam_fbreg.cpp`, NVGA-A8 §11, hueco H7) necesita tres campos suyos. `tools/iofam_fields_asm.py` los saca del
código máquina de la familia, que en el KDK viene sin strip (cada método tiene su símbolo):

| Campo (nombre de NVGA) | Qué es | Macros de `kext/gen/iofam2_<build>_fields.h` |
|---|---|---|
| `IOAccelDisplayMachine.framebuffer_count` | `uint32_t`, lo que devuelve `getFramebufferCount()` | `NVGA_IOFAM_DM_FB_COUNT_OFF` |
| `IOAccelDisplayMachine.display_pipes` | `IOAccelDisplayPipe *[N]`, la tabla de pipes por índice de framebuffer | `NVGA_IOFAM_DM_PIPES_OFF`, `NVGA_IOFAM_DM_PIPES_N` |
| `IOAccelDisplayPipe.framebuffer` | `IOFramebuffer *`, el framebuffer que maneja el pipe | `NVGA_IOFAM_PIPE_FB_OFF` |

### 12.1 Método

1. **Desensamblado.** `llvm-objdump -d --x86-asm-syntax=intel` del binario del KDK. Antes se comprueba que su SHA-256
   es el que la tabla (`binaries`) registra para esa build. Nada del KDK se ejecuta.
2. **Qué hace cada método con `this`.** Un recorrido lineal de cada método sigue los registros: `rdi` es `this` al
   entrar (y los argumentos, `rsi`, `rdx`, `rcx`…); las copias `mov reg, reg` lo propagan; una llamada borra los
   registros volátiles. Así se ve cada acceso a `[this + d]` y `[this + 8*i + d]` (tamaño, lectura, escritura,
   incremento, comparación), qué valor se pasa como `this` a cada llamada y qué ranura de vtable llama una llamada
   virtual. La ranura se nombra con la tabla de la build (por ejemplo, `call [rax + 0x908]` sobre el acelerador es la
   ranura 289 de IOGraphicsAccelerator2, `createDisplayPipe`).
3. **Reglas.** Cada campo necesita al menos dos funciones independientes que lo usen de forma coherente:
   - **cuenta:** `getFramebufferCount` es exactamente `mov eax, dword ptr [this + X]; ret`; en `found_framebuffer`
     ese dword es el índice donde se guarda el pipe nuevo y se incrementa después; y es el límite (`cmp i, cuenta`) de
     los recorridos de la tabla en `display_mode_will_change`/`did_change`, `found_framebuffer` (de las dos clases)…;
   - **tabla de pipes:** `found_framebuffer` guarda en `[this + 8*cuenta + P]` el resultado de `createDisplayPipe`
     del acelerador (el que `IOAccelDisplayMachine::init(IOGraphicsAccelerator2 *)` guarda en `[this + 0x128]`), y
     busca el framebuffer con `IOAccelDisplayPipe::getFramebuffer(tabla[i])`; los demás métodos llaman sobre
     `tabla[i]` ranuras que la vtable de IOAccelDisplayPipe nombra (`displayModeWillChange`, `displayModeDidChange`,
     `framebuffer_will_power_off`, `framebuffer_did_power_on`, `framebuffer_terminated`);
   - **longitud de la tabla:** `found_framebuffer` no compara con una constante, sino con un dword de la configuración
     del acelerador (`[acelerador + 0xcb0]`, que `IOGraphicsAccelerator2::initializeConfigStructure` pone a 1), así
     que la longitud sale del layout, por dos vías que tienen que coincidir: (a) en los 39 métodos de
     IOAccelDisplayMachine e IOAccelLegacyDisplayMachine, ningún acceso a `this` cae entre el principio de la tabla y
     la cuenta, salvo los indexados de la propia tabla, y el primer campo después de la tabla es la cuenta; (b)
     IOAccelLegacyDisplayMachine copia la tabla entrada a entrada (`safeMetaCast` a IOAccelLegacyDisplayPipe) en una
     tabla suya que empieza en `sizeof(IOAccelDisplayMachine)` y llega, sin ningún otro campo, hasta
     `sizeof(IOAccelLegacyDisplayMachine)`;
   - **framebuffer del pipe:** `IOAccelDisplayPipe::getFramebuffer` es exactamente `mov rax, qword ptr [this + F];
     ret`; `IOAccelDisplayPipe::init(…, IOFramebuffer *, …)` guarda su argumento `IOFramebuffer *` (`rcx`) en
     `[this + F]`; y `found_framebuffer` compara `getFramebuffer(tabla[i])` con su argumento `IOFramebuffer *`.
4. **Límites.** Cada campo cae dentro de la parte propia de su clase (después de IOService, `0x88`, y dentro del
   tamaño de `sizes_all`); la cuenta y la tabla no se solapan, y ningún otro acceso de los métodos de IOAccelDisplayPipe
   cae dentro del puntero al framebuffer.

Si una regla no se cumple, la herramienta para y no escribe nada: el campo sigue desconocido. Se probó que falla
cambiando en una copia de la tabla el tamaño de IOAccelLegacyDisplayMachine (las dos longitudes dejan de coincidir) o
el de IOAccelDisplayMachine (la tabla espejo deja de empezar donde acaba la clase), y con el binario de otra build.

### 12.2 Salida

- **Tabla.** Una clave nueva, `family_fields`, al final de `interop/iofam2-25G342-kdk.json` y
  `interop/iofam2-24G517.json`: herramienta, binario y su SHA-256, y por campo clase, nombre, offset, tamaño, tipo,
  número de elementos y la evidencia (función, dirección, instrucción y uso). El resto de la tabla queda byte a byte
  igual: `compare_tables.py --strict` sigue dando 0 diferencias (KC frente a KDK y 25G342 frente a 24G517), y ahora
  también compara `family_fields` cuando las dos tablas lo tienen. La tabla del KC (`iofam2-25G342.json`) no cambia, y
  `kext/gen/iofam2_25G342.h` tampoco.
- **Cabecera.** `gen_fields_header.py` añade al final de `kext/gen/iofam2_<build>_fields.h` la macro
  `NVGA_IOFAM_FAMILY_FIELD_ROWS(X)` (clase, miembro, offset, tamaño, elementos, tamaño de la clase, tipo) y las cuatro
  macros de `nvga_fam_fbreg.cpp`; aborta si un campo no cabe en su clase.
- **`kdk_fetch.sh`** ejecuta la herramienta con `--write` tras `kdk_contract.py`. Repetido sobre los KDK ya extraídos,
  `kdk_contract.py` + `iofam_fields_asm.py --write` reproducen byte a byte las dos tablas del repositorio, y
  `gen_fields_header.py` las dos cabeceras.
- **`host_check.sh`** comprueba que las cabeceras de campos están al día (diff con la regenerada), que las cuatro
  macros existen en las dos builds y, compilando con la cabecera de vtables de cada build en modo host, que el tamaño
  de clase de cada fila es su `sizeof`, que cada campo está en la parte propia de su clase y que la tabla y la cuenta
  no se solapan.

### 12.3 Resultado

| Campo | 25G342 (487.4.4) | 24G517 (485) |
|---|---|---|
| `NVGA_IOFAM_DM_FB_COUNT_OFF` | `0x108` | `0x108` |
| `NVGA_IOFAM_DM_PIPES_OFF` | `0x88` | `0x88` |
| `NVGA_IOFAM_DM_PIPES_N` | 16 | 16 |
| `NVGA_IOFAM_PIPE_FB_OFF` | `0x98` | `0x98` |

Coinciden en las dos builds; solo cambian las direcciones de las funciones. La evidencia, dirección a dirección, está
en NVGA-A8 §11.9 y en `family_fields` de cada tabla.

### 12.4 Reproducir

```sh
python3 -I kernel/accel/tools/iofam_fields_asm.py \
    <KDK>/System/Library/Extensions/IOAcceleratorFamily2.kext/Contents/MacOS/IOAcceleratorFamily2 \
    kernel/accel/interop/iofam2-25G342-kdk.json            # imprime la evidencia y comprueba family_fields
#   ... --write                                             # la añade o la reemplaza
python3 -I kernel/accel/tools/gen_fields_header.py kernel/accel/interop/iofam2-25G342-kdk.json \
    kernel/accel/kext/gen/iofam2_25G342_fields.h
```

Necesita `llvm-objdump` (paquete `llvm`; se probó con LLVM 18).
