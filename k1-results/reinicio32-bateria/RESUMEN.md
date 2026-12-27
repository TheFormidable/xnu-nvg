# reinicio32, batería (19:10–20:24 del 25-dic, hora local)

Esperó 60 min a un reposo que no llegó y corrió sola. Cerrojo por paso, sin sudo. Sin Hz, DPMS, HDR ni apps de Apple.

| Paso | Resultado |
|---|---|
| tanda sin 70-cuda | 81 PASS / 1 FAIL / 11 SKIP. El FAIL: WindowServer en reposo al 25 % de CPU (umbral 20 %); RSS 414 MB estable (0 MB/min) |
| MetalTest --dlss | VALIDADO: 16 PASS, 0 FAIL, 1 UNSUPPORTED (FG sobre RGBA16F, límite de NVIDIA) |
| Smooth Motion instalado | VALIDADO: la app presentó 240 en 8 s; nvg_vkapps 480 presentadas, 480 mostradas |
| Vídeo H.264 / HEVC 1080p, codificar y decodificar a 720p | VALIDADO |
| Vulkan por el cargador Khronos | VALIDADO: RTX 5050 10de:2d83, driver 0x9b154080, API 1.4.357, dispositivo creado |
| Brave (WebGL2, WebGPU, H.264, HEVC) | NO VERIFICADO: la depuración remota no devolvió pestañas en 25 s (fallo del arnés, no del driver) |
| Xid / hash_mismatch | 0 en toda la batería; WindowServer el mismo pid (159) |
