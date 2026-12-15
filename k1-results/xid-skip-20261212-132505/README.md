# Xid 69 de ControlCenter: bisección omitiendo pipelines (claude/skip-pipelines 94eb7616), K1 12-dic 13:21
| Caso | Xid 69 |
|---|---|
| nada omitido (base y final) | 1 |
| omitir solo uno: path_exterior, accumulator_color, plane_color o primitive_image | 1 |
| omitir los cuatro | 0 |
| dibuja solo path_exterior / solo accumulator_color | 0 |
| dibuja solo plane_color (2 veces) | 1 |
| dibuja solo primitive_image (2 veces) | 1 |
| omitir plane_color y primitive_image (2 veces) | 0 |

plane_color y primitive_image provocan el Xid cada uno por su cuenta.
Hipótesis sin comprobar: sus dibujos sin depth-stencil, hechos tras importar el IOSurface 256x256 BGRA (1024 bytes por fila), escriben en ese IOSurface lineal.
"all.log" no vale: las etiquetas se escribieron en una sola línea (repetido en all2).
