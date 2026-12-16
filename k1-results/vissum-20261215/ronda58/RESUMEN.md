# Pipelines de WindowServer por la ruta de NVGMetal (CPU)

nvg_shader + estado S3 medido + blob, con los layouts del bundle (metal/frontal/compute-layout, graphics-layout). Compilador de NVIDIA 620.70.06 sin modificar, sin GPU. Variantes: constantes de función a 0, a 1, enteros a 2 y cada bool solo; BGRA8 y RGBA16F con mezcla premultiplicada y BGRA8 sin mezcla.

| biblioteca | PASS | gemelo (imageblock) | PARCIAL | FAIL | sin ejecutar |
|---|---|---|---|---|---|
| 1068de3f4d4bc1285e8e4bb18fa5705cb68c4340a1af2bc9a74f0729e7d6754b | 40 | 0 | 0 | 0 | 0 |
| 36702d2706d5ad4407c690928cd3fe94144353975442f65fede69063567a8c56 | 40 | 0 | 0 | 0 | 0 |
| e507ca8b72a774a57dc7387848d0688bdf7fb781c57a7840a96870ec252b98ef | 40 | 0 | 0 | 0 | 0 |

Total: 120 funciones, 693 trabajos. Trabajo de ejemplo de cada causa en causes.tsv (se repite con ws_pipelines run).

## Por causa (funciones afectadas; un par cuenta su vértice y su fragmento)


## Por función

