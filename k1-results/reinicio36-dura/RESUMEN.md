# reinicio36: prueba dura (dura.sh --cuda)

2026-12-26 12:24 → 14:31. Registros completos en github.com/TheFormidable/k1-results (reinicio36-dura).

- VEREDICTO: NO APTO (12 fallos). 158 PASS, 12 FAIL, 22 SKIP.
- Antes y después: TODO BIEN (78 y 77 PASS, 0 FAIL).
- 0 Xid y 0 hash_mismatch en toda la prueba; WindowServer el mismo (161), 364 → 365 MB; VRAM 1265 → 1149 MB.
- FAIL sola: carga-videotoolbox (codificar avc1).
- FAIL juntas: 11 de las 12 cargas (todas menos carga-vram) llegan a 3 fallos entre 12:29 y 12:31, en los 2 primeros minutos, y se retiran; el resto de las 2 h solo sigue carga-vram.
  - VRAM ocupada 7.5–7.7 GB de 8 desde el primer segundo de la fase conjunta.
  - 9 de las 11 tienen status=0x51 (NV_ERR_NO_MEMORY) en el RM; CUDA da CUDA_ERROR_OUT_OF_MEMORY.
  - Sin 0x51: metal-texturas (bytes erróneos), metal-tile, opengl (glff).
  - Por eso «aguanta horas con todo a la vez» sale BIEN aunque las cargas se retiraron al principio.
- Repetida la carga de VideoToolbox sola con e9dea1e3d (90 cuadros): PASS en avc1 y hvc1, key frames at 0 60, 90/90 decodificados, CPU = GPU 89/89.
