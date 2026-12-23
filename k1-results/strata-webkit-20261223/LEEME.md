# Cuadrados negros en Strata: lo que se sabe (22-dic-2026, hora local)

- `com.apple.WebKit.GPU` no puede cargar NVGMetal: el sandbox niega `file-map-executable` sobre `/Library/GPUBundles/NVGMetal.bundle` (`sandbox.txt`). Afecta a toda app con WKWebView/Safari.
- No está probado que esto cause los cuadrados negros: Strata abierta sin modelo mostraba bien la pantalla del chat.
- `libnvg_abi` instalada trae el reintento de 64 KiB. Desde el arranque, un solo `rmt refused ... RM_MAP_MEMORY_DMA` (mediaanalysisd), ninguno de Strata ni WindowServer. El aviso `NVG_WORKER_MAP_BIG_PAGE` va a stderr: su ausencia en el registro no prueba nada.
- `nvgmetal_iosurf2m` con el bundle instalado: PASS (0/64 mal) en 64x64, 256x256, 512x512, 1024x1024, 1680x960, 1920x1080 y 2048x1080; 0 Xid.
- Arreglo general existente, sin probar aquí: `metal/install/nvgmetal_safari.sh install` (opt-in; pide sudo, protección de archivos de SIP desactivada y cambia Preboot). Estado actual: `off`.
