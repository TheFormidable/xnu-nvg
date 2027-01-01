# Próximo paquete (1-ene-2027)

Base instalada: `cand15.2` (`ed5c3a66`, macOS 26.7.5), arrancado sano el 1-ene a las 03:20. Lo abierto está en [PENDIENTES.md](PENDIENTES.md). Para el siguiente entra lo posterior a `ed5c3a66`.

## Para el siguiente, sin validar en la tarjeta

- **Pantalla negra en la RTX 4060** (`7cba849d`, `1990aefc`): el objeto de timbre (`USERMODE`) y los atributos de imagen de las RTX 20 a 40 se rechazaban y Metal no arrancaba. Probado solo con un RM simulado. En la RTX 5050, repetir las tandas de cálculo y dibujo: los atributos que antes se rechazaban aquí los decide ahora el RM.
- **Shaders de Metal en las RTX 20 a 40** (`27e19ec`): se rechazaban todos fuera de la RTX 50. Con el compilador de NVIDIA, sin tarjeta, pasan 114 de 115 por generación, igual que en la RTX 50. Si la 4060 dibuja mal o da Xid, mirar primero el bloque de estado de 748 bytes.
- **Ventana de memoria (BAR1) por tarjeta**: la que solo ofrece 256 MB (GTX 16 y RTX 20) se aparta de la pantalla de arranque a su mismo tamaño, y la de más de 8 GB baja a 8 GB. Las GTX 16 y RTX 20 esperan 10 s tras moverla. En la RTX 5050 no cambia nada: de 64 MB a 8 GB y 500 ms. Probado solo con una tarjeta simulada.
- **Primer encendido rechazado**: si NVKMS no acepta el primer modo, se repite con las demás cabezas apagadas y luego con otra frecuencia de la misma resolución. Solo actúa cuando hay rechazo. Probado solo con un NVKMS simulado.
- **Instalador en segundo plano** (`a3051a06`): macOS corta un `.pkg` a los 600 s; lo que falta (CUDA o una descarga lenta) se termina después. Probado en los Mac de GitHub.
- **Cargador de CUDA y Vulkan más rápido** (`e8f43a52`): cambia cómo los abren todas las apps. Tras instalarlo, abrir una app de Vulkan y otra de CUDA.
- **Sonda de tile**: la función se reescribió (`f96746e8`); pasarla en la tarjeta.

## cand15.2: instalado con el `.pkg` lite (1-ene)

Un solo paquete para macOS 15 y 26 y para todas las series que admite el driver de NVIDIA, en dos versiones: *full* (lleva lo de NVIDIA; no publicar) y *lite* (lo descarga al instalar). Quedan tres boot-args: `xnvg=1`, `revcpu=0` e `ipc_control_port_options=0`. Validado en la RTX 5050: 4 kexts, 0 Xid, sin pánicos, Metal (cálculo 63/63, dibujo 322/322), CUDA, 10 bits y HDR sin boot-arg; `cuInit` baja de 0,80 s a 78 ms y la tanda de CUDA da 68 PASS, 0 FAIL, 1 SKIP. **No verificado:** arrancar en Sequoia y las demás tarjetas. Vuelta a `cand14`:

```bash
sudo xnvg volver
```

## cand14: instalado con el `.pkg` (31-dic)

Sobre `cand13`: lectura de texturas de profundidad en macOS 26, Frame Generation de MetalFX encendido (con la interfaz compuesta), BAR1 con Resizable BAR y mejoras de NVGMetal y NVGGL. Vuelta a `cand13`, desde el disco con la USB puesta:

```bash
sudo "/Library/Application Support/xnu-nvg/paquete/cand14/tools/xnvg" volver
```

## cand13: instalado con el `.pkg` (31-dic)

`~/xnu-nvg-work/integra-28/build/paquete/xnu-nvg-cand13.pkg`: lleva lo de NVIDIA y DLSS, **solo para este Mac, no publicar**. Sobre `cand12`: tres arreglos (audio HDMI, bloqueos de pthread) y tres del instalador. Doble clic con la USB puesta («Abrir igualmente» si lo bloquea), y reiniciar desde la USB. Sin instalar, las sondas pasan salvo `reflect`.

El primer intento falló al instalar NVGMetal (al empaquetar se perdían las firmas guardadas en atributos) y se deshizo sin reiniciar. Armarlo es ahora una sola orden, que abre el `.pkg` y lo comprueba como el instalador (`tools/verificar_paquete.sh`):

```
XNVG_CON_NVIDIA=1 tools/compilar.sh cand13
```

Vuelta a `cand12` desde el disco, con la USB puesta (comprobada solo con la prueba simulada):

```
sudo "/Library/Application Support/xnu-nvg/paquete/cand13/tools/xnvg" volver
```

Segunda vía: `cd ~/xnu-nvg-work/integra-28 && tools/reinicio.sh instalar cand13 cand12 vuelta hdr captura`.

## cand12: instalado (30-dic)

Arrancó sano desde la USB a las 03:45, con `captura`: 0 pánicos, 0 Xid, 0 `present stall`, 0 nvme, 1080p99. Prueba corta: 77 pasan, 11 omitidas, 0 fallos. De lo reescrito pasan sondas, shaders, Winograd y RT. Sigue fallando la máscara reactiva de MetalFX temporal (H3), como en `cand11`; `matmad` sin comprobar (Winograd no usó sus kernels especiales). Sin comprobar: rotación, vibrancia, DSR (a ojo), HiDPI (otro boot-arg), guardia de arranque (no está en el arranque por USB) y CUDA en este arranque (`cuda-fallos.sh` pasó entero en `cand11`, mismo NVGRM).

**No reactivar el TRIM de arranque en este Mac** (dejar `SetApfsTrimTimeout=0`). El 30-dic se reactivó en la USB y volvió la pantalla negra: pánico `nvme: Command timeout. Data set management` (la orden de TRIM) a los 75 s; queda confirmado como causa. Según el manual de OpenCore, `0` solo apaga el TRIM del arranque, no el del uso normal. Para volver a `0`, desde el disco: `bash ~/xnu-nvg-work/usb-trim.sh quitar`.

Vuelta a `cand11`: `cd ~/xnu-nvg-work/integra-28 && tools/reinicio.sh instalar cand12 cand11 vuelta hdr captura`.

## Nuevo en `cand12` (sobre `cand11`)

- Seguridad: lo que se lee de carpetas compartidas y lo que root ejecuta solo, endurecido; `env.txt` del escritorio se cambia solo con `sudo` (`88e8ea59`).
- NVGMetal: los pipelines asíncronos se compilan en paralelo (`8da6026f`).
- Estadísticas de cuadros más baratas, mismo resultado (`499b9e88`).
- El audio HDMI/DP es VoodooHDA (`313009f6`). `tools/reinicio.sh` ya no acepta paquetes anteriores a él, tampoco como vuelta: para volver a uno, usar los guiones de ese mismo paquete.
- Reescrito lo que venía copiado (30-dic): curvas de RT, escala de pantalla, cerrojo y disposición del kext del acelerador, imageblocks, carriles SIMD, vibrancia, rotación, temporización, guardia de arranque, etapa tile e interpolador. Compila en CI; sin probar en la tarjeta.

## Ya entraron en `cand11`, desde `df2e75b2`

- NVGMetal: cuando NGX (DLSS) no carga, el registro dice el motivo real (`b2176936`).
- `tools/reinicio.sh`: el paquete lleva `libstdc++` y `libgcc_s`; sin ellas NvAPI no carga y no hay voltaje (`3dceb4a8`).
- `tools/tanda_candidato.sh` ya no salta CUDA al responder «s…», y `xnvg estado` da 25G450 por probada (`9b9cf166`).
- Vulkan de NVIDIA también desde Terminal: `tools/vulkan-apps.sh` pone un bloque en `/etc/zshenv` y `/etc/profile` (sin probar tras instalar).
- Captura sin bloquear el driver (aprobado por Isaac, 29-dic): instalar con `captura` (boot-arg `nvgapounlocked=1`; arrancó sano el 30-dic). Ver [A1](A1-pageoff-sin-cerrojo.md).
- Disco: el bundle de NVGMetal se clona (APFS) y el instalador guarda las 3 últimas copias; al instalar borra las antiguas (`534d1240`).
- Apps «Volver atrás» y «Desinstalar»: ahora muestran el fallo en vez de darlo por hecho (`fc9b9001`).
- NVGMetal: descriptores de textura y demás con sus campos nuevos (`fcc57037`, `c2335ea4`); CI en verde, sin probar en el Mac.

## cand11: instalado (29-dic)

Arrancó sano desde la USB a las 19:54: compute 63/63, render 322/322, caps 136/136, args 28/28, 0 Xid, 0 `present stall`, audio y 1080p99. CUDA y los motores de IA, sin probar en este arranque.

Antes hubo tres pánicos «nvme: Command timeout» a los 75 s (SSD del sistema, con USB y desde disco). Se arrancó con el TRIM de arranque apagado (`SetApfsTrimTimeout=0`, en la USB y en el disco) y sin `captura`: como se quitaron las dos cosas a la vez, **no se sabe cuál fallaba**. El 30-dic `cand11` arrancó sano con `captura` sola (474 copias por esa vía, 0 Xid, 0 nvme): `captura` no causó la pantalla negra; el TRIM quedó confirmado como causa ese mismo día (arriba). Vuelta a `cand10`: `cd ~/xnu-nvg-work/integra-28 && tools/reinicio.sh instalar cand11 cand10 vuelta hdr`. Si el Mac no se puede manejar: `tools/rescate.sh` (sin probar en el Mac).

## Tras arrancar

`bash tools/tanda_candidato.sh` (sin sudo), y a mano:

1. `tools/tras_reinicio.sh` y `xnvg estado`; 0 Xid y ninguna línea `present stall`.
2. CUDA: `tools/tanda/70-cuda.sh DIR api,dylib,vk,optix,managed` (minuto y medio, con el cerrojo de la GPU).
3. `tools/prueba/curioso.sh --cuda` (~12 min; `--solo-fallos` repite solo lo fallado).
4. Reposo y despertar, Mapas, HDR y menú del Dock.
5. Con `captura`: `bash tools/tanda/38-acc-captura.sh ~/xnu-nvg-work/captura`; FPS de Minecraft sin grabar y grabando (antes: Vulkan 357→292, OpenGL 142→117); abrir Minecraft desde Terminal y ver «NVIDIA 620.85.02» en el registro.
6. Todos los motores de IA (`~/Desktop/Motores`) y LocalMaxxer con DeepSeek V4.1 Flash (236 GB en NVMe; pedido por Isaac, 29-dic), grabando las apps en vídeo para la web.
7. Lo reescrito el 30-dic (cada punto, su especificación en `docs/reescritura/`):
   - Curvas de RT (`nvgmetal_rt`, `nvgmetal_motion`, `test_rt`; cambian los extremos de las curvas).
   - Pantalla: `nvgfbhidpi=1` o DSR, vibrancia, rotación y modos.
   - Kext del acelerador: `ioreg` muestra `nvga-layout` «ok:» y el acelerador engancha.
   - Traductor: sondas SIMD, los 15 casos de Winograd (matmad) y `mpslanczos`.
   - Metal: `metal/frontal/tools/nvgmetal_tile.m` y `nvgmetal_mfx.m`.
   - Guardia de arranque: WindowServer arranca y la guardia queda armada.

En Sequoia no se puede probar nada en este Mac: solo lo que compile y pase en CI.

## Metal en RTX 20, 30 y 40 (visto en la RTX 4060 con cand15.3)

- El compilador de NVIDIA no da código, antes de la RTX 50, para la conversión saturada de decimal a entero, `exp2`, `rint` y
  `round` (`nvg_s3_compile 4`): el traductor las escribe con otras operaciones en esas series.
- Una sección vacía del NVuc (0x3e, en los `fixed_frag` de WindowServer) ya no hace rechazar el pipeline.
- Comprobado sin tarjeta: 888 funciones sueltas en RTX 20, 30, 40 y 50; QuartzCore, SkyLight y CoreImage enteros en RTX 40 y 50.
  La entrada del compilador para la RTX 50 no cambia, salvo `mad_sat` de 64 bits en vértices, que antes cerraba el compilador.
- Por ver en la 4060: que dibuje bien. `WSP_CARD=0x2882` en `metal/shader/ws_pipelines.py` repite la prueba para otra tarjeta.
