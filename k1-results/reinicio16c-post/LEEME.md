# reinicio16c tras el arranque (22-dic 00:50:44)

- USB de reinicio16b (Lilu 1.7.3, XnuNvgRM, NVGDisplay, NVGFB 0.1.13, NVGA 620.85.02; sin NMHDA), boot-args sin amfi.
- Instalado: NVGMetal 7479f4c9, libnvg_abi d881401c (arreglo vfd a37e2c32). WindowServer cargó NVGMetal a las
  00:50:49 (arranque.txt; vmmap de WindowServer pide root).
- Arranque: 0 Xid, 0 AMFI deny, 0 busy timeout, 0 pánicos/ips nuevos, 0 "RM_MAP_MEMORY_DMA refused" (log-arranque.txt).
- Tanda instalada con cerrojo (00:55-01:00, sin DPMS, k1_diario ni CUDA; reinicio16c-post-tanda-20261222-0052):
  nvgmetal_iosurf2m PASS 0 de 64; 79 PASS, 0 FAIL, 11 SKIP; 0 Xid y 0 refused durante la tanda.
  SKIP: ASPM L1 (el puerto no lo soporta), reset de canal (sin fallo que recuperar), detach (pide apagar), VRR (el
  monitor no lo anuncia), rotación (visual), DPMS (apagado a propósito), borrado de VRAM (sin prueba directa),
  multi-head, multi-GPU, Firefox (no abierto) y CUDA.
