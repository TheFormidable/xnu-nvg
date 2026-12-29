# Próximo paquete (29-dic-2026)

Base instalada: `cand10` (`df2e75b2`, macOS 26.7.5). Lo abierto está en [PENDIENTES.md](PENDIENTES.md).

## Entra desde `df2e75b2`, sin instalar

- NVGMetal: cuando NGX (DLSS) no carga, el registro dice el motivo real (`b2176936`).
- `tools/reinicio.sh`: el paquete lleva `libstdc++` y `libgcc_s`; sin ellas NvAPI no carga y no hay voltaje (`3dceb4a8`).
- `tools/tanda_candidato.sh` ya no salta CUDA al responder «s…», y `xnvg estado` da 25G450 por probada (`9b9cf166`).
- NVGMetal: descriptores de textura y demás con sus campos nuevos (`fcc57037`, `c2335ea4`); CI en verde, sin probar en el Mac.

## Tras arrancar

`bash tools/tanda_candidato.sh` (sin sudo), y a mano:

1. `tools/tras_reinicio.sh` y `xnvg estado`; 0 Xid y ninguna línea `present stall`.
2. CUDA, con el visto bueno de Isaac al NVGRM cargado.
3. `tools/prueba/curioso.sh --cuda` (~12 min; `--solo-fallos` repite solo lo fallado).
4. Reposo y despertar, Mapas, HDR y menú del Dock.

En Sequoia no se puede probar nada en este Mac: solo lo que compile y pase en CI.
