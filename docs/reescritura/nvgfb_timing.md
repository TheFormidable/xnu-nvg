# kernel/nvgfb/src/nvgfb_timing.inc

`static void nvgfb_timing_range(IODisplayTimingRangeV1 &r, UInt64 maxClk, UInt32 maxHz)`: valores SDR del rango de
timings que publica el framebuffer (`IOGraphicsTypes.h`). `r` llega a cero; `nvgfb_life.inc` añade HDR después.

| Campo | Valor |
|---|---|
| reloj de píxel mín / máx | 25 MHz / `maxClk`, o 600 MHz si es 0 |
| sincronías, señal | separadas, digital |
| fotogramas mín / máx | 23 / `maxHz`, o 240 si es 0 |
| líneas mín / máx | 10000 / 1000000 |
| totales máx (H y V) | 16384 |
| los 14 `charSize*` (incluidos bordes y totales) | 1 |
| activos H / V | 320..8192 / 200..8192 |
| blanking y desplazamiento de sincronía máx | 8192 |
| anchos de pulso | 1..8192 |
| enlaces; reloj del enlace 0 (kHz) | 1; 25000..`maxPixelClock`/1000 |
| enlace 1 | sin tocar |
| codificación, bits, colorimetría, rango | RGB444, 8, nativa y sRGB, SDR |

Prueba: `host/test_timing.cpp`.
