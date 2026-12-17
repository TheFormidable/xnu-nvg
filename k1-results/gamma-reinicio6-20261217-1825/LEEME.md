# Gamma por el display pipe, reinicio6 (NVGA 0.6.46), 2026-12-17

Resultado: FAIL parcial. La cadena llega hasta el kext, pero 14 de 15 tablas acaban en `gamma-pipe-bad`.
Solo se aplicó 1 (count 1024, gamma-commits 0→1, tras el DPMS de 20-fbr). Desaparece "plane with no gamma" (0 desde el arranque).

| contador | antes | después |
|---|---|---|
| gamma-commits / fails | 0 / 0 | 1 / 0 |
| gamma-pipe-seen / bad / applied / failed | 9 / 9 / 0 / 0 | 15 / 14 / 1 / 0 |
| nvga-agdc-calls / last-refused | 73 / 0x711 | 91 / 0x711 |

El 0x711 rechazado son los otros tipos de capacidad (CSC, linearización…): la gamma (tipo 2) ya se acepta.

## Causa probable de `bad` (desensamblado, sin GPU)
IOPresentment `IOPresentmentTransactionDisplayPipe::SetPipeGammaData` reserva el búfer de la tabla con malloc
y solo escribe +0 (0), +4 (count) y las entradas desde +0x14. **Nunca escribe min (+0xc) ni max (+0x10)**:
CoreDisplay sí pone min = 0.0 y max = 1.0 en su sIOPresentmentGamma (+0x18 y +0x1c), pero esos valores
solo pasan a la configuración (`SetPipeGammaConfigurationData`). Luego, `DisplayPipeTransactionSetPipePostGammaTable`
lee min y max del búfer sin inicializar y los envía al kernel. NVGA (`nvga_gamma_to_u16`) rechaza con span ≤ 0.
Con memoria nueva (a cero), min = max = 0 y la tabla sale `bad`; con basura que por suerte da span > 0, sale bien.
Propuesta: si min y max no son finitos o span ≤ 0, usar [0, 1], que es lo que NVGA anuncia por AGDC.
