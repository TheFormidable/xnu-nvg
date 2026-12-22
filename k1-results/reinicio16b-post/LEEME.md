# reinicio16b: reinicio16 sin NMHDA (21-dic 22:57)

- USB: reinicio16 con NMHDA apagado y SimpleHDA encendido (k1 sin --nmhda + B2). Cargados: Lilu 1.7.3, XnuNvgRM
  620.85.02 (51dc227f en la EFI), NVGDisplay (34a7acba), NVGFB 0.1.13, NVGA 620.85.02; NMHDA no. WindowServer con
  NVGMetal 0566466b. 0 Xid, 0 AMFI deny, 0 busy timeout, sin pánico.
- Confirma la causa de reinicio16: sin NMHDA no aparecen "HDAU: match" ni "Sound assertion in IOHDACodecDevice", el
  registro de IOKit se aquieta y WindowServer arranca (tiempos.txt, como reinicio15b: WS 26,9 s -> NVGFB lit 28,6 ->
  boot hold liberado 28,6 -> A6 30,1 -> NVGMetal 30,6; reinicio15b 25,9 -> 27,7 -> 27,8 -> 29,3 -> 29,6).
- Pantalla negra sin manzana: no es nueva. Igual que en reinicio15b, NVGFB dice "boot screen: none from the RM" y la
  consola queda callada hasta el primer scanout.
- Tanda instalado (cerrojo, sin DPMS, k1_diario ni CUDA): FINAL: 79 PASS, 0 FAIL, 11 SKIP (k1-results/reinicio16b-post-tanda-20261221-2259/checks-final.txt).
  - BAR1: earlyboot empezaba en kern.boottime, que va ~1 s detrás de las primeras líneas del núcleo; ahora 60 s antes.
  - Captura: a los 2:48 del arranque, todo ceros (sin escritorio aún); repetida, 1,7 MB. A4 (vídeo) PASS.
  - WindowServer en reposo 4 % CPU, RSS 524 MB, 0 MB/min; IOSurface/P3 0 texturas por P3; M36 58/58; NVGGL (glff,
    Ajedrez fijo, G3), NVGVideo (VT hw = sw 59/59 en 2 vídeos) PASS.
- Pendiente: NMHDA (audio HDMI) se queda fuera hasta entender el bloqueo del códec HDMI de la GPU.
