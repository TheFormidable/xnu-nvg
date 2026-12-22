# WebGL en navegadores (14-dic, 24H241)

> **Nota (22-dic-2026):** Diagnóstico del 14-dic. Desde entonces WebGL funciona en Firefox y en Brave; lo de Safari sigue igual. El estado actual está en el [README](../README.md) y lo que falta en [PENDIENTES](PENDIENTES.md).

Prueba: VSBM, https://cznull.com/tests/vsbm/index.html (benchmark volumétrico WebGL). Los navegadores usan ANGLE sobre Metal (NVGMetal). Logs del diagnóstico: `~/xnu-nvg-work/webgl/` en el Mac.

## Chromium (Chrome, Brave, Edge, Electron)
- El proceso GPU va sandboxeado (en Brave se llama "Brave Browser Helper (Aperitif)"). El sandbox no deja crear temporales: `stdio_start()` de `native/inproc/nvg_loader.c` fallaba con "stdio temp files" (VK -9), no había MTLDevice, ANGLE no iniciaba EGL y el proceso GPU salía; Brave desactiva WebGL. Arreglo 6214e14: si `tmpfile()` falla, pipes anónimos (stdin en EOF; stdout/stderr no bloqueantes). Va en `libnvg_vulkan.dylib`: recompilar con `native/build_inproc.sh` (build_macos.sh no lo rehace).
- ANGLE apaga su backend Metal en cualquier GPU NVIDIA (`disableMetalOnNvidia`). Arreglo 8fe12a5: el constructor de NVGMetal añade esa regla a `ANGLE_FEATURE_OVERRIDES_DISABLED` en todo proceso (sin lista de apps; ANGLE la lee tras crear el MTLDevice). `NVG_ANGLE_METAL=0` lo desactiva.
- El RM ya entra por NVGAccelerator (cliente IOAccel), que el sandbox de GPU de Chromium admite.

## Safari (com.apple.WebKit.GPU)
- El kernel deniega `file-map-executable` de `/Library/GPUBundles/NVGMetal.bundle/Contents/MacOS/NVGMetal`: el perfil GPUProcess.sb (cryptex OS) solo deja leer `/Library/GPUBundles`. Mapear código sí se permite en `/System/Volumes/Preboot/Cryptexes/OS/usr/lib`, y dyld prueba antes `…/Cryptexes/Incoming/OS/Library/GPUBundles/`.
- `sudo metal/install/nvgmetal_safari.sh install|remove|status` (OPT-IN, sin probar): copia el bundle instalado a `Cryptexes/OS/usr/lib/xnu-nvg/` y enlaza la ruta de Incoming a esa copia. No toca WebKit, su perfil ni el volumen sellado. Requiere Filesystem Protections desactivadas. Repetir `install` tras cada instalación de NVGMetal (status dice STALE). Pueden aparecer más vetos detrás (IOKit, memoria ejecutable).

## K1 14-dic (0645): lo que faltaba tras los arreglos de sandbox
- ANGLE exige `supportsFamily(MTLGPUFamilyMac2)`. FAMILY_COMMON1/2/3, MAC2, BC y SAMPLES_4 pasan a on con MetalTest tests-probe 43 PASS / 1 FAIL (mesh) / 5 UNSUPPORTED (ec4d5f4, f6cdf5f; 4cdb187 quita ICB_GPU de los requisitos de Common3).
- Con eso, Dawn/Graphite crean pipelines y 4 los rechaza el driver ("refused the fresh keys", depth D16 124 o D32S8 130). Volcado en `research/webgl/k1e.tgz` (el sandbox de Chromium solo deja escribir en `$TMPDIR/TemporaryItems`: `NVG_S3_DUMP_REFUSED="$(getconf DARWIN_USER_TEMP_DIR)TemporaryItems/nuvc"`). 3 de 4 escriben dual source (color(0) index(1)) y el gemelo no lo hacía. 0f06539: el gemelo copia dual source, depth y sample mask. El 4.º (MSAA 4, D32S8, lee un cbank) sigue sin explicar si vuelve a salir.
- Prueba: Brave con perfil limpio → https://cznull.com/tests/vsbm/index.html.
