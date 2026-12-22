# 12. F4: WindowServer sobre NVGMetal

> **Nota (22-dic-2026):** Documento de diseño de principios de diciembre: explica por qué está hecho así, pero sus frases sobre lo que falta o no se ha probado ya no valen. El estado actual está en el [README](../../README.md) y lo que falta en [PENDIENTES](../../docs/PENDIENTES.md).

**Paquete P10 de NVGMetal** (hito "escritorio acelerado + juego Metal", fase F4) · rama `claude/nvgmetal-p10-ws` sobre
`claude/nvgmetal-m3` · **Estado:** preparado y probado en la nube; nada de esto se ha ejecutado en la tarjeta.

Leyenda (la de NVGA): **[DF]** demostrado físicamente, **[DC]** demostrado en CPU, **[C]** leído en código o binario,
**[H]** hipótesis, **[P]** pendiente.

Reglas que valen para todo F4: WindowServer no se modifica de forma experimental (ni librerías inyectadas, ni binarios ni
ajustes cambiados), no se simula nada, no se quita ninguna validación y no se anuncia ninguna capacidad que la GPU no
tenga. Lo que hace falta saber de WindowServer sale del log de NVGMetal y de ioreg de NVGA.

## 1. La cadena entera

| paso | quién | qué | estado |
|---|---|---|---|
| 1 | app | `CAMetalLayer.nextDrawable`: CoreAnimation crea la IOSurface y pide la textura con `newTextureWithDescriptor:iosurface:plane:` | [P] (sonda `nvgmetal_present`) |
| 2 | NVGMetal (P4) | GRANT de NVGA, import OPAQUE_FD, imagen LINEAR sobre la VRAM del plano (`README-present.md`) | [DC] |
| 3 | NVGMetal (P2, P4) | render en la textura; en el commit: refresh si cambió el seed, `HOLD_OPEN` + `DIRTY` del plano escrito | [DC] |
| 4 | NVGMetal (P4) | `presentDrawable` al quedar *scheduled* (holds ya abiertos) → transacción de CoreAnimation a WindowServer | [DC]/[P] |
| 5 | WindowServer | textura de la misma IOSurface con su propio GRANT (NVGA da una sola VRAM por plano, sin copia) | [P] |
| 6 | WindowServer | compone con los shaders de QuartzCore/SkyLight/CoreImage (§2) en su búfer de pantalla | [P] |
| 7 | NVGA (F4, 7c7eea8) | el búfer de pantalla es plano **del compositor** (WindowServer lo llevó primero a la GPU): solo WindowServer lo retiene | [DC] |
| 8 | NVGA (A5) | el búfer es de scan-out si en su **primer** GRANT mide el modo activo, es pitch con fila múltiplo de `pitch-align` y es 'BGRA', 'RGBA' o 'RGhA' | [DC] |
| 9 | SkyLight → NVGA (A5) | transacción de `IOAccelDisplayPipe` → `NVGADisplayPipe::performTransaction` → `nvga_present_submit` | [P] (A5 §10: si la familia crea pipes para NVGFB) |
| 10 | NVGA (A5) → NVGFB | flip en vblank: tras el CANCEL del hold (v1) o con la espera del semáforo en el hardware de pantalla (v2) | [DC] (`nvga_ctl flip` pendiente en tarjeta) |

*Direct-to-display* (juego a pantalla completa): WindowServer pasa la IOSurface de la app al pipe sin componer. Ese plano
es de la app, que sí puede retenerlo: su hold es lo que impide que salga un cuadro a medio pintar (NVGA-A4 §10).

### Lo que P10 añade en NVGMetal

- **Censo de WindowServer desde el propio NVGMetal** (`frontal/NVGMTLWindowServer.m`): en el compositor (proceso
  `WindowServer` con uid < 500, la misma prueba que NVGA) cada función que se pide a una librería se registra una vez
  por nombre y constantes de función: `NVGMetal: ws function NOMBRE fc=VALORES` (o `: NOT IN THE LIBRARY`). Los rechazos
  ya salen con su motivo (`NVGMTLError`). En cualquier otro proceso no registra nada. Se lee con
  `log show --last boot --predicate 'process == "WindowServer" AND eventMessage CONTAINS "NVGMetal: ws "'`.
- **Holds en planos del compositor** (`core/nvg_present.c`): NVGA ABI 1.3 responde `NVGA_ST_COMPOSITOR` (0x8000000a) a un
  hold de otra tarea sobre un plano de WindowServer; NVGMetal lo cuenta en `holds_compositor`, con su línea de log, y la
  escritura se hace igual. `NVGA_ST_NOT_OWNER` (grant perdido, o el caso del compositor en un NVGA anterior a 1.3) va
  aparte a `holds_not_owner`. Prueba de host 4b en `test_present.c` (los dos casos). En ioreg, NVGA publica
  `nvga-holds-refused-compositor` desde el primer rechazo (sin la clave, 0).

## 2. Shaders del sistema

Cobertura en CPU (air2nvvm + compilador de NVIDIA 620.70.06, sin GPU), macOS 25G342, datos en
`/mnt/project-files/hito-escritorio/cobertura-shaders/compilador-nvidia/`: SkyLight 31/31, QuartzCore 164/180,
CoreImage 51/60. **En QuartzCore solo quedan los 16 kernels con `air.imageblock`, y cada uno tiene un gemelo sin tile
que ya compila:**

| rechazados (imageblock) | gemelos que compilan |
|---|---|
| `tile_downsample_{1,2,4,8}` | `downsample_{4,6,8}_frag_{lpf,lph}`, `downsample_blur_{2,4}_frag_*`, `downsample_blur_vert_*` |
| `tile_simd_blur_{5,7,11,15,19,23,27}` | `narrow_blur_{7,11,15,19,23,27}_frag_*`, `single_pass_blur_3_*` |
| `tile_average_luma`, `tile_average_luma_quad` | `compute_average_luma`, `compute_sum_luma` |
| `variable_blur_copy_base_mip_compute`, `variable_blur_downsample_compute`, `variable_blur_downsample_compute_agx2` | `variable_blur_downsample_frag_*`, `variable_blur_clamp_downsample_frag_*`, `variable_blur_frag_*`, `variable_blur_vert_*` |

Los imageblocks en kernels son de las familias Apple4 y posteriores; NVGMetal no las anuncia (hilo "Anunciar
capacidades honestas en NVGMetal"), igual que una GPU AMD o Intel de Mac, y WindowServer funciona en esas GPUs. Por eso
**[H]**: con familias honestas QuartzCore elige los gemelos y nunca pide los 16. El rechazo se queda como está (es
correcto: no hay memoria de tile). El censo del §1 lo confirma o lo desmiente en el primer K1 de F4. Si WindowServer
pidiera alguno, la bajada legítima es la memoria threadgroup (en un kernel, un imageblock es memoria threadgroup con
forma de bloque de píxeles; el traductor de la referencia lo hacía así para MPS), y se haría con el hilo AIR→NVVM, sin anunciar
familias Apple.

Pendiente de shaders, sin nada que ver con imageblocks:

- **Constantes de función reales [P].** La cobertura se hizo con `--fc-default` (todas a 0). QuartzCore especializa
  `fixed_vert_*`/`fixed_frag_*` y otros con valores propios. NVGMetal pasa los reales (`--fc`, por índice y por nombre);
  el censo da la lista exacta de combinaciones para repetir la cobertura en CPU con ellas antes de ponerlas en GPU.
- **Layouts fijos [P].** Los pipelines de NVGMetal usan los layouts fijos (cómputo {bandas, vacío, heap}, gráficos
  {vértice, fragmento, heap}); sus reglas, `layout.txt` y estado S3 salen de la ronda pb41 (PASS en el 13.º K1) y los
  deriva el hilo AIR→NVVM. Sin ellos NVGMetal rechaza los pipelines (con motivo): es requisito de F4.
- **pb42 y layout gráfico [P, AIR→NVVM].** El estado S3 de cómputo con texturas, samplers y heap (hoy m3 solo acepta
  kernels de tabla, push y threadgroup) sale de la ronda pb42, y nvg_shader tiene que resolver el layout gráfico.
  Ambos son requisito de F4.
- CoreImage: `is_null_texture` (6) y atómicos threadgroup (3) siguen en AIR→NVVM; WindowServer usa CoreImage solo en
  filtros concretos.

## 3. Requisitos antes del K1 de F4

1. F2: render de NVGMetal validado en GPU (sonda `nvgmetal_render`) con los layouts de pb41.
2. F3: `nvgmetal_present` PASS en tarjeta (apps con `CAMetalLayer` compuestas por WindowServer por CPU).
3. A5: `sudo nvga_ctl flip` PASS (NVGA-A5 §11).
4. A6: `nvga_ctl publish` PASS con NVGMetal publicado.
5. Armado persistente de la pantalla de NVGA: `sudo nvga_ctl present on|off` (NVGA 0c3144d, PR #74; ioreg `nvga-present`
   da `armed`, `armed-by`, `arms`, `disarms`; solo `off` o la parada del kext lo quitan). Paso F4 en NVGA-A5 §11.
6. NVGMetal instalado en `/Library/GPUBundles/NVGMetal.bundle` (hilo "Instalar NVGMetal en GPUBundles").

## 4. Secuencia K1 de F4 (la ejecuta el coordinador; sudo solo Isaac)

Arranque K1 desde el stick con `nvga=1 nvgaccel=1 nvgfb=1` y `-v`. El arranque normal no se toca.

1. Antes del login, por SSH: `nvga_ctl publish` y `ioreg -r -c NVGAccelerator -l | grep -E 'nvga-|Metal|IOGL'` (guardar).
2. Login. `sudo nvga_ctl metal on` y `sudo nvga_ctl present on`; `nvga_ctl publish` → PASS en 3; `nvga-present` con `armed`.
3. Cerrar sesión y volver a entrar (WindowServer lee el plugin y `IOAccelDisplayPipeCapabilities` al arrancar).
4. Usar el escritorio 2 minutos: mover ventanas, abrir el Dock y una ventana con blur (Centro de control).
5. Recoger, sin tocar WindowServer:
   - `log show --last boot --predicate 'process == "WindowServer" AND eventMessage CONTAINS "NVGMetal"'` (censo,
     rechazos, caps);
   - `log show --last boot --predicate 'eventMessage CONTAINS "NVGA: compositor"'` (WindowServer registrado como
     compositor);
   - `ioreg -r -c NVGAccelerator -l` (`nvga-present`: `pipe-transactions`, `swap-presented`, `flip-waits`,
     `flip-not-scanout`, `pool-misses`; `nvga-holds-refused-compositor` en el acelerador);
   - PID de WindowServer antes y después (`pgrep WindowServer`) y Xid del kernel.
6. Salida: `sudo nvga_ctl metal off`, `sudo nvga_ctl present off`, cerrar sesión. Si WindowServer cae en bucle, reiniciar al disco normal.

**PASS de F4:** WindowServer con el mismo PID desde el paso 3, escritorio visible y fluido, `pipe-transactions` y
`swap-presented` creciendo, `flip-not-scanout` = 0 con el búfer del modo, 0 Xid, ningún rechazo de NVGMetal en
WindowServer (o cada uno explicado y con su gemelo usado), censo guardado en `/mnt/project-files/hito-escritorio/f4/`.

## 5. Lo que la referencia hacía en WindowServer y queda para después de medir

Código propio de la referencia ya importado en `metal/reuse-own/` (sin usar todavía): `nvmtl_ws_capture.h` (trabajo fuera del hilo
principal de WindowServer mientras se comparte pantalla) y `nvmtl_zero_scan.h` (superficie toda a cero limpiada en GPU
en vez de subirla). Se activan solo si el K1 de F4 muestra el coste que resolvían; no se meten a ciegas.
