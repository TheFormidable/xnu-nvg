# Tanda de CUDA en reinicio15 (21-dic-2026, 620.85.02)

`tools/tanda/70-cuda.sh DIR api,dylib,vk,optix,managed`, con el visto bueno de Isaac para el NVGRM de aquel arranque. RTX 5050.

- 37 PASS, 0 FAIL, 1 INFO ([checks.txt](checks.txt), tal como salieron), con OptiX: trazado y denoiser.
- NVML contesta `driver 620.85.02`.
- El INFO de «recursos» daba por explicada toda la diferencia con el contexto que retiene el denoiser. Las marcas de esa corrida son las mismas que las del 25-dic hasta la fase de Vulkan (45 tras `cuInit`, 46 tras la API, 49 tras Vulkan): las 3 conexiones sin explicar ya estaban. Con el guion de hoy (4f097504) estas mismas líneas dan «recursos» FAIL por esas 3 (`tools/tanda/testdata/70-cuda/21dic.checks.txt`).
- Los registros en crudo no están en este repositorio.

Explicado en [docs/CUDA-UVM.md](../../docs/CUDA-UVM.md#la-tanda-de-cuda).
