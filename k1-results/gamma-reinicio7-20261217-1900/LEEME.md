# Gamma por el display pipe, reinicio7 (NVGA 0.6.49), 2026-12-17 19:00 local

Resultado: **PASS**. CHECK PASS FBR Gamma (LUT): gamma-commits 11 -> 13, fails 0. CHECK PASS FBR DPMS.

| momento | gamma-commits | pipe seen / applied / bad / failed |
|---|---|---|
| tras el arranque (19:00:46) | 11 | 11 / 11 / 0 / 0 |
| tras 20-fbr (19:01:22) | 16 | 16 / 16 / 0 / 0 |
| tras `k1disp gamma` (19:01:33) | 18 | 18 / 18 / 0 / 0 |

gamma-fails 0 todo el rato. "plane with no gamma" desde el arranque: 0. AGDC last-refused sigue siendo 0x711 (otros tipos de capacidad).

## Tiempos (log del kernel, hora local)
- 18:59:48.054 / .073 / .077: NVGFB "gamma: 3-channel 1024 x 16-bit table applied" (los 3 primeros; NVGFB solo registra los primeros).
- 19:01:01.9: arranca gamma_probe (20-fbr): commits 11 -> 13.
- 19:01:04.675: **DPMS off**; 19:01:08.621: **DPMS on** (20-fbr). Tras el DPMS, commits llegan a 16.
- 19:01:33: `k1disp gamma` restaura la gamma de ColorSync (formula 0, ColorSync restored): commits 18.

El negro de "más o menos un segundo" que vio Isaac a las 19:01 coincide con el DPMS off/on de 20-fbr (19:01:04.7 a 19:01:08.6).
Ninguna aplicación de gamma cae justo en ese momento, aparte de las que siguen al DPMS on.

Respuesta de Isaac sobre colores y brillo: pendiente.
