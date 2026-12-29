# Compilar, probar y mantener

## Dónde está cada cosa

| Ruta | Qué es |
|---|---|
| `kernel/xnu`, `kernel/k0c`, `kernel/k1`, `kernel/uvm` | RM y UVM oficiales de NVIDIA sobre XNU (`XnuNvgRM.kext`) |
| `kernel/display`, `kernel/nvgfb`, `kernel/accel` | Modos de pantalla, framebuffer de macOS y acelerador |
| `kernel/audio`, `kernel/gpusel` | Audio HDMI y selección de GPU |
| `metal/` | Metal: `core/` (C), `frontal/` (Objective-C), `install/`, `video/` |
| `shader/nvvm_graphics/` | Traductor de shaders de Metal (AIR) a NVVM |
| `native/`, `include/` | Runtime que carga las bibliotecas de Linux de NVIDIA, backend del RM y CUDA |
| `gl/` | OpenGL de NVIDIA para las apps |
| `tools/` | Compilar (`compilar.sh`), instalar (`xnvg`), arranques (`reinicio.sh`) y pruebas |
| `k1-results/` | Resultados de cada arranque real |

## Mapa consultable (Graphify)

`tools/grafo.sh` crea en `graphify-out/` (no se sube) un mapa del código y la documentación: local, sin IA ni claves, unos 20 s y siempre al día porque se rehace al consultar. Ruido excluido en `.graphifyignore`.

- `tools/grafo.sh explain nvg_recover_wanted`: dónde está y quién lo usa.
- `tools/grafo.sh affected <símbolo>`: qué puede romperse si se cambia.
- `tools/grafo.sh path <A> <B>`: cómo se conectan dos piezas.
- `tools/grafo.sh query "palabras clave"`: busca por nombres, no entiende frases.
- `tools/grafo.sh muertas`: documentos que citan archivos, ramas o funciones que ya no existen (candidatas; confirmar).

Es un índice, no una copia: no guarda historia, decisiones ni resultados de pruebas, y no lee sombreadores GLSL (`.comp`, `.frag`, `.vert`), `.glvc` ni `.ll`. Al construirlo se quitan las llamadas deducidas imposibles (`tools/grafo_limpia.py`); el resto de aristas `INFERRED` hay que confirmarlas en el código.

## Compilar

| Para qué | Comando |
|---|---|
| Paquete instalable | `tools/compilar.sh` |
| Solo compilar, pieza a pieza | [BUILD-INDEPENDIENTE.md](BUILD-INDEPENDIENTE.md) |
| Sin Mac | GitHub › Actions › «Compilar paquete» (solo comprueba que compila) |

## Probar sin tarjeta

CI en `.github/workflows/host-tests.yml`. En local, según lo que toques:

| Cambio en | Comando |
|---|---|
| `kernel/accel` | `bash kernel/accel/host/run_host.sh` |
| `metal/core` | `sh metal/core/test_core.sh` |
| instalador | `bash tools/install/test_xnvg.sh` |
| todo lo portable | `bash tools/build-independent.sh test` |

Una prueba de host no demuestra que funcione en la tarjeta. Las pruebas en GPU van en [K1-PLAN.md](K1-PLAN.md), de una en
una y con el cerrojo `~/xnu-nvg-work/.gpu-lock`.

## Probar con tarjeta

`tools/prueba/corta.sh` (~5 min) y, antes de publicar, `tools/prueba/curioso.sh` (~12 min: cada característica como la
probaría un usuario nuevo; abre apps y pregunta qué ves; `--solo-fallos` repite solo lo que falló). `tools/prueba/dura.sh`
(2 h) es opcional, ya no es requisito del release. La tabla [PRUEBAS.md](PRUEBAS.md) se genera desde
`tools/prueba/afirmaciones.tsv`: no se edita a mano.

## Reglas

- NVKMS, RM, UVM y las bibliotecas de NVIDIA se usan sin modificar; no se suben al repositorio.
- Nada se anuncia como soportado sin prueba en la tarjeta. Lo experimental va apagado por defecto.
- Arreglos generales, nunca por aplicación. Adaptar antes que reimplementar ([ADAPTADORES.md](ADAPTADORES.md)).
- El código GPL copiado conserva su copyright y su SPDX.
- La documentación se actualiza con lo validado: README (estado), CHANGELOG, PENDIENTES (lo abierto).
