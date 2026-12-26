# reinicio36: dura de 10 min + llena.sh (2026-12-26 15:18–16:08)

Registros en github.com/TheFormidable/k1-results (reinicio36-dura10). 0 Xid, WindowServer 161.

- VEREDICTO: NO APTO (9 fallos). 162 PASS, 9 FAIL, 22 SKIP. VideoToolbox ya pasa (16 vueltas).
- Juntas: render, compute (rc 139 una vez), texturas, tile, video-vulkan (1 de 27 clips), opengl (glff), cuda (sin memoria); estabilidad FAIL (4 de 13 retiradas).
- llena.sh, VRAM al 85 %, con el freno de VRAM: datos erróneos en render (31 de 32 sola), texturas (6 sola, 36 juntas) y tile (9 de 39 sola).
- Sin freno (NVG_VRAM_GATE=0): render 2 erróneos de 18, texturas y tile 0.
