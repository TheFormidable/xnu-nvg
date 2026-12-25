# reinicio32, candidato (compilado, sin instalar)

Desde 8a2176fa (contiene aaef035, d1efc989, aa4c5b84), base reinicio30 (4fd2c2c4). REINICIO PASS, 35/35.
La primera pasada FALLÓ en la comprobación de ficheros de NVIDIA de reinicio.sh (rutas sin vendor-local/620.85.02); arreglado en 8a2176fa.

| Binario | reinicio32 | reinicio30 |
|---|---|---|
| NVGAccelerator | 381a4fd0 | 310efcfc |
| NVGFramebuffer | 86fb0835 | 906919c2 |
| NVGMetal | 48233d53 | 91ccef6d |
| libnvg_abi | b8c06b76 | fd435b55 |
| libnvg_vulkan | c7f3eee2 | 79f03774 |
| NVGVideoDecoder (bundle) | ea1a8f5c | 91ee86c3 |
| NVGGL | 5997490f | 5b186888 |

Sin cambios: XnuNvgRM f6581539, NVGDisplay 0e55c356, NMHDA 509e70af. Sin vtplugin: queda c756f497.

Nuevo en vendor-local: libnvidia-ngx-dlssg.so.310.9.16 (574839ca) y su .nvgx; sonda NGX df3b9da9. libnvidia-present 18afc09a y nvoptix.bin (66076228 B) presentes.
Manifiestos nvg-optional-dlssg y nvg-optional-nvpresent en MacOS. La capa libnvg_vkpresent.dylib (f042c797) y su json (b1ac53bf) se instalan aparte con vulkan-apps.sh --install.
Vuelta: ~/Desktop/volver30.command (`instalar reinicio32 reinicio30 vuelta`).
