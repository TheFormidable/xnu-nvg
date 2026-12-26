# reinicio36 (post): candidato 0.1.0-rc1

Arranque 2026-12-26 11:47 (instalado con `xnvg instalar` desde build/reinicio36-usb, 0bd57bcd0). Sin env.txt, sin tocar apps de Isaac, con cerrojo de GPU.

- Instalado = compilado: 5 kexts por UUID, NVGMetal 244/244, NVGGL 6/6 (loader y libnvggl_nv iguales sin firma), NVGVideoDecoder 3/3, vkpresent y vkapps. Boot-args sin cambios.
- 0 Xid, 0 hash_mismatch, 0 REFUSED, sin pánico en todo el arranque; WindowServer el mismo pid (161).
- `xnvg estado`: Todo bien, 0 avisos.
- Recuperación armada por defecto: WindowServer registra «recovery after a GPU fault armed» sin NVG_RECOVER.
- Audio: LaunchDaemon rc 0, salida HDMI publicada.
- Tanda sin 70-cuda: 82 PASS, 0 FAIL, 11 SKIP. DLSS 16 PASS, 0 FAIL, 1 UNSUPPORTED.
- Smooth Motion por defecto, sin variables: 240 presentadas → 480 mostradas.
- Vídeo H.264 y HEVC (codificar y decodificar), Vulkan por el cargador Khronos, Brave WebGL2/WebGPU/H.264/HEVC sin pérdidas.
- corta.sh: 77 PASS, 0 FAIL, 11 SKIP, TODO BIEN.
- Superficies: host-refused 0, page-on/off fallidos 0.
- recuperacion-app.sh sinfallo: 9/9, reconstruido en 0.20 s, 0 cuadros fallidos, 0 Xid, WindowServer el mismo. La dura no se corrió.
- Bloqueos al apagar de las 11:17 y 11:26 (antes de este arranque): nada nuestro activo; en el de las 11:17 mediaanalysisd seguía vivo e inactivo, esperando en libnvg_abi.
