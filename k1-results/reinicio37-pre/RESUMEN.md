# reinicio37 (pre): compilado desde f7f546f37, base reinicio36 (40b7627e), sin instalar

`NVG_NMHDA_BASE=1 tools/reinicio.sh compilar reinicio37 reinicio36 40b7627e`: REINICIO PASS. Registros en github.com/TheFormidable/k1-results (reinicio37-pre).

- Solo userland: los 5 kexts (XnuNvgRM, NVGDisplay, NVGAccelerator, NVGFramebuffer, NMHDA) son idénticos byte a byte a los de reinicio36.
- Cambian: NVGMetal 9523f658 (r36 3746b7ac), libnvg_abi c94a6710 (7c654d65), libnvg_vulkan b739f215 (511b97f0), NVGVideoDecoder de5097fc (bc6d2893) y NVGGL.
- llena.sh --segundos 300 con NVGMETAL_BUNDLE al bundle de reinicio37 (17:34–17:46; vmmap 95/95 muestras del bundle de r37): 0 datos erróneos, 0 caídas, 0 Xid, WindowServer 161.
  - render: 8, 30, 27 y 21 bien; el resto rechazos o sin memoria; 2 «otros» (rechazos).
  - texturas: 0, 5, 26 y 20 bien; el resto sin memoria o rechazadas.
  - tile: sin dispositivo en todas las fases («no device»), 0 vueltas; 1 «otro» en juntas sin freno.
- Instalar: `tools/reinicio.sh instalar reinicio37 reinicio36`. Volver: ~/Desktop/volver36.command (instalar reinicio37 reinicio36 vuelta).
