# Ruta display pipe: por qué CoreDisplay dice "plane with no gamma"

> Registro de investigación (17-dic). La gamma se validó después en NVGA 0.6.49.

Hecho el 2026-12-17 en el K1 (24H241), sin sudo y sin pruebas de GPU. El desensamblado sale de
`dyld_info -disassemble` sobre la dyld shared cache (direcciones sin deslizar) y está en `dis/`.

## Conclusión

La gamma por plano **no** sale de `IOAccelDisplayPipeCapabilities` ni de IOFramebuffer. IOPresentment la
pide a **AGDC** (nuestro `NVGADeviceControl`) con el comando **0x711, tipo de capacidad 2 (gamma)**. NVGA solo
contesta a 0x711 cuando el tipo es 0x10 (plane scaler) y rechaza todo lo demás (`kernel/accel/kext/nvga_agdc.cpp`,
`nvga-agdc-last-refused` = 1809/1811). Sin entradas de gamma, el plano de CoreDisplay se queda sin gamma.

Además, en NVIDIA CoreDisplay usa por defecto la gamma de IOPresentment: `useIOP_gamma_onNVIDIA` vale 1
(byte leído en proceso, `dis/leer-byte-cache.c`). Así que tampoco va por IOFramebuffer, y `gamma-commits`
se queda en 0.

## Cadena de llamadas

1. CoreDisplay `IOPCapabilities::GammaChannelTableEntryCountAndType()`
   (`dis/CoreDisplay-GammaChannelTableEntryCountAndType.s`): caps→pipe(+0xb0)→planes[0](+0x90). Si el número de
   entradas de gamma del plano (+0x88) es 0, registra "plane with no gamma". Si no, recorre las entradas (0x38 bytes)
   buscando el tipo (entrada+0x10) y el tamaño (entrada+0x30):
   tipo 0x200/0x2000 → 16 bits, 0x100/0x1000 → 12, 0x80/0x800 → 10, 0x40/0x10/0x400/0x8 → 8.
   Si no encuentra ninguno, registra "no 3-channel gamma table support".
2. Esa estructura sale de `IOPresentmentCopyCapabilities` → `IOPresentmentCapabilitiesStructureFromDictionary`
   (IOPresentment.framework), clave del plano `kIOPresentmentGammaArray`.
3. `IOPresentmentCapabilitiesDisplayPipe::IOPresentmentCreatePlaneDictionary(pipe, plane)` llama a
   `IOPresentmentCreateGammaDictionary(pipe, plane)` (`dis/IOPresentment-DP-CreateGammaDictionary.s`). Este recorre
   el bloque AGDC de gamma guardado en `this+0x1dac` y añade una entrada por cada una cuya máscara tenga el bit
   `1<<plane`.
4. El bloque se llena en `IOPresentmentCapabilities::__GatherAGDCDisplayPipelineCapabilities`
   (`dis/IOPresentment-GatherAGDCDisplayPipelineCapabilities.s`) con
   `IOConnectCallStructMethod(agdc, 0x711, in=out=0x196c bytes)`. Entrada: `{index = fb, type = 2, count = 8}`.
   Si el comando falla, no hay gamma. Si count > 8, se recorta a 8.

## Lo que hace falta: respuesta de AGDC a 0x711 con tipo 2

`struct nvga_agdc_caps { u32 index, type, count; u8 entry[8][0x32c]; }` (0x196c bytes, como ya está en nvga_agdc.cpp)

Campos de cada entrada que lee IOPresentment (desplazamiento dentro de `entry[i]`):

| offset | tipo | clave de IOPresentment | notas |
|---|---|---|---|
| 0x00 | u32 | flags (`IOPresentmentSetFlagsForDictionary`) | se aplica `& 0x803fffff` |
| 0x04 | u64 | máscara de planos | bit n = plano n; plano 0 → 1 |
| 0x0c | float | kIOPresentmentNonAtomicApplicationPeriod | |
| 0x10 | u32 | kIOPresentmentType (AGDCGammaType) | se queda con el bit más bajo puesto: 1,2,4,8,0x10..0x2000 |
| 0x14 | u32 (u8 útil) | kIOPresentmentFixedFormat | |
| 0x18 | s64 | kIOPresentmentConfigurationID | |
| 0x20 | float | kIOPresentmentMinimumValue | p. ej. 0.0 |
| 0x24 | float | kIOPresentmentMaximumValue | p. ej. 1.0 |
| 0x28 | s64 | kIOPresentmentMaximumSize | número de entradas de la tabla (CoreDisplay lo usa como tamaño) |

Propuesta mínima: `count = 1`, máscara 1 (plano 0), tipo 0x200 (16 bits; o 0x80 para 10 bits, 0x40 para 8 bits),
MaximumSize = 256 o 1024, min 0.0 y max 1.0. Hay que confirmar con la fuente de la referencia qué tipo y tamaño acepta
`setPlaneGamma`/`DisplayPipePlaneGammaTable` del lado del kext (`IOAccelDisplayPlaneGammaTable`).
Seguramente también hará falta implementar la transacción de gamma en NVGADisplayPipe.

## Puerta del display pipe (lo que ya publicamos)

`IOAccelDisplayPipeCopyCapabilities` (IOAccelerator.framework) llama al user client del pipe con el selector 2
(salida XML de hasta 16 KB) → `IOCFUnserialize`. `IOPresentmentCreateForRegistryID` solo comprueba ahí dos números > 0
(DisplayPipeSupported y TransactionsSupported); ese diccionario no lleva gamma. No desensamblé el
`copyCapabilities` del kernel (IOAcceleratorFamily2 solo está dentro de la KC): para la gamma no importa.

## Alternativa sin AGDC (solo diagnóstico, no aplicada)

`useIOPresentmentGammaOnNVIDIA = false` en las preferencias de CoreDisplay (`GetBoolCFPreference`) debería devolver a
NVIDIA a la gamma de IOFramebuffer (`NVGFramebuffer::setGammaTable`). No he escrito ninguna preferencia.

## Datos de este arranque

- `kern-bootargs.txt`, `ioreg-NVGFramebuffer-gamma.txt` (gamma-commits = 0, gamma-fails = 0),
  `ioreg-NVGAccelerator-pipe-gamma.txt`, `ioreg-NVGADeviceControl.txt` (nvga-agdc-last-refused),
  `ioreg-IOAccelDisplayPipe.txt` (vacío: esa clase no está en el registro).
- `cd-gamma-strings.txt`: cadenas de CoreDisplay que contienen "gamma".
