# Gamma dentro de las transacciones del display pipe (24H241)

Hecho el 2026-12-17, solo lectura (sin sudo ni GPU).

**Binario:** no hay KDK. Saqué IOAcceleratorFamily2 de `/System/Library/KernelCollections/SystemKernelExtensions.kc`
(sha256 ad52d32857cefb2d…, la misma KC que `gen/iofam2_24H241.h`, versión 487.4.4; el Info.plist de /S/L/E dice 485.2).
El script es `dis/kc_extraer_entrada.py`: copia la KC y pone la cabecera de la entrada fileset al principio, y así
`otool -tV` y `nm -m` funcionan. Los símbolos de gamma están en `dis/iaf2-nm-gamma.txt` y el desensamblado en
`dis/iaf2-gamma.s`. Las partes de usuario están en `dis/IOAccelerator-*.s` y `dis/IOPresentment-DP-*.s`.

## Camino

CoreDisplay `IOPTransaction::Submit` → `IOPresentmentSetPipeGammaTable` → IOPresentment
`DisplayPipeTransactionSetPipePostGammaTable` → IOAccelerator.framework `IOAccelDisplayPipeTransactionSetPipePostGammaTable`
→ `IOConnectCallStructMethod(pipe UC, sel 7)` → `IOAccelDisplayPipeUserClient2::s_transaction_set_pipe_postgamma_table`
→ `transactionSetPipePostGammaTable` (con lock_busy) → `IOAccelDisplayPipe::transaction_set_pipe_postgamma_table`
(busca la transacción abierta por ID) → `IOAccelDisplayPipeTransaction2::set_pipe_postgamma_table` → `IOAccelDisplayPipeGammaTable2::withGammaTableData`.

Selectores del user client del pipe: 5 = gamma de plano, 6 = pre-gamma del pipe, 7 = post-gamma del pipe (2 = copyCapabilities).
CoreDisplay solo llama a `IOPresentmentSetPipeGammaTable`, que es la **post-gamma del pipe**. La gamma de plano
existe, pero CoreDisplay no la llama directamente.

## (a) Dónde está en IOAccelDisplayPipeTransaction2

Las tablas no están en el objeto de 0x1b8, sino en un bloque al que apunta **`txn+0x38`**:

| tabla | puntero (IOAccelDisplayPipeGammaTable2*) | bit de cambio en `txn+0x48` |
|---|---|---|
| pre-gamma del pipe | `[txn+0x38] + 0x00` | 0x20 |
| post-gamma del pipe | `[txn+0x38] + 0x08` | 0x80 |
| gamma del plano p (p ≤ 1) | `[txn+0x38] + 0x40 + p*0x70` | `4 << p` (p > 1 → 0xe00002c2) |

Al poner una tabla nueva se libera la anterior (`release`, vtable+0x28). `txn+0x54` es el ID de transacción.

## (b) IOAccelDisplayPipeGammaTable2 (OSObject, 0x20 bytes)

- `+0x10`: puntero a un **búfer del kernel** (malloc propio, no IOMemoryDescriptor) con una copia de los datos
- `+0x18`: tamaño de ese búfer = `0x10 + count*16`

Datos (`IOAccelDisplayPipeGammaTableData`):

| offset | campo |
|---|---|
| +0x00 | u32 count (≤ 0x20000) |
| +0x04 | u32 sin usar (el usuario no lo rellena) |
| +0x08 | float min |
| +0x0c | float max |
| +0x10 + i*16 | float r, float g, float b, u32 0 |

Siempre son **3 canales float32**. No lleva "bits" ni tipo: la tabla es de valores en [min, max].

## (c) Validación del user client

`s_transaction_set_*_gamma_table`: la entrada va en línea (`structureInput`) o, si es grande, en un descriptor
(`structureInputDescriptor`, que se mapea con `map(0x1000)`). Argumentos (`IOAccelDisplayPipeGammaTableArgs`):
`+0 u32 transactionID, +4 u32 plane (solo para la de plano), +8 GammaTableData`.
Comprobaciones: tamaño ≥ 0x18, `count ≤ 0x20000` y tamaño ≥ `0x18 + count*16`. Si falla, devuelve 0xe00002c2;
si el mapeo falla, 0xe00002c8. Sin transacción abierta devuelve 0xe00002e2 y sin pipe 0xe00002d9.
**No se compara con el MaximumSize ni con el tipo de AGDC**: eso solo lo usa CoreDisplay para decidir el tamaño
de la tabla que genera.

## (d) Accesores exportados (para performTransaction de NVGA)

```
__ZNK30IOAccelDisplayPipeTransaction221getPipePostGammaTableEv    IOAccelDisplayPipeTransaction2::getPipePostGammaTable() const
__ZNK30IOAccelDisplayPipeTransaction220getPipePreGammaTableEv     ::getPipePreGammaTable() const
__ZNK30IOAccelDisplayPipeTransaction218getPlaneGammaTableEj       ::getPlaneGammaTable(unsigned) const
__ZNK30IOAccelDisplayPipeTransaction222getPipePostCSCGammaVIDEv   ::getPipePostCSCGammaVID() const
__ZNK29IOAccelDisplayPipeGammaTable213getTableCountEv             IOAccelDisplayPipeGammaTable2::getTableCount() const
__ZNK29IOAccelDisplayPipeGammaTable213getTableEntryEjPfS0_S0_     ::getTableEntry(unsigned, float*, float*, float*) const
__ZNK29IOAccelDisplayPipeGammaTable216getTableMinValueEv          ::getTableMinValue() const
__ZNK29IOAccelDisplayPipeGammaTable216getTableMaxValueEv          ::getTableMaxValue() const
__ZNK18IOAccelDisplayPipe28getCurrentPipePostGammaTableEv         IOAccelDisplayPipe::getCurrentPipePostGammaTable() const
__ZNK18IOAccelDisplayPipe27getCurrentPipePreGammaTableEv          ::getCurrentPipePreGammaTable() const
__ZNK18IOAccelDisplayPipe25getCurrentPlaneGammaTableEj            ::getCurrentPlaneGammaTable(unsigned) const
```

`getCurrent*` devuelve la tabla que ya se ha aplicado al pipe (se guarda con `set_current_*`).
En `performTransaction`: si `txn+0x48 & 0x80`, leer `getPipePostGammaTable()`, recorrer `getTableEntry` y convertir
los valores de [min, max] a la LUT de NVGFramebuffer (por ejemplo 1024×u16). Para no depender de los desplazamientos,
mejor usar los accesores.

## (4) Formato que genera el lado de usuario

IOPresentment ya trabaja con floats: el bloque de `sIOPresentmentGamma` (count en +0x4, min en +0xc, max en +0x10 y
entradas de 16 bytes desde +0x10 con r, g y b en +4, +8 y +0xc) se copia a tres arrays y llama a `IOAccelDisplayPipeTransactionSetPipePostGammaTable(pipe, min, max, r[], g[], b[], count)`.
IOAccelerator.framework los intercala como `{r, g, b, 0}`. Cuántas entradas hay (N) lo decide CoreDisplay a partir
de `kIOPresentmentMaximumSize` y del tipo de la entrada de gamma de AGDC (ver NOTAS.md), con un límite de 0x20000.
