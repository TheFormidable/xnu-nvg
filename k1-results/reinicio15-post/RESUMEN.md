# reinicio15b (NVIDIA 620.85.02) tras el arranque, 21-dic 17:45

- Arranque 17:45:24 con imagen 1920x1080, Metal Supported. boot-args sin amfi (B2).
- Kexts: XnuNvgRM 620.85.02 (USB 8819679d), NVGDisplay 620.85.02 (USB 34a7acba, UUID 605A4E71), NVGA 620.85.02, NVGFB 0.1.13.
  nvga-rm-version 620.85.02; firmware en /Library/Application Support/xnu-nvg/firmware/620.85.02. XnuNvgUVMFault presente.
- 0 Xid (xnvg-xid count 0), 0 pánicos nuevos, 0 AMFI deny. Frontal instalado 1640c29e (final51).
- env.txt: quitado NVGVIDEO_HOST=0 (antes en env.txt.antes).
- Tanda (tanda-20261221-175133): 79 PASS, 1 FAIL, 11 SKIP. El FAIL (ACC multiplano nv12) era de la tanda, no del
  driver: 30-acc y lib-probes cogían las sondas de build/siguiente y build/final49 (frontal de 70.06), que el
  NVGMTLDevice rechaza. Repetidas 30/40/45/46/50 con las sondas de final51 (tanda-20261221-175133-final51):
  58 PASS, 0 FAIL, 2 SKIP (multi-GPU; M36 RT 15/16 en pausa). nv12: 10 comprobaciones ok.
- A4 screencapture -v: PASS (5 s, 1,1 MB). NGX: 16/16 NVSDK_NGX_VULKAN_Init -> 0x1, 0 «unsupported hw» (igual que 70.06).
- REFUSED: 41 NVG_FREE_REFUSED object 0x5c000002 (los de libcuda de siempre), nada más.
- CUDA: uvm ready (PASS); CUDA en GPU SKIP: falta el OK de Isaac (/Users/Shared/xnu-nvg/cuda-gpu-ok).
- VRAM en reposo tras la tanda: 1609 MiB usados de 8151 (nvg-smi-reposo.txt).
