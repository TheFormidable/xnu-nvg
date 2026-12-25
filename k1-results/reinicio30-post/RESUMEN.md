# reinicio30, comprobación tras el arranque (solo lectura)

Arranque 2026-12-25 12:04:03. Paquete 4fd2c2c4, base reinicio28. No escribí env.txt ni abrí apps.

| Comprobación | Resultado |
|---|---|
| Paquete cargado: 5 kexts por UUID, binarios de NVGMetal, NVGGL y vtplugin c756f497 | PASS |
| boot-args (nvgfbhdr=1 nvgfbbpc=10 revcpu=0) | PASS |
| Xid, pánicos, hash_mismatch, "refused" | 0 de cada uno |
| WindowServer | un solo pid desde 12:04:05, sin caídas |
| Recuperación | NVG_RECOVER=1 en env.txt (escrito 12:02, antes del arranque), leído por WindowServer 12:04:08 |
| Pantallas | carga, sin "_defaultMode is nil" |
| Opción HDR en Pantallas | FALLA |

## Por qué falta HDR (dato, sin probar el arreglo)

- En reinicio28, macOS creaba sus copias HDR10 de los modos (ids 0x80003000…, flags 0x00500003). La copia de 1080p60 se quedaba con la marca Default y por eso Pantallas no cargaba.
- ee712a87 quita HDR10 de `supportedDynamicRangeModes` en IOFBTimingRange (`nvgfb_life.inc`). En su lugar publica modos HDR10 propios, 0x1000–0x1004, uno por cada modo de 1920x1080.
- Ahora IOFBModes trae los 25 modos normales y esos 5. El timing de los 5 lleva dynamicRange HDR10, pero sus flags son 0x00100003: les falta el bit 0x00400000 que llevaban las copias de macOS.
- CoreDisplay no ofrece HDR. Hay dos causas candidatas:
  1. CoreDisplay mira si IOFBTimingRange anuncia HDR10, y ya no lo anuncia.
  2. El modo debe llevar el bit 0x00400000.
- Una salida posible es volver a anunciar HDR10 en IOFBTimingRange y evitar a la vez que la copia de macOS se lleve la marca Default. Lo lleva el hilo de pantalla.
