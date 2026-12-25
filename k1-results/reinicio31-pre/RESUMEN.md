# reinicio31, candidato (compilado, sin instalar)

Desde c7e17576 (arreglo de recuperación; contiene 86819f59 y dbc95e97), base reinicio30 (4fd2c2c4). REINICIO PASS, 33/33, ningún FALLÓ. Sustituye al de 57403e15.

| Binario | reinicio31 | reinicio30 |
|---|---|---|
| NVGAccelerator | 381a4fd0 | 310efcfc |
| NVGFramebuffer | 86fb0835 | 906919c2 |
| NVGMetal | 4ca2c909 | 91ccef6d |
| libnvg_abi | cb4f03a2 | fd435b55 |
| libnvg_vulkan | 5618ddf6 | 79f03774 |
| NVGVideoDecoder (bundle) | ca028618 | 91ee86c3 |
| NVGGL | 8c8c3aea | 5b186888 |

Sin cambios: XnuNvgRM f6581539, NVGDisplay 0e55c356, NMHDA 509e70af. Sin vtplugin (metal/video igual): queda c756f497.
Vuelta: ~/Desktop/volver30.command (`instalar reinicio31 reinicio30 vuelta`; la vuelta no pone nvgfbhdr=1).
