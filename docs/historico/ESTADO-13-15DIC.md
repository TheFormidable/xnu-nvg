# Estado del README del 13 al 15-dic-2026 (histórico)

Copia de la sección «Estado» del README antes de la actualización del 17-dic. No describe el estado actual.

## Estado (15-dic-2026)

**K1 de hoy (15-dic, 00:55 hora de Bogotá; `build/siguiente`, instalado con `tools/tanda_final.sh`; datos en `k1-results/tanda-20261215-005607` y `k1-results/diario-20261215-005607`):**
- **56 PASS, 16 FAIL, 8 SKIP y 0 Xid** en las 80 comprobaciones automáticas (`checks.txt`, una línea por función y fila de la auditoría). WindowServer estable todo el arranque (en reposo 3 % de CPU, memoria plana).
- Validado a ojo por Isaac: **rotación** (90/180/0) y **vídeo de Angry Birds** sin negro (barrera entre texturas de un mismo plano IOSurface, e9c2899).
- **OpenGL de NVIDIA en todo el sistema**: NVGGL publicado en `IOGLBundleName`, todas las apps salvo procesos del sistema usan el GL propietario; Firefox GPU Helper lo carga (VSBM 52,3 FPS, récord).
- Leído en la tarjeta por primera vez: BAR1 automático (8 GiB en 0x7c00000000 con write-combining), PCIe x8 8 GT/s, capacidad HDR del monitor, DPMS, captura de pantalla, desalojo con `NVG_PAGEABLE=1`.
- NVG-MTL: MetalTest 44/1 (solo `mesh_shader`, que necesita `NVG_MESH=1`), ICB 6/6, args 25/25, compute 44/44, Lanczos, BC3, YUV 4:2:2 sobre IOSurface, MetalFX espacial; vídeo VT con decodificador NVG: 59/59 cuadros idénticos y BGRA igual que el software. Shaders de WindowServer en GPU: 207/220 sin fallos y 13 sin pipeline, 0 Xid.
- **FAIL abiertos** (detalle y fila en [docs/AUDITORIA-REFERENCIA.md](../AUDITORIA-REFERENCIA.md), "K1 15-dic"): gamma (Night Shift sin commits), cola de VRAM/borrado por CE, utilización en PerformanceStatistics, AIR `raster_order_group` (S6), `amplification_id` (M10), `audit.metal` 3/10 por interpolación sin vertex (S10), RT 15/16 (M36), mesh-object (M11), texturas/caps (Memoryless y MSAA 2x), **caídas del Ajedrez** con el GL de NVIDIA (18 informes) y CUDA sin contexto primario (801). ASPM L1 falla por hardware (el puerto no lo admite).
- Paridad recalculada: % validado en GPU RMP 65, FBR 53, ACC 68, MTL 83 ([docs/PARIDAD-PORCENTAJE.md](../PARIDAD-PORCENTAJE.md)).

**Anterior (14-dic):**

**Validado en la tarjeta (K1 diario, 13-dic 21:35 hora de Bogotá; `k1-results/diario-20261213-213538`):**
- Escritorio acelerado: WindowServer compone con NVG-MTL y no cae en todo el arranque; flips por NVG-ACC → NVG-FBR; cursor por hardware.
- MetalTest 41/0 (micro 12/0, escena PASS). Launchpad ×3 y Centro de Control ×3 sin Xid; en uso normal, 0 Xid.
- Cambio de tasa de refresco 85→60→85 sin negro; rotación 90/0 (la compone WindowServer); **sueño y despertar por defecto** (`xnvgpm=0` lo apaga).
- **BAR1 automático**: sin `xnvgbar1`, NVG-RMP lo coloca por `_CRS` en 0x7c00000000 (8 GiB). PAT write-combining por defecto (subida 6,3 GB/s).
- **OpenGL de NVIDIA** en apps (#270): Ajedrez servido por el GL propietario (916/975 entradas, ~1,6 ms por cuadro).
- Fetch `[[color(n)]]` sin copias (`NVG_FETCH_LOCAL=1`) y paginación del driver (`NVG_PAGEABLE=1`): mismos resultados que la ruta por defecto; siguen opt-in hasta una medida de rendimiento.

**Validado en la tarjeta el 14-dic (tanda 0638: NVGA 0.6.38, NVGFB 0.1.11, NVGMetal da5cbb7b; `k1-results/ab-20261214-k1-14l`):**
- **Angry Birds Reloaded (Metal, Unity) jugable a pantalla completa**: se ve (antes negro), vídeo de Apple Arcade sin parpadeo, estrellas al ganar; 45/45 pipelines, 0 rechazos, 0 Xid, 0 command buffers fallidos en WindowServer. Confirmado a ojo por Isaac.
- Causas arregladas (todas generales, no por app): opcode S3 `0xc0a` (FSET con registro uniforme) que dejaba en placeholder el pipeline de composición de WindowServer; tabla de planos de NVGA dinámica (0.6.37, crece al doble, sin tope fijo como la referencia); `setBytes` de 0 bytes legal; textura en otro formato sobre un plano de IOSurface con los mismos bytes por fila (vídeo de Unity); `exp2/log2` en vertex como MUFU (estrellas); NVGA 0.6.38 vuelve a subir a VRAM una IOSurface escrita por CPU sin page-off (seed movido: el vídeo mostraba cuadros de hace 6 del pool; también el primer segundo gris de QuickTime); un plano de scan-out recién dado espera su primera escritura (0.6.36).
- Vídeo por el decodificador NVG dentro del proceso (Angry Birds: H.264/HEVC por NVGVideo); QuickTime sube las superficies sin huecos.

**K1 14-dic noche (tanda 0648/0650: NVGA 0.6.39 f01a81c6, NVGFB 0.1.11 8867c2ce, NVGRM 097398ee, NVGMetal 0650 fa7fb73b; `k1-results/k1-0646-1502`, `k1-0648-1643`):**
- MetalTest 41/0/7, sondas de capacidades 42/1/5 (solo `mesh_shader`), escena 163,66 FPS, 0 caídas. Desde ec4d5f4c/f6cdf5f6 se anuncian Common1-3, Mac2, BC y MSAA 4x.
- **Vista Previa**: dibuja (antes gris). Los kernels Lanczos de CoreImage traen la sección NVuc 60 (threadgroup estático grande); el oráculo pb52 dice que el driver lleva el tamaño solo en el estado +0x44 (7ea4ad66). Reflexión y stitcher de CoreImage: 90fdf146, 499a9635, 67b9acf.
- **QuickTime**: vídeo bien desde el primer cuadro (DPB que vaciaba FinishDelayedFrames, 561ab64; pool propio en el formato del cliente, 38425b1/8390640) y la barra de progreso ya no retrocede (señales P3 en orden, abbf357/19427af; generación P3, ed042b9). Confirmado por Isaac.
- **Pantalla de carga de Apple**: ya no retrocede (misma causa que la barra). La copia de la imagen GOP de bf2eb13a tumbaba el arranque (dirección física mapeada como virtual); arreglada en 8fc59f34 y apagada por defecto (`nvgbootshot=1` la enciende, sin validar).
- **Rotación**: NVGFB publica los bits del escalador (IOFBTransform 0x30) y CoreDisplay genera y aplica timings girados (4d8b7c75); volver a 0 al primer intento (2be98b41).
- **Ajedrez** (GL de NVIDIA), **Launchpad** y **WebGL en Firefox** (vsbm, d0d39ae: sample positions y depth-stencil state) funcionan. Blit BC en niveles menores que un bloque (09da40f).
- **Abiertos**: parpadeo del vídeo de Apple Arcade al entrar a Angry Birds (volvió con la 0648) y WebGL en Brave (vsbm). En la 0650 van el arreglo de constantes por etapa de air2nvvm (`--fc` que una etapa no declara) y las texturas sobre buffer de WindowServer por la ruta de copia (8f3cd55). Detalle de WebGL en [docs/WEBGL.md](../WEBGL.md). **Safari descartado**: su sandbox no deja mapear código de /Library/GPUBundles. Plan: [docs/TANDA-FUNCIONAL.md](../TANDA-FUNCIONAL.md); causas visuales: [docs/AUDITORIA-VISUAL.md](../AUDITORIA-VISUAL.md).

**Límites conocidos:** el driver exige filas de 128 B en imágenes lineales también con el pitch explícito, e IOSurface da 64 B, así que parte de las superficies de WindowServer va por la copia P3. El Xid 109 de la prueba ws_gpu (`fbs_slice_trilinear` de CoreImage) era de la prueba: leía rangos de bucle de una textura Private sin inicializar; ws_gpu ya rellena todas las texturas (no es del driver ni del escritorio). PCIe a x8 8 GT/s y sin ASPM L1 en el puerto.
**Nada se da por operativo sin validación física**; lo experimental va detrás de un selector. Detalle: [docs/PENDIENTES.md](../PENDIENTES.md) y [docs/PARIDAD-REFERENCIA.md](../PARIDAD-REFERENCIA.md).



## Estado (17-dic-2026, mañana)

**Arranque K1 desde el USB (17-dic, `reinicio2-usb`; datos en `k1-results/reinicio2-post-20261217-113136` y `k1-results/b6-g1-20261217`):**
- Sin pánico en todo el arranque (la valla de la ISR de NVGRM, 8da6b47, cierra el pánico del 15-dic). Cargados NVGRM y NVGDisplay 620.70.06, NVGAccelerator 0.6.43 y NVGFramebuffer 0.1.11; WindowServer compone con NVGMetal (bundle firmado con la CA de B2) e importa las IOSurface por NVGA.
- Tanda de pruebas (`tools/tanda/NN-*.sh`): **65 PASS, 4 FAIL, 13 SKIP**. FAIL: gamma sin commits (nada cambió la LUT), captura de pantalla casi vacía, 1 Xid 109 que era de la sonda `recover_probe` de otro hilo, y 13 rechazos de `IMPORT_OBJECT_FROM_FD` (0x3d06) en WindowServer.
- **Filas de 128 B** (causa 2 de la auditoría del 17-dic): NVGA 0.6.43 da VRAM con las filas que pide el driver a las IOSurface de 64 B por fila, y NVGMetal las usa por la ruta directa (P1) en vez de la copia P3. `37-acc-pitch` PASS: 0 texturas de WindowServer por P3 a causa del pitch (475 el 12-dic). NVGA 0.6.44 añade el registro de por qué se rechaza un plano (va en el próximo arranque).
- **B6**: `loginwindow` (root) abre NVGMetal. Root solo puede usar el driver si el proceso es de plataforma de Apple, con firma válida y en `/System` o `/usr` (`native/nvg_root.h`); los demás procesos root siguen rechazados.
- **B5**: `recover_probe --fault` PASS en la GPU. Tras un Xid real, NVGMetal rehace el VkDevice con las mismas direcciones GPU y de CPU y los mismos bytes, y WindowServer sigue vivo. Es opt-in (`NVG_RECOVER=1`), [docs/B5-RECONSTRUIR.md](../B5-RECONSTRUIR.md).
- La app de Claude se ve completa (fila C2, resuelta).

**Entrega de usuario `final13` (17-dic, sin reinicio):** NVGMetal, NVGGL, NVGGL.loader y NVGVideoDecoder firmados con B2. Tanda de usuario **52 PASS, 0 FAIL, 3 SKIP** (`k1-results/final13-20261217-123216`). Se instala con `sudo tools/tanda_final.sh instalar build/final13`; sin kexts en la carpeta no pide reiniciar, basta con volver a abrir las apps.

**Preparado, pendiente de arranque:**
- **B2, AMFI encendido** (`k1-results/reinicio3-prep`): segundo arranque desde el USB con AMFIAnchor y sin `amfi_get_out_of_my_way`. Cada ELF de NVIDIA va con un gemelo Mach-O firmado ([docs/B2-AMFI.md](../B2-AMFI.md)).
- **B1/B4, disco interno con guardia de arranque**: el `plan` pasa en el Mac. Se instala solo con el OK de Isaac y después de que el USB arranque bien ([docs/B1-B4-INTERNO.md](../B1-B4-INTERNO.md)).

**Herramientas nuevas (17-dic):**
- `tools/pixeles`: abre apps reales (Vista Previa, Firefox, QuickTime, TextEdit, Ajedrez, Calculadora, Ajustes, Angry Birds) y juzga lo que se ve en pantalla con la captura del sistema. Última pasada con todas las escenas (`pixeles-20261217-114657`): Firefox (CSS, canvas, WebGL, vídeo), QuickTime H.264/HEVC, TextEdit, Ajedrez, Calculadora y Ajustes PASS. Vista Previa PASS después, en `pixeles-20261217-121209`.
- **Captura de shaders rechazados**: cada etapa que air2nvvm o el compilador rechaza en una app se guarda (`.air` + `.job`). `tools/refused_shaders.sh recoger` la junta en el Mac y `repetir` la traduce en la nube. En uso real (17-dic) salieron 44 etapas (`k1-results/vissum-20261215/real-17dic`). Los arreglos de clip distances y function constants ya están en la rama.

