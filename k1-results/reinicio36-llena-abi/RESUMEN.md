# reinicio36: llena.sh con NVGMetal aparte de 4c42cf610 (dee7dfba + rechazo de dispositivo perezoso), sin instalar

2026-12-26 16:54–17:06, NVGMETAL_BUNDLE apuntando al bundle aparte (libnvg_abi UUID 73917104…; el instalado 13F5979A…); vmmap: 14 de 14 muestras de las sondas cargan el libnvg_abi aparte. Registros en github.com/TheFormidable/k1-results (reinicio36-llena-abi). 0 Xid, WindowServer 161.

- 0 datos erróneos en todas las fases (antes: render 31/32, texturas 6 y 36, tile 9 y 10 erróneos).
- Solas, con y sin freno: render 32/32, texturas 20 y 22 bien (1 sin memoria cada una), tile 41/41.
- Juntas: render 42 bien y 2 caídas; texturas 40 bien y 2 caídas; tile 1 bien y luego sin dispositivo.
- Juntas sin freno: render 17 bien y 4 caídas; texturas 18 bien y 1 caída; tile rechaza limpio «no GPU device for tile_inv».
- Caídas nuevas (mismo patrón que la de compute, dispositivo perezoso nulo con la VRAM llena):
  - render: nvg_device_graphics_layout + 56 (0xc088) ← make_mesh ← newRenderPipelineStateWithMeshDescriptor.
  - texturas: pthread_mutex_lock (0x8b0) ← nvg_dev_ext + 52 ← nvg_tex_dev ← nvg_texture_package_init.
