# Batería completa en reinicio28 (25-dic 04:12-04:40, Isaac dormido)

Arranque reinicio28 (1244e43f) desde 03:10. `bateria.sh`, cerrojo por paso (el hilo de Strata entró entre pasos: el HDR esperó
17 min). Todo lo abierto se cerró. **0 Xid y 0 hash_mismatch en toda la batería; WindowServer 159 sin reinicio.**

| paso | resultado | cifras |
|---|---|---|
| tanda (sin 70-cuda) | validado | 82 PASS, 0 FAIL, 11 SKIP |
| Ajustes > Pantallas | **falla** | "_defaultMode is nil" (1 vez); la captura salió con Strata delante, el veredicto es del registro |
| HDR por software | validado (registro) | encendido 20 s y restaurado, modo 1920x1080 99,63 Hz; NVGFB bpc 10. Que se vea bien: no verificado sin Isaac |
| vídeo H.264 | validado | codificar 1080p (3,18 MB) y decodificar a 720p (2,90 MB), rc 0 |
| vídeo HEVC | validado | codificar 1080p (4,14 MB) y decodificar a 720p (3,04 MB), rc 0; NVGVideo: 8 líneas de codificador, 5 de decodificador |
| Vulkan para apps | validado | cargador Khronos: RTX 5050, driver 620.85.02, API 1.4.357, dispositivo creado |
| apps de Apple | validado | Ajedrez, Mapas, Freeform, Calculadora, Tiempo, Catálogo Tipográfico: abren, se ven (Ajedrez 3D correcto), cierran; 0 caídas |
| cambio de Hz | validado | 4 cambios, err 0, 0,5 s cada uno, vuelve a 99,63 Hz |
| apagar/encender pantalla | validado (registro) | DPMS apagar y encender en el registro NVGFB; captura posterior normal |

VRAM 1502 -> 1586 MB; RSS de WindowServer 532 -> 242 MB. Fuera: instalar, reiniciar, dormir, recuperación con fallo real, CUDA.

## Segunda ronda (04:51-04:57)

| paso | resultado | cifras |
|---|---|---|
| audio HDMI | validado (oírlo: no verificado) | MSI MP242L por HDMI, salida por omisión; afplay rc 0 |
| Brave WebGL2 | validado | ANGLE Metal sobre la RTX 5050, píxel verde exacto |
| Brave WebGPU | validado | adaptador nvidia blackwell, buffer escrito y leído |
| Brave vídeo HEVC | validado | 225 cuadros en 4 s, 0 perdidos |
| Brave vídeo H.264 | **falla (vía acelerada)** | acelerado: readyState 1 y 0 cuadros en 10 s, sin error, solo o en cualquier orden; con --disable-accelerated-video-decode, 247 cuadros. HEVC acelerado va (247). El proceso GPU de Brave (sandbox) no deja registros: el decodificador que elige queda sin ver |
| Brave chrome://gpu | validado | todo por hardware salvo Canvas ("Software only") |
| No Man's Sky al menú | validado | menú bien dibujado, VRAM hasta 3,4 GB, 0 Xid, salida limpia |
| motores Vulkan/Metal | no verificado | solo hay builds CUDA instalados |
| Minecraft | no verificado | no está instalado |
