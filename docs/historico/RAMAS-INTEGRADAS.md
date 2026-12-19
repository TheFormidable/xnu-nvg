# Revisión de ramas restantes (12-dic)

Método: por cada rama, las líneas añadidas respecto a su base se buscaron en `claude/nvga-24H241` (cobertura) y se leyó lo que faltaba.

**Integrado ahora** (rama `claude/integrar-ramas`): puente MetalFX→NGX (`metal/core/nvg_mfx.*`, `docs/13-puente-metalfx-ngx.md`, 65 pruebas de host; solo traducción hacia NGX, apagado hasta una ronda en tarjeta), diagnóstico de `nvgmetal_present`, evidencia GPU 82/82 de texturas (README + caps), datos del 1.er arranque K1 (`kernel/k1/runs/`), `compiler_boundary.py` (investigación de fronteras del compilador NVIDIA).

**Ya estaban dentro (≥90 %, el resto son líneas reescritas después):** k1-impl, k1-oracles, k1-texel, mem-driver, mem-manager, metaltest-fixes, nvga-a4-referencia-reuse, nvgfb-early-open, nvgmetal-{args-heapraw, core-sparse, f4-pack, present-p3, textures-fix}, nvgrm-{acc-client, devmem-copyprop, uvm-*}, stage149-nvgrm, pageable-profile, rt-heap-cached (perfil 0x2a en `rm_heap_profile.h`), paridad-*.
**Sin commits propios (detrás):** chatgpt/*, air2nvvm, nvg-abi-realloc, nvgmetal-m3, nvgrm-k1, ulp-precision, stage145-metal-proprietary.
**Descartadas a propósito:** k1-ready (instrumentación NVG_REGION_DEBUG, retirada en k1-impl), gfx-event-latency y k1-event-count-lat (sonda de latencia duplicada por NVG_EVENT_TRACE; el contador por conexión ya está), k1-ngx-sustain (contenida en k1-cuda-ctx).
**CUDA/NGX integrado (12-dic, rama `claude/recuperar-ramas`):** `claude/k1-cuda-ctx` y `claude/k1-ngx-reuse` (los 38 commits: forma de canal de libcuda, perfiles de heap 2 MiB VIDMEM / 41 MiB sysmem WC / notifier, MAP_FIXED, PERF_BOOST, gettid, `NVG_SLOW_US`) se fusionaron con `vfd.c` resuelto a mano contra `NVG_UNCERTAIN` y `NVG_EXTRA_REFUSE` (las validaciones se conservan: cada perfil nuevo exige su dueño y su tamaño exactos; no se quitó ninguna); los perfiles pasan a `rm_heap_profile.h`. Pruebas de host del ABI (`test_abi_runtime.sh`) en verde; sin validar en GPU (CUDA sigue en pausa, todo lo nuevo solo actúa ante las peticiones exactas de libcuda). Ya se pueden borrar todas.

Borrado: `sh tools/borrar_ramas_restantes.sh` (solo git, con lease por SHA).

## 12-dic (tarde)
Todas las ramas restantes estaban contenidas o eran cabezas de PR fusionados por squash (#195–#218). PR #219 (GL3b `_ARB`) fusionado tras `gl/gld/test/run.sh` PASS. Resultados K1 de `claude/project-thread-8drylp` traídos a `k1-results/` (esa rama se conserva: hilo activo). Borrado: `tools/limpiar_ramas.sh`.
