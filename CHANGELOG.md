# Cambios de xnu-nvg

Rama de trabajo `claude/nvga-24H241` (macOS Sequoia 15.8.3, 24H241). Solo los cambios que se notan. El detalle está en los commits y en `k1-results/`.

## 17-dic-2026

**Arranques K1 desde el USB (reinicio2 a reinicio7), todos sin pánico**
- reinicio2: NVGA 0.6.43 (filas de 128 B) y la valla de la ISR de NVGRM (8da6b47).
- reinicio3: B2, AMFI encendido sin `amfi_get_out_of_my_way` y 0 rechazos de AMFI.
- reinicio6: tanda de 66 PASS y 0 FAIL reales, con UVM.
- reinicio7: NVGA 0.6.49, gamma por el display pipe validada.

**Pantalla (NVG-ACC / NVG-FBR)**
- NVGA 0.6.43: VRAM con las filas del driver (128 B) para las IOSurface de 64 B. Los planos van por la ruta directa y no por la copia P3.
- 0.6.44: registra por qué se rechaza un plano.
- 0.6.45: el RM decide la VRAM de las superficies (sin tope de 2 GiB) y las tablas crecen.
- 0.6.46–0.6.49: gamma por el display pipe (`IOAccelDisplayPipeGammaTable2`), con rango [0, 1] fijo y sin tablas oscuras. Arregla la pantalla negra de reinicio6.
- 0.6.47: un plano sin otro detrás se queda sus filas enteras.
- Menos boot-args: `nvgace`, `nvgfbgamma`, `nvgfbhdr`, `nvgfbxform` y `nvgaspm` van por defecto (`=0` los apaga).

**Metal (NVG-MTL / NVG-AIR)**
- WindowServer ya no cae con SIGILL al liberar muchas texturas: las liberaciones diferidas no se anidan (968f598).
- Se añaden los selectores de Metal de macOS 15 que faltaban.
- Se imitan, en vez de rechazarse:
  - stage-in de stride dinámico;
  - `attributeStride` de los ICB;
  - funciones enlazadas en pipelines mesh;
  - funciones object en ICB, con su memoria threadgroup.
- Unas 42 filas del historial del driver de referencia arregladas en sala limpia ([docs/COMPORTAMIENTOS-REFERENCIA.md](docs/COMPORTAMIENTOS-REFERENCIA.md)):
  - intrínsecos AIR (sinpi, sincos, gather_compare, mad_hi…);
  - reflexión de arrays de texturas;
  - vistas BGRA/RGBA;
  - heaps grandes por trozos.
- air2nvvm: clip distances de vértice, `is_function_constant_defined` fuera de inicializadores y tiempo lineal en kernels grandes. Una AIR corrupta da un rechazo con mensaje y ya no termina el proceso.
- Captura de shaders rechazados en apps (`tools/refused_shaders.sh`) y pruebas con píxeles de apps reales (`tools/pixeles`).

**Runtime (libnvg_abi)**
- Solo se rechaza lo que rechaza el RM o el driver de referencia (filas R2–R12 y T1–T17).
- Binds sparse en tabla dinámica (Angry Birds con Cmd+Tab).
- B6: root puede usar el driver solo en procesos de plataforma de Apple (`loginwindow`).
- B5: se rehace el dispositivo tras un Xid (`NVG_RECOVER=1`), con `recover_probe --fault` PASS en la GPU.

**OpenGL (NVGGL)**
- 5 entradas más servidas por NVIDIA.
- Firma B2 de NVGGL, NVGGL.loader y sus dylibs (`tools/install/b2_sign_extra.sh`).

**Apps**
- El vídeo de Apple Arcade en Angry Birds ya no parpadea.
- La app de Claude se ve completa.
- Ajedrez estable con el GL de NVIDIA.

**CUDA (no prioritario)**
- UVM sin pánico (dc9055a) y `cuInit` PASS.
- `munmap` parcial como en Linux.
- `P2P_CAPS_MATRIX` arreglado.
- Sigue el 801 del contexto primario. Pendiente: el `mmap` de `/dev/nvidia-uvm` del pool de semáforos.

## 15-dic-2026
- Tanda única: 56 PASS, 16 FAIL, 8 SKIP y 0 Xid.
- GL de NVIDIA en todo el sistema, con Firefox incluido.
- Rotación.
- Vídeo de Angry Birds sin negro.
- Detalle en [docs/historico/ESTADO-13-15DIC.md](docs/historico/ESTADO-13-15DIC.md).

## 13-14-dic-2026
- Escritorio acelerado estable.
- Angry Birds jugable.
- Vista Previa y QuickTime bien.
- BAR1 automático.
- Sueño y despertar por defecto.
- Detalle en el mismo archivo histórico.
