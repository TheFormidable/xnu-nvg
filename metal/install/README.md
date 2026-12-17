# NVGMetal, paquete 8: instalación

Instala `NVGMetal.bundle` en `/Library/GPUBundles` como un bundle autocontenido, y deja siempre un camino de vuelta.
Sin esto no hay F3 (apps con `nvga_ctl metal on`) ni F4 (WindowServer): Metal carga el plugin desde
`MetalPluginName = ../../../Library/GPUBundles/NVGMetal`, que publica NVGAccelerator.

## Qué hay en el bundle instalado

`build_macos.sh` deja un bundle de desarrollo cuyo `Contents/MacOS/libnvg_vulkan.dylib` apunta al runtime local del
checkout (`build/libnvg_vulkan.dylib`). WindowServer y apps sandboxed no deben depender de enlaces del árbol de trabajo.
`make_bundle.sh` copia todo dentro:

| Ruta | Qué es | Quién la busca ahí |
|---|---|---|
| `Contents/MacOS/NVGMetal` | el frontal | Metal (`CFBundleExecutable`) |
| `Contents/MacOS/libnvg_vulkan.dylib` | la fachada del runtime | NGI: junto a NVGMetal (`nvg_ngi.c` `facade_path`) |
| `Contents/MacOS/libnvg_{abi,tls,nvml}.dylib` | runtimes puente, NVML propio | la fachada, por `@loader_path` (`nvg_loader.c` `load`) |
| `Contents/MacOS/nvg-closure-<drv>.manifest`, `nvg-optional-*.manifest` | manifiestos revisados del enlace | la fachada, junto a sí misma (`locate`) |
| `Contents/vendor-local/<drv>/` | el cierre ELF de NVIDIA | la fachada: `../vendor-local/<drv>` (`locate`) |
| `Contents/Resources/` | templates, dp-templates, compute-layout, graphics-layout | el frontal (sin los layouts rechaza cómputo y render) |
| `Contents/Resources/probe-claims.txt` | solo variante de validación: claims pendientes que responden YES | `NVGMTLCaps.m` |
| `Contents/Resources/nvgmetal-install.txt` | de dónde salió cada parte y sus SHA-256 | quien lea un bundle instalado |

Comprobaciones (`nvgmetal_bundle.sh` `nvgb_verify`, las mismas en `make_bundle.sh`, `check`, `install` y `status`):
- No hay ningún enlace simbólico.
- `Info.plist` tiene `NVGMetal` y `NVGMTLDevice`.
- Están la fachada y sus puentes.
- Cada manifiesto cuadra con su línea `END`, y cada módulo que nombra está en `vendor-local/<drv>` con ese SHA-256 (lo mismo que comprueba el cargador).
- `otool -L` de cada Mach-O solo nombra `/usr/lib`, `/System` o hermanos por `@loader_path`.
- Están `compute-layout/{rules,layout}.txt` y `graphics-layout/{rules,vertex,fragment}.txt`.
- Si hay `probe-claims.txt`, solo tiene ids.
- `codesign --verify --strict` pasa.

## Uso en el Mac

```
metal/frontal/build_macos.sh OUT                     # como siempre (solo CPU)
metal/install/make_bundle.sh OUT                     # OUT/install/NVGMetal.bundle, sin root
metal/install/nvgmetal_install.sh check OUT/install/NVGMetal.bundle
sudo metal/install/nvgmetal_install.sh install OUT/install/NVGMetal.bundle     # Isaac, vía coordinador
metal/install/nvgmetal_install.sh status
sudo metal/install/nvgmetal_install.sh uninstall
sudo metal/install/nvgmetal_install.sh restore [BACKUP]
```

`make_bundle.sh OUT RUNTIME_DIR` toma la fachada de otra carpeta. Si no se indica, usa la carpeta real del enlace del
bundle de desarrollo.

## Instalación de validación (D7, K1)

`make_bundle.sh --validation OUT [RUNTIME_DIR]` deja `OUT/install-validation/NVGMetal.bundle`: el mismo bundle más
`Contents/Resources/probe-claims.txt` con los ids de `probe-claims-validation.txt` (lo fija P6, `README-caps.md`:
`FAMILY_COMMON1 FAMILY_COMMON2 ICB ICB_GPU FAMILY_COMMON3 BC FAMILY_MAC2`). Así WindowServer, que nadie lanza a mano,
ve Mac2/Common en el K1; el log del dispositivo dice "NOT validated" por proceso. Un id que la tabla no tiene, o uno OFF,
se rechaza al empaquetar. La instalación normal nunca lleva ese fichero. `check`, `status` y el registro
`nvgmetal-install.txt` dicen la variante y el hash de los dos layouts.

`nvgmetal_install.sh ws [BUNDLE]` (sin root) comprueba lo que hará Metal.framework en WindowServer:
1. `MetalPluginName` `../../../Library/GPUBundles/NVGMetal`, resuelto desde `/System/Library/Extensions`, da
   `/Library/GPUBundles/NVGMetal.bundle`;
2. el bundle pasa `nvgb_verify`, `nm -U` encuentra `_OBJC_CLASS_$_NVGMTLDevice` y `lipo` da `x86_64`;
3. las carpetas del camino son accesibles para `_windowserver`;
4. lo que publica `NVGAccelerator` en ioreg (`MetalPluginName`, `MetalPluginClassName`): nada da `NVGMETAL_WS READY`
   (falta `sudo nvga_ctl metal on`), lo esperado da `NVGMETAL_WS PASS` (lo carga en el próximo relogin), otro valor
   (p. ej. el plugin de la referencia) da `FAIL`.

Vuelta atrás si WindowServer sale en negro: `sudo nvga_ctl metal off` (quita las tres propiedades), luego
`sudo metal/install/nvgmetal_install.sh restore` (o el `restore.sh` de la copia que imprimió `install`) y relogin.

## El camino de vuelta

- **Nada se borra.** Lo que sale de `/Library/GPUBundles` va a
  `/Library/Application Support/xnu-nvg/nvgmetal-backups/<hora UTC>/`. Cada copia lleva:
  - `state` (`bundle` o `absent`);
  - el bundle que había;
  - `tools/`, con este script y la biblioteca;
  - `restore.sh`, que funciona sin checkout: `sudo "<backup>/restore.sh"`.

  `LAST` apunta a la más reciente.
- **`install`:**
  1. Copia con `ditto` a `/Library/GPUBundles/.NVGMetal.bundle.new` y lo pone `root:wheel`, sin escritura para otros.
  2. Comprueba la copia y que es idéntica al origen.
  3. Mueve lo instalado a la copia de seguridad y la nueva en su sitio con dos `mv` en el mismo volumen.

  Si el segundo `mv` falla, lo anterior vuelve a su sitio. Un bundle que no pasa la comprobación se rechaza antes de tocar nada.
- **`restore`** primero guarda lo que haya, así que también se puede deshacer, y deja la copia restaurada intacta.
- **No toca:**
  - WindowServer, ni `MetalPluginName` (eso es `nvga_ctl metal on`, de NVGAccelerator);
  - kexts, NVRAM, ni otros bundles (`NVMTLDriver.bundle` de la referencia sigue igual).

  Un proceso que ya cargó NVGMetal sigue con la copia que tiene mapeada; los procesos nuevos cargan la nueva.

## Pruebas

`metal/install/test_install.sh` (y `metal/core/test_pkg_install.sh`, que lo llama desde `test_core.sh` y la CI) corre en el
host Linux, sin root, con `otool` y `codesign` sustituidos por shims.
Cubre:
- empaquetado desde un enlace a otro enlace;
- un fichero enlazado dentro del cierre;
- ocho rechazos: SHA, módulo que falta, enlace, dependencia fuera del sistema, puente que falta, digest del manifiesto, plist y sello;
- `check`;
- `install` sobre nada y sobre otro bundle;
- `restore` de la última copia, de una concreta y a «nada»;
- `uninstall`;
- el `restore.sh` de una copia;
- un bundle roto rechazado sin cambios;
- que el bundle de la referencia queda intacto y que no se borra ninguna copia;
- D7: layouts en Resources y su rechazo, variante de validación (ids, claim desconocido u OFF rechazado), `ws` sin
  publicar (READY), publicado (PASS), plugin de la referencia publicado, clase y arquitectura equivocadas (FAIL), y restore de la
  variante.

En el Mac, la prueba real sin root es `make_bundle.sh` más `check` sobre una compilación. Primera vez (05-dic, 779247b
sobre c1b5b4a): `NVGMETAL_PACK PASS` y `NVGMETAL_CHECK PASS`, 1,6 GB (el cierre entero, `32/` incluido), ningún enlace,
`codesign` válido y `otool` solo del sistema. La carpeta del cierre en el Mac es privada (`drwx------`): `make_bundle.sh`
deja el bundle legible por todos y `nvgb_verify` lo exige.

## Lo que queda por ver en la tarjeta

- WindowServer es un proceso con hardened runtime. Cargar un bundle con firma ad hoc y mapear el cierre ELF como
  ejecutable (el cargador en proceso) depende de la política de firma de este sistema (AMFI, SIP). En MetalTest ya funciona
  porque no tiene hardened runtime. Para WindowServer hay que medirlo en F4, y no se anuncia hasta entonces.
- El cargador aloja el cierre como root solo en procesos de plataforma de Apple (`native/nvg_root.h`, B6: loginwindow).
  WindowServer corre como `_windowserver`. Cualquier otro proceso root recibe el rechazo con su motivo.
