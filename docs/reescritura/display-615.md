# kernel/display/patches/615-viewport-scaling.patch

## Para qué
Escritorios cuyo tamaño no es el del modo (HiDPI y DSR de NVGFramebuffer): la tarjeta debe escalar la imagen entera en
el escalador de la cabeza (head), no en la ventana de la capa principal.

## Dónde
`src/nvidia-modeset/kapi/src/nvkms-kapi.c` de open-gpu-kernel-modules (público, MIT), 620.85.02: la traducción de la
configuración KAPI a parámetros de NVKMS. NVIDIA ya escribe allí los dos campos que hay que cambiar:

- `sizeOut` de la capa principal, en la traducción de la capa principal (vale para flips y para cambios de modo).
- `viewPortSizeIn` de la cabeza, en la traducción del cambio de modo (hoy siempre el tamaño visible del modo).

## Comportamiento
«Escalado» = la capa principal tiene superficie y su tamaño de origen difiere del de destino en ancho o en alto.

| Caso | `sizeIn` de la capa | `sizeOut` de la capa | `viewPortSizeIn` (solo en cambio de modo) |
|---|---|---|---|
| Origen igual al destino | origen | destino (= origen) | visible del modo |
| Escalado | origen | **origen** (capa 1:1) | **origen** |
| Sin superficie | sin cambios | sin cambios | visible del modo |

- El cambio de `sizeOut` solo ocurre donde NVIDIA ya lo escribe (superficie con identificador de NVKMS distinto de 0).
- Un flip no lleva `viewPortSizeIn`: la cabeza conserva la del último cambio de modo.
- Nada más cambia: posición, recorte, capas superpuestas, cursor, color. Sin errores nuevos, estado ni cerrojos.
- Giro: NVGFramebuffer solo pide 0 y 180 grados (rechaza 90 y 270), así que no interviene.

## Quién lo usa
- `kernel/nvgfb/src/nvgfb_core.c`: origen = tamaño del escritorio, destino = tamaño visible del modo.
- `kernel/display/d0/build_nvkms_macho.sh` aplica el parche a una copia del fichero (el árbol de NVIDIA no se toca);
  `kernel/display/build_kext.sh` guarda su SHA-256 para saber si recompilar. Si el fichero nuevo cambia de nombre,
  actualizar los dos, `NOTICE`/`THIRD-PARTY.md` si lo citan y `test_viewport.sh` (toma `patches/*viewport*.patch`).

## Prueba (Linux, sin tarjeta)
```
bash kernel/display/d0/test_viewport.sh <árbol OGKM 620.85.02> /tmp/viewport
```
21 comprobaciones; pasan con el parche actual. Lo que solo se ve en la tarjeta (nitidez y que el monitor reciba su modo
nativo con `nvgfbhidpi=1` o un modo DSR) queda «sin validar» hasta el paquete.
