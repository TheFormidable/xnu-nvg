# WebGL en navegadores (14-dic, 24H241)

Prueba: VSBM, https://cznull.com/tests/vsbm/index.html (benchmark volumétrico WebGL). Los navegadores usan ANGLE sobre Metal (NVGMetal). Logs del diagnóstico: `~/xnu-nvg-work/webgl/` en el Mac.

## Chromium (Chrome, Brave, Edge, Electron)
- El proceso GPU va sandboxeado (en Brave se llama "Brave Browser Helper (Aperitif)"). El sandbox no deja crear temporales: `stdio_start()` de `native/inproc/nvg_loader.c` fallaba con "stdio temp files" (VK -9), no había MTLDevice, ANGLE no iniciaba EGL y el proceso GPU salía; Brave desactiva WebGL. Arreglo 6214e14: si `tmpfile()` falla, pipes anónimos (stdin en EOF; stdout/stderr no bloqueantes). Va en `libnvg_vulkan.dylib`: recompilar con `native/build_inproc.sh` (build_macos.sh no lo rehace).
- ANGLE apaga su backend Metal en cualquier GPU NVIDIA (`disableMetalOnNvidia`). Arreglo 8fe12a5: el constructor de NVGMetal añade esa regla a `ANGLE_FEATURE_OVERRIDES_DISABLED` en todo proceso (sin lista de apps; ANGLE la lee tras crear el MTLDevice). `NVG_ANGLE_METAL=0` lo desactiva.
- El RM ya entra por NVGAccelerator (cliente IOAccel), que el sandbox de GPU de Chromium admite.

## Safari (com.apple.WebKit.GPU)
- El kernel deniega `file-map-executable` de `/Library/GPUBundles/NVGMetal.bundle/Contents/MacOS/NVGMetal`: el perfil GPUProcess.sb (cryptex OS) solo deja leer `/Library/GPUBundles`. Mapear código sí se permite en `/System/Volumes/Preboot/Cryptexes/OS/usr/lib`, y dyld prueba antes `…/Cryptexes/Incoming/OS/Library/GPUBundles/`.
- `sudo metal/install/nvgmetal_safari.sh install|remove|status` (OPT-IN, sin probar): copia el bundle instalado a `Cryptexes/OS/usr/lib/xnu-nvg/` y enlaza la ruta de Incoming a esa copia. No toca WebKit, su perfil ni el volumen sellado. Requiere Filesystem Protections desactivadas. Repetir `install` tras cada instalación de NVGMetal (status dice STALE). Pueden aparecer más vetos detrás (IOKit, memoria ejecutable).
