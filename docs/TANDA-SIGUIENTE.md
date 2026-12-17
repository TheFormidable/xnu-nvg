# Tanda del 15-dic: un único reinicio (instalada)

**Histórica:** esta tanda se instaló el 15-dic. El próximo arranque es reinicio3-usb (`k1-results/reinicio3-prep/LEEME.md`) y el estado vigente está en el [README](../README.md) y en [K1-PLAN.md](K1-PLAN.md).

Por norma de Isaac, todo lo que pide reiniciar o cerrar sesión entra en un solo reinicio.
- Instalación: `sudo tools/tanda_final.sh instalar build/siguiente`.
- Pruebas: `tools/tanda_final.sh pruebas`, que lanza `tools/k1_diario.sh`. Ese guion ya incluye `k1_todo`, `k1_rendimiento`, `k1_paridad`, las pruebas a mano, la rotación, el sueño y el recuento de Xid.
- Las apps en pantalla las prueba Isaac. La RC no lanza nada en pantalla con él delante.

| # | Qué | Commit / dueño | Cómo se comprueba |
|---|---|---|---|
| 1 | Barrera entre dos texturas de un mismo plano IOSurface, en WindowServer | e9c2899 (este hilo) | Parpadeo global en ventanas (la app de Claude, Finder) y vídeo de Arcade de Angry Birds. Comparar en vivo con `NVG_ALIAS_BARRIER=0` (fichero live). En la app el negro bajó, pero las grabaciones aún tenían negros: sin confirmar |
| 2 | Pantalla: tasa preferida, reintento al despertar y arranque sin monitor | 26026cb2 (FBR/ACC) | `k1_todo`/`k1_diario`: tasa, reintentos y `tools/nvg-smi` |
| 3 | Rendimiento: fetch sin copias por defecto, paginación del driver en apps, P3 barato, `NVG_CB_TRACE` | rendimiento | `tools/k1_rendimiento.sh` y mirar a ojo que el escritorio se ve igual |
| 4 | App de Claude en blanco (SIGSEGV del proceso GPU) | 5077b9a + `NVG_CRASH_LOG=1` | Abrir la app de Claude; si cae, el informe de NVG_CRASH_LOG |
| 5 | Xid 13 de Problem Reporter | sin causa (rechazos) | Recuento de Xid de `k1_diario` paso 7; si sale, anotar la hora |
| 6 | Rotación a 180 y sueño con el escritorio | FBR | Rotación **confirmada a ojo por Isaac** (15-dic, build/siguiente). El sueño, con `k1_auto.sh` (paso 6) |
| 7 | ws_gpu: 3 shaders por repetir con el arnés corregido | rechazos | `k1_rendimiento.sh` (ws_gpu run) |
| 8 | Traza P3 en vivo (`NVG_P3_TRACE`) para el parpadeo si sigue | a04104f | Fichero live `NVG_P3_TRACE=0` y log de presentation |

El camino BGRA propio de NVGVideo sigue en opt-in (`NVGVIDEO_BGRA=1`), porque colgaba el vídeo (a35f106).

## Piezas de build/siguiente
- NVGRM: compilar con `--uvm` sobre claude/nvga-24H241, como nvgrm-k1plan3, para que CUDA arranque ("xnvg-uvm" no puede salir como absent). La prueba es `tools/tanda/70-cuda.sh` (hilo de CUDA, cuc10).
- Pruebas automáticas por hilo (tools/tanda/README.md):
  - 10/20/30: RMP/FBR/ACC.
  - 40/45: AIR/MTL (rechazos).
  - 50: sondas de MTL y vídeo.
  - 60: GL.
  - 70: CUDA.
