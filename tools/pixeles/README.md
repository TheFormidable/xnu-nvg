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

Drawables: el script crea `/tmp/nvgmetal-dump-request` mientras corre y NVGMetal (NVGMTLDiagDump.m, inerte sin ese
fichero) vuelca el drawable que cada app presenta; la línea `INFO pixeles-ESCENA-drawable` dice si el patrón ya estaba
bien en la app (entonces el fallo es de la composición en WindowServer) o no (fallo dentro de la app). Las apps con
sandbox lo buscan en su TMPDIR, no en /tmp.

Test de host: `sh tools/pixeles/test_pixeles.sh` (también en CI). `gen_assets.py` regenera `recursos/`.

Pases: con `NVG_PASS_DUMP=DIR` (y `NVG_PASS_DUMP_AIR=1` para guardar también la AIR de cada función) NVGMetal vuelca
cada destino de todos los pases de un cuadro (`touch DIR/request`; empieza en el siguiente present) y escribe
`DIR/passes-PID.txt` con los destinos, load/store, pipelines y lo declarado con useResource. `pases.py DIR` lo pasa a
PNG. Cada línea acaba en `| binds N [...]`: los búferes del pase (setBuffer, setBufferOffset y setBytes de cada etapa:
`v` `f` `o` y `k` en compute). Cada entrada lleva índice, dirección GPU, storage, longitud y offset, y el hash FNV de sus
primeros 2 KiB al acabar el pase (`h`) y al completarse (`done`, con `changed` si difiere: la CPU lo reescribió con la
GPU en vuelo). `cpu` es cuándo tocó la CPU `contents` o `didModifyRange` por última vez (relativo al fin del pase;
`+Nus` es después). `ptr` da las palabras que apuntan dentro de un búfer conocido del cuadro (argument buffers:
`+offset=@búfer+offset`). Los setBytes llevan el hash de lo copiado. `pases.py --binds DIR` lo resume y marca los
reescritos y la misma dirección y offset con otro contenido en otro pase (anillos por cuadro). `bloques.c` busca el primer pase que estropea la imagen:

    cc -O2 -o bloques tools/pixeles/bloques.c && ./bloques DIR/p*.nvgp     # bx/by > ~1.3: bordes cada 8 px marcados
    PER=4 ./bloques DIR/p*-003-*.nvgp                                       # otro periodo (destino a media resolución)
    ./bloques --recorte X Y DIR/pPID-011-0.nvgp                             # 16x16 valores del canal 0

Por imagen da también % no finitos, % de celdas a cero, valores saturados a 65504 (half) y el color medio arriba y en
total (tintes). El pase sospechoso es el primero con rejilla cuyas entradas salen limpias; después se compara lo que
lee su shader (AIR) con lo que el pase declaró con useResource. Los volcados son datos de la app: no se suben al repo.
