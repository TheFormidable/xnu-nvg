# metal/frontal/NVGMTLTileBindings.inc

Lo que la aplicación enlaza a la etapa tile de un encoder de render, para repetirlo en el kernel en
`dispatchThreadsPerTile:` (`NVGMTLTile.m`). Lo incluye ese fichero tras `enum`.

Debe ofrecer:
- Clase `NVGMTLTileStage` con campos públicos `pipeline` y los diccionarios, por índice (`NSNumber`): `bytes`
  (`NSData` copiado), `buffers` (`@[buffer, offset]`), `textures`, `samplers` (`@[sampler]` o `@[sampler, min, max]`),
  `tables`, `intersections`, `structures`, `threadgroup` (longitud).
- `static NVGMTLTileStage *tile_stage(id encoder)`: uno por encoder, creado al pedirlo y retenido por él
  (objeto asociado).
- Categoría `NVGMTLRenderCommandEncoder (TileBindings)` con los métodos `setTile*` y
  `setThreadgroupMemoryLength:offset:atIndex:` del protocolo `MTLRenderCommandEncoder`.

Comportamiento: `nil` borra el índice. Poner bytes borra el buffer de ese índice y al revés. `setTileBufferOffset:`
solo actúa si hay buffer. Las variantes con rango equivalen a llamar índice a índice (array `NULL` = `nil`; sin
`lodMin`, 0; sin `lodMax`, `FLT_MAX`). Memoria de grupo con offset distinto de 0: `[self refuse:]` con el motivo.

Prueba: sonda `metal/frontal/tools/nvgmetal_tile.m` (en tarjeta); en CPU solo compila.
