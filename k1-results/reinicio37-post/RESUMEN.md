# reinicio37 (post): dura corta (NVG_DURA_SIN_COMPROBAR=1 NVG_DURA_LLENA=90, --cuda --segundos 180)

2026-12-26 19:23. Arranca reinicio37 (NVGMetal d413a832, libnvg_abi d6e86727, libnvg_vulkan 554f9323; kexts de r36). 0 Xid en el arranque y en la prueba; WindowServer 161. Registros en github.com/TheFormidable/k1-results (reinicio37-post).

- VEREDICTO: NO APTO (1 fallo): 15 PASS, 1 FAIL, 2 SKIP (comprobaciones antes/después, omitidas a propósito).
- PASS: render 27, compute 36, texturas 26, sincronización 32, tile 36, vulkan 29, video-vulkan 9, videotoolbox 4, opengl 17, cuda 23, recuperar 10 vueltas, todas sin fallos; estabilidad; vram-llena (157 vueltas sin datos erróneos, VRAM máx 7758 MB); memoria.
- FAIL: metal-presentacion, 1 de 14 vueltas: xproc leyó bien el verde del hijo, pero la espera del commit fue 139.5 ms con la escritura del hijo en vuelo ~300 ms («the parent's commit waited for the child's write hold»). VRAM en uso 5365 MB.
