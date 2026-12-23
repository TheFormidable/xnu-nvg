# Tesela negra de 512 px: hipótesis (nube, 23-dic)

WebKit.GPU no carga NVGMetal, dibuja la tesela por CPU y WindowServer la compone desde memoria de vídeo.
NVGA solo detecta una escritura de CPU sin page-off comparando el «unlock seed» con el del grant anterior
(0.6.38); en el primer grant no había anterior: si el plano ya se subió (negro) al enlazarlo y la CPU dibujó
después, la memoria de vídeo se quedaba negra. Redimensionar crea superficies nuevas y lo quita.

Arreglo (kext NVGA, sin compilar ni probar): guardar el seed al registrar el plano.

Lo confirmaría: en el log del kernel, «0.6.38 superficie N ... escrita por CPU sin page-off» para la
superficie de la tesela con el kext nuevo, o un volcado de la IOSurface (contenido correcto en memoria de
sistema y negra en pantalla). Si la IOSurface ya está negra en memoria, la hipótesis es falsa.

Tras la ronda 4 (el negro persiste hasta que WebKit repinta; page-off-calls sube): segunda hipótesis, un
page-off escribe memoria de vídeo vieja o vacía sobre la tesela. El kext nuevo registra «diag: page-off of a
small plane» con quién dejó la VRAM como copia más nueva (2 GPU/DIRTY, 3 blit del kext). Si sale para una
superficie de tesela cuando aparece el negro, confirmada.
