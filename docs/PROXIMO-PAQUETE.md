# Próximo paquete (29-dic-2026)

Base instalada: `cand10` (`df2e75b2`, macOS 26.7.5). Lo abierto está en [PENDIENTES.md](PENDIENTES.md).

## Entra desde `df2e75b2`, sin instalar

- NVGMetal: cuando NGX (DLSS) no carga, el registro dice el motivo real (`b2176936`).
- `tools/reinicio.sh`: el paquete lleva `libstdc++` y `libgcc_s`; sin ellas NvAPI no carga y no hay voltaje (`3dceb4a8`).
- `tools/tanda_candidato.sh` ya no salta CUDA al responder «s…», y `xnvg estado` da 25G450 por probada (`9b9cf166`).
- Vulkan de NVIDIA también desde Terminal: `tools/vulkan-apps.sh` pone un bloque en `/etc/zshenv` y `/etc/profile` (sin probar tras instalar).
- Captura sin bloquear el driver (aprobado por Isaac, 29-dic): instalar con `captura` (boot-arg `nvgapounlocked=1`, nunca arrancado; puede dar pánico, se quita con `vuelta`). Ver [A1](A1-pageoff-sin-cerrojo.md).
- Disco: el bundle de NVGMetal se clona (APFS) y el instalador guarda las 3 últimas copias; al instalar borra las antiguas (`534d1240`).
- Apps «Volver atrás» y «Desinstalar»: ahora muestran el fallo en vez de darlo por hecho (`fc9b9001`).
- NVGMetal: descriptores de textura y demás con sus campos nuevos (`fcc57037`, `c2335ea4`); CI en verde, sin probar en el Mac.

## Instalar

`cand11` está compilado y sin instalar (29-dic; en el Mac: compute 63/63, render 322/322, sin errores de GPU). Abierto: la máscara reactiva de MetalFX temporal (H3) falla igual que en `cand10`.

```
cd ~/xnu-nvg-work/integra-28 && git fetch -q origin claude/nvga-24H241 && git checkout -q --detach 472520ee && tools/reinicio.sh instalar cand11 cand10 hdr captura
```

Vuelta: `cd ~/xnu-nvg-work/integra-28 && tools/reinicio.sh instalar cand11 cand10 vuelta hdr`

## Tras arrancar

`bash tools/tanda_candidato.sh` (sin sudo), y a mano:

1. `tools/tras_reinicio.sh` y `xnvg estado`; 0 Xid y ninguna línea `present stall`.
2. CUDA, con el visto bueno de Isaac al NVGRM cargado.
3. `tools/prueba/curioso.sh --cuda` (~12 min; `--solo-fallos` repite solo lo fallado).
4. Reposo y despertar, Mapas, HDR y menú del Dock.
5. Con `captura`: `bash tools/tanda/38-acc-captura.sh ~/xnu-nvg-work/captura`; FPS de Minecraft sin grabar y grabando (antes: Vulkan 357→292, OpenGL 142→117); abrir Minecraft desde Terminal y ver «NVIDIA 620.85.02» en el registro.
6. Todos los motores de IA (`~/Desktop/Motores`) y LocalMaxxer con DeepSeek V4.1 Flash (236 GB en NVMe; pedido por Isaac, 29-dic), grabando las apps en vídeo para la web.

En Sequoia no se puede probar nada en este Mac: solo lo que compile y pase en CI.
