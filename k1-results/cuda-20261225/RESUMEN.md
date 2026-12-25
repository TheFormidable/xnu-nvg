# Tanda de CUDA en reinicio26 (25-dic-2026, 620.85.02)

`tools/tanda/70-cuda.sh DIR api,dylib,vk,optix,managed`, una corrida, 330 s, con el cerrojo de la GPU y el visto bueno de Isaac para el NVGRM de este arranque. Clon en el commit 5a68181e. RTX 5050.

- 42 PASS, 3 FAIL, 1 SKIP ([checks.txt](checks.txt), tal como salieron).
- Registro del sistema desde el inicio de la corrida: 0 Xid, 0 `hash_mismatch`. El contador de Xid del RM estaba en 1 antes y después.
- Los tres FAIL: cuDNN había pasado (su `CUDA_LIBS cudnn PASS` está en el registro, en mitad de una línea de traza, y el guion no lo leyó); el del denoiser es OptiX sin ejecutar (probe compilado sin las cabeceras del SDK de OptiX); «recursos» son 3 conexiones al RM que quedan tras la fase de Vulkan, las mismas que en las corridas desde el 18-dic.
- Con el guion arreglado (4f097504) las mismas líneas dan 42 PASS, 1 FAIL (recursos) y 1 SKIP (OptiX): `tools/tanda/testdata/70-cuda/25dic.checks.txt`.
- Los registros en crudo no se han subido.

Explicado en [docs/CUDA-UVM.md](../../docs/CUDA-UVM.md#la-tanda-de-cuda).
