# Coste del ray tracing en una app que no lo usa (reinicio16b, frontal 0566466b instalado)

rtcost.m: MTLCreateSystemDefaultDevice + una pipeline de cómputo (k.metal), sin selectores de estructuras de
aceleración; phys_footprint con `footprint` tras crear la pipeline; 3 repeticiones por modo (resumen.txt).

| modo | device_ms | phys_footprint | supportsRaytracing | libcuda mapeada |
|---|---|---|---|---|
| por defecto | 1296 / 1260 / 1265 | 203 / 188 / 180 MB | 0 | no |
| NVGMETAL_RAYTRACING=0 | 1252 / 1256 / 1238 | 187 / 185 / 180 MB | 0 | no |
| NVGMETAL_RAYTRACING=1 | 1749 / 1730 / 1755 | 331 / 308 / 342 MB | 1 | sí |

Por defecto cuesta lo mismo que apagado (≈ +10 ms y ±0 MB, dentro del ruido): la app no nombra selectores de
estructuras de aceleración (2f2018ea), así que no carga libcuda. Con RT forzado: +~490 ms y +~140 MB.
La pipeline tarda 152 ms solo la primera vez (caché vacía) y luego 1,7 ms.
