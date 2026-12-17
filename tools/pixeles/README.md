# tools/pixeles: pruebas con los píxeles de apps reales

Auditoría del 17-dic, causa 4: las sondas propias pasan (51 de 52) y las apps siguen fallando, porque nadie mira lo que
la app de verdad deja en pantalla. Aquí se abren apps reales con contenido conocido y se juzga su ventana tal como la
compone WindowServer: captura del sistema de pantalla completa (`screencapture -x -m`, lo mismo que Mayús+Cmd+3: lo que ve Isaac) recortada a la ventana de la app.

- **Patrón NVG v1** (`pix_core.h`): anillo magenta para encontrarlo a cualquier escala, 20 celdas de bits con el código de
  cuadro y su control (un control que no cuadra = cuadro mezclado), y 60 celdas de color fijo. El mismo patrón sale en un
  PNG (Vista Previa), en una página con CSS, canvas 2D, WebGL y `<video>` (Firefox) y en vídeos H.264/HEVC (QuickTime).
- **Qué se detecta**: pantalla negra o plana, colores mal (canales cambiados, gris de vídeo), contenido viejo (el código
  no avanza), cuadros mezclados, parpadeo en escenas quietas y cambios que no llegan a la pantalla (TextEdit).
- **Apps sin patrón** (Ajedrez, Calculadora, Ajustes): ni negras ni planas, sin parpadeo, y comparadas con una referencia
  aprobada (`oro/`, se guarda con `apps_pixeles.sh bendecir DIR` cuando Isaac da por buena una pasada).

Uso en el Mac (abre ventanas, unos 3 minutos sin tocar el ratón; respeta el cerrojo `~/xnu-nvg-work/.gpu-lock`):

    tools/pixeles/apps_pixeles.sh            # todas las escenas; o: preview firefox quicktime textedit ajedrez ...
    tools/tanda_final.sh apps                # lo mismo desde la tanda

Resultados en `k1-results/pixeles-FECHA/checks.txt` (líneas CHECK como `tools/tanda`) con la última captura de cada
escena; las series completas quedan en `~/xnu-nvg-work/pixeles-ultimo`. `nvgpix analiza IMG.png` explica una captura.

Drawables: el script crea `/tmp/nvgmetal-dump-request` mientras corre y NVGMetal (NVGMTLPresent.m, inerte sin ese
fichero) vuelca el drawable que cada app presenta; la línea `INFO pixeles-ESCENA-drawable` dice si el patrón ya estaba
bien en la app (entonces el fallo es de la composición en WindowServer) o no (fallo dentro de la app). Las apps con
sandbox lo buscan en su TMPDIR, no en /tmp.

Test de host: `sh tools/pixeles/test_pixeles.sh` (también en CI). `gen_assets.py` regenera `recursos/`.
