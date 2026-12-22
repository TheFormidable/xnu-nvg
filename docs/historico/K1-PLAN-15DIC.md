# K1: instalar, arrancar, probar y volver atrás (estado 19-dic-2026)

**Arranque actual: reinicio11-usb.** Cada arranque se prepara en `k1-results/reinicioN-prep/LEEME.md`, con su comando único, sus pruebas y su vuelta atrás. El de reinicio11: `cd ~/xnu-nvg-work/wt-diario && sudo tools/tanda_final.sh instalar build/reinicio11-usb && sudo tools/install/b2_usb.sh /Volumes/EFI && sudo tools/vulkan-apps.sh --install` y reiniciar con F12 → USB. Después: `tools/tanda_final.sh pruebas </dev/null` y `tools/tanda_final.sh apps`. El disco interno (B1/B4) no se instala por ahora (Isaac, 17-dic).
**reinicio11-usb (18-dic, 21:40), revisión sin GPU:** 4 kexts, UVMFault=1, final41 0efa3e6d, 0 Xid, 0 pánicos, VRAM en reposo 1202/7759 MiB (antes 3082), memoria aparcada devuelta 6/6 (`k1-results/reinicio11-post-20261218-214219`); la tanda sigue pendiente porque CUDA ocupa la GPU.
**Último K1 con resultados (18-dic, reinicio10-usb):** tanda 74/0/13, compute 63/63, reflect 25/25, 0 Xid y 0 pánicos (`k1-results/reinicio10-post-20261218-142850`). Antes: reinicio9 (cambio de Hz), reinicio7 (gamma) y reinicio3 (B2). Boot-args: `-nvkmsnosmooth ipc_control_port_options=0 -v keepsyms=1 debug=0x100 xnvg=1 xnvgcrumb=1`.
**La RC no tiene sudo**: Isaac pega los comandos de instalación. Las piezas de usuario (NVGMetal, NVGGL, VT) se cambian sin reiniciar: `tanda_final.sh instalar` sin kexts en la carpeta no pide reinicio. Si un NVGRM nuevo deja negro al arrancar (como la 0647), volver atrás y no usar `nvgbootshot=1`. Safari descartado (sandbox).

Guía única del arranque físico. Objetivo: comprobar **todos** los pendientes de [PENDIENTES.md](PENDIENTES.md) en **un solo reinicio**.
Rama `claude/nvga-24H241`. Los comandos de compilación los ejecuta el hilo del Mac; los de instalación (sudo) y prueba los lanza Isaac. Todo es copiar y pegar.
**Reiniciar siempre desde el menú Apple** (los apagados forzados con pantalla negra corrompen APFS). Mínimos reinicios: exprimir el log de cada arranque.

K1 = arrancar desde un USB OpenCore **separado** (F12; su partición se monta ahora como `/Volumes/EFI`, antes `NVUVMEXP`: pasar el punto de montaje como último argumento de `k1_usb.sh`). El disco interno, su EFI y su OpenCore no se tocan; recuperar = arrancar sin el USB.

## Fase A · Desde el disco normal

**A1. Compilar** (solo CPU, `~/xnu-nvg`; `git pull` solo si la rama avanzó). Los nombres bajo `build/` son libres; aquí se usa un sufijo por versión (`-k1plan3` es el último):

```bash
cd /Users/ike/xnu-nvg && git pull --no-edit origin claude/nvga-24H241 \
&& bash kernel/k1/build_kext.sh vendor-local/ogkm620 build/nvgrm-k1plan3 --uvm \
&& bash kernel/display/build_kext.sh vendor-local/ogkm620 build/nvgrm-k1plan3 build/nvgdisplay-k1plan3 \
&& bash kernel/accel/kext/build_kext.sh vendor-local/ogkm620 build/nvga-k1plan2 \
&& bash kernel/nvgfb/build_kext.sh target vendor-local/ogkm620 build/nvgfb-k1plan2 \
&& bash metal/frontal/build_macos.sh build/nvgmetal-k1plan2 && bash metal/install/make_bundle.sh build/nvgmetal-k1plan2 build
```

Cada uno debe acabar en `BUILD PASS` (NVGA: vtables 0 errores y `host_check` PASS; NVGFB: `kmutil` resuelve todos los símbolos; NVGMetal: `nvgmetal_install.sh check` PASS). Entorno desde cero: [BUILD-INDEPENDIENTE.md](../BUILD-INDEPENDIENTE.md).

**A2. Instalar** (Isaac, con sudo; cada uno guarda copia y se puede deshacer):

```bash
sudo /Users/ike/xnu-nvg/kernel/accel/kext/install_auxkc.sh install /Users/ike/xnu-nvg/build/nvga-k1plan2 \
&& sudo bash /Users/ike/xnu-nvg/kernel/nvgfb/mac/aux_nvgfb.sh install /Users/ike/xnu-nvg/build/nvgfb-k1plan2/target/NVGFramebuffer.kext \
&& sudo /Users/ike/xnu-nvg/metal/install/nvgmetal_install.sh install /Users/ike/xnu-nvg/build/nvgmetal-k1plan2/install/NVGMetal.bundle
```

Comprobar sin sudo (debe decir el bundle nuevo y ningún `STOP`): `/Users/ike/xnu-nvg/metal/install/nvgmetal_install.sh status`.
El firmware GSP se instala una vez: `sudo kernel/k1/install_firmware.sh <NVIDIA-Linux-x86_64-620.70.06.run o carpeta>`.

**A3. USB K1.** NVG-RMP (`XnuNvgRM.kext`, build `nvgrm-k1plan3`, UUID 39A95089: lleva la lectura de PAT y PCIe) y NVG-DSP van por `Kernel → Add` del USB, con `kernel/k1/k1_usb.sh k1 build/nvgrm-k1plan3 --display build/nvgdisplay-k1plan3 --with "xnvgbar1=0x7c00000000"` (o copiando el kext a `/Volumes/EFI/EFI/OC/Kexts/XnuNvgRM.kext`; copia previa `XnuNvgRM.kext.before-pat`). Comprobar con `kernel/k1/k1_usb.sh status`. El kext debe ser el de la familia `k1uvm-acc` (`--uvm` + #100 `nvgRmNewClient`), que es lo que compila la rama; con `k1uvm-zero` WindowServer no tiene ICD.

Boot-args:

| | boot-args |
|---|---|
| mínimos | `-v xnvg=1` (`xnvg>=1` enciende NVGA, NVGAccelerator y NVGFB; `nvgfbearly`, `nvgahold` y `nvgadesk` son ya el comportamiento por defecto) |
| línea actual del USB (copia anterior: `config.plist.before-minimal`) | `-nvkmsnosmooth amfi_get_out_of_my_way=0x1 ipc_control_port_options=0 -v keepsyms=1 debug=0x100 xnvg=1 xnvgcrumb=1 xnvgbar1=0x7c00000000 nvgace=1 nvgfbgamma=1 nvgpatwc=1` (desde el 12-dic 04:51 lleva `nvgpatwc=1`; copia anterior: `config.plist.before-patwc`) |
| emergencia (`=0` apaga) | `nvga=0`, `nvgaccel=0`, `nvgfb=0`, `nvgfbearly=0`, `nvgahold=0`, `nvgadesk=0` |
| opt-in, solo para su prueba | `nvgfbgamma=1` (B5). `nvgpatwc` ya no hace falta: el WC de BAR1 va por defecto (`nvgpatwc=0` lo apaga) |

**Paridad 13-dic (opt-in, sin validar en la tarjeta; una prueba cada uno, en este orden):**

| Interruptor | Qué enciende | Cómo se comprueba | Vuelta atrás |
|---|---|---|---|
| quitar `xnvgbar1` | BAR1 colocado por `_CRS` del puente (NVG-RMP) | log `bar1-auto` con base 0x7c00000000 y WS dibujando igual | volver a poner `xnvgbar1=0x7c00000000` |
| `nvgaspm=1` | ASPM L1 en puerto y GPU | `ioreg -l | grep xnvg-aspm`; 0 Xid en 10 min | quitarlo |
| (por defecto desde 14-dic) | suspensión con VRAM retenida + NVGFB deja dormir (validado K1 13-dic 13:20, #266) | `pmset sleepnow`, despertar: escritorio vuelve, `xnvg-pm`, log "suspend: N MiB" | `xnvgpm=0` (vuelve a impedir el sueño) |
| `nvgfbhdr=1` | HDR10 emitido si el monitor anuncia PQ | MP242L es SDR: debe seguir en SDR (rechazo limpio) | quitarlo |
| `nvgfbxform=1` | rotación en Pantallas (la compone WindowServer; el log dice `validateDetailedTiming ... OK` y `rotated timing`) | girar 90°, volver a 0° | quitarlo |
| `nvgfbdsr=1` | modos 1,5x y 2x | elegir 2880x1620, comprobar escalado | quitarlo |

**Datos que faltan para cerrar la paridad (13-dic):** spindump en el cuelgue de detach/apagado (`sudo spindump -notarget 10`);
con `NVG_PAGEABLE=1` el log `NVG_HEAP32_*_REFUSED` (reserva de VA del desalojo de residencia); oráculos pb53/pb54 de ICB por
GPU (metal/core/README-icb.md "Phase 2"). Todo el K1 en un comando guiado (automático + pruebas a mano con Enter): `/Users/ike/xnu-nvg/tools/k1_13dic.sh`; solo la parte de paridad: `/Users/ike/xnu-nvg/tools/k1_paridad.sh` (deja `k1-results/paridad-<fecha>/summary.txt`).

**Rendimiento frente a Linux (14-dic):** `/Users/ike/xnu-nvg/tools/k1_rendimiento.sh` (sin sudo): ws_gpu y MetalTest (sin metalfx) por defecto y con la ruta vieja (`NVG_FETCH_LOCAL=0 NVG_PAGEABLE=0`), y la traza D5 por fases (`NVG_CB_TRACE=1`: entrega al hilo de envío, vkQueueSubmit2, GPU+despertar, manejadores). Desde el 14-dic va por defecto el fetch sin copias en las apps; en WindowServer vuelve a las copias desde la tanda posterior a NVGFB 0642 (Launchpad transparente; `NVG_FETCH_LOCAL=1` lo fuerza) y la paginación del driver en apps de usuario (no WindowServer; `NVG_PAGEABLE=0/1`). Comprobar a ojo que el escritorio dibuja igual. El kext NVGRM hace crecer el pool atómico (contador `pool_grows`).

`nvgfbvrr` ya no hace falta (el MP242L no tiene VRR). Lo opt-in de NVG-MTL va por entorno de la app: `NVG_VRAM_GATE=1`, `NVG_PAGER=1`, `NVG_PAGEABLE=1` (`NVG_TEXEL_BUFFER` va por defecto desde el K1 del 12-dic; `=0` lo apaga), `NVG_S3_DUMP_REFUSED=<dir>`.

**A4. Apagado limpio**: menú Apple → Reiniciar; arrancar K1 desde el USB (F12).

## K1 de uso diario (auditoría 14-dic): un solo comando

`/Users/ike/xnu-nvg/tools/k1_diario.sh` (sin sudo salvo la contraseña del sueño, una vez). Encadena: pitch de IOSurface (`tools/iosa`: ¿puede WindowServer recibir filas de 128 B y saltarse la copia P3?), `k1_todo.sh`, `k1_rendimiento.sh` (PR #274), `k1_paridad.sh`, pruebas a mano con Enter (Launchpad ×3, Centro de Control, Ajedrez con el GL de NVIDIA #270, vídeo H.264 #271, tasa 85→60→85; cada ventana se cruza sola con el log), `k1_auto.sh` (rotación + sueño, ahora por defecto) y el recuento de Xid/caídas de WS del arranque. Deja `k1-results/diario-<fecha>/pasos.txt`.
Boot-args recomendados para ese K1 (prueban a la vez lo opt-in): quitar `xnvgbar1` y añadir `nvgaspm=1 nvgfbhdr=1 nvgfbxform=1`. Si algo falla, vuelta atrás de la tabla "Paridad 13-dic". Al apagar, si se cuelga: `sudo spindump -notarget 10` antes de forzar.

Preparado el 14-dic 02:30Z (Mac, worktree `~/xnu-nvg-work/wt-diario`, rama local `k1-diario` = b742910 + #271 + #272 sin push; todo BUILD PASS; el bundle de juegos wt-ab271 está contenido). Instalado por Isaac:

```bash
W=/Users/ike/xnu-nvg-work/wt-diario; sudo $W/kernel/accel/kext/install_auxkc.sh install $W/build/nvga-diario \
&& sudo bash $W/kernel/nvgfb/mac/aux_nvgfb.sh install $W/build/nvgfb-diario/target/NVGFramebuffer.kext \
&& sudo $W/metal/install/nvgmetal_install.sh install $W/build/nvgmetal-diario/install/NVGMetal.bundle
cd $W && D=$(diskutil list external physical | awk '/EFI/{print $NF; exit}') && sudo diskutil mount $D \
&& V=$(diskutil info $D | sed -n 's/^ *Mount Point: *//p') \
&& sudo kernel/k1/k1_usb.sh k1 build/nvgrm-diario --display build/nvgdisplay-diario --with "nvgace=1 nvgfbgamma=1 nvgaspm=1 nvgfbhdr=1 nvgfbxform=1" "$V" \
&& kernel/k1/k1_usb.sh status "$V"
```

En K1: `/Users/ike/xnu-nvg-work/wt-diario/tools/k1_diario.sh`.

**Resultado (13-dic 21:35):** todo OK salvo lo que se lista en PENDIENTES "K1 diario". `xnvgbar1` ya no hace falta (BAR1 automático validado) y el sueño va por defecto. Siguiente K1: misma secuencia con NVGA 0.6.35 + NVGMetal de `claude/nvga-24H241` (FSET/SULD, `MAP_JIT` corregido) y Angry Birds a pantalla completa como prueba extra. Vuelta atrás de NVGMetal: `sudo "/Library/Application Support/xnu-nvg/nvgmetal-backups/20261214T023007Z/restore.sh"`; NVGA: `sudo "/Library/Application Support/xnu-nvg-backup-20261213-212939.iJTF/restore.sh"`; NVGFB: copia en `/Library/Application Support/xnu-nvg/aux-backup-20261213-212942`. `~/xnu-nvg` del Mac tiene un merge a medias (conflictos en `metal/video/gpu/vthw.m` y `metal/video/vtplugin/NVGVideoDecoder.c`): limpiarlo tras el K1.

## Fase B · En K1 (~10 min con el escritorio puesto)

Antes de cada prueba **apuntar la hora** (reloj de la barra): cada fallo se busca luego por esa hora.

| # | Prueba | Qué esperar | Cubre (PENDIENTES) |
|---|---|---|---|
| B1 | Esperar 1 min con el escritorio quieto | WindowServer ~3 % CPU (`top -l 2 -n 5 -o cpu`); ~300 % = compone por software. `nvga-copy-stats`: `page-on-calls` casi 0 | 0.2 |
| B2 | Abrir **Launchpad** 3 veces | WS no cae, sin `Xid` | 0.4 |
| B3 | App de Claude: respuesta larga y ver si se actualiza; menús de Finder y otra app. **Si algo no refresca, anotar la hora exacta y no cerrar nada** | Se actualiza; si no, cruzar hora con el log y los rechazos de import | 0.1 |
| B4 | Ajustes → Pantallas: cambiar la tasa **una vez** (85 → 60 → 85) | Imagen vuelve; en el log `NVGA: pipe: mode change, N pending and M queued transactions completed without waiting`. Si queda negra: esperar 20 s sin tocar, ejecutar `k1_collect.sh` por SSH; emergencia: desenchufar y volver a enchufar el HDMI | 0.3 |
| B5 | Night Shift, activar y quitar | Pantalla se calienta y vuelve; `gamma-commits` sube, `gamma-fails` = 0 | FBR gamma |
| B6 | Mover el ratón sobre ventanas y Dock | Cursor visible, sin parpadeo; `cursor-commits` sube, `cursor-fails` = 0 | FBR cursor |
| B7 | Centro de control y vídeo 30 s | Anotar si aparece `Xid 69`; Safari no usará GPU (sandbox) | 0.5 |
| B8 | Si se cuelga o el cierre no termina: `sudo /Users/ike/xnu-nvg/tools/k1_collect.sh --spin 30` **antes** de forzar nada | Spindump del detach de XnuNvgRM | RMP detach |
| B9 | Opcional, puerta de VRAM (app Metal desde Terminal, no WS): `NVG_VRAM_GATE=1 <app que llene VRAM>` | Líneas `SPILLED … soft VRAM gate`, sin -2 | MTL puerta |
| B10 | PAT: la lectura 11-dic dice UC- (`xnvg-pat` = `0x0007010600070106`), así que toca un segundo K1 con `nvgpatwc=1` | `entry 6 = WC (put back)` y subida a VRAM más rápida; si inestable, quitar el boot-arg | RMP PAT |
| B11 | MetalTest desde Terminal, sin sudo: `/Users/ike/xnu-nvg/tools/k1_metaltest.sh` y después `tools/k1_oracles.sh` (ahora corre pb50 y pb51; ver Teselación abajo) | Cinco pruebas con `NVG_S3_DUMP_REFUSED`; resultados en `k1-results/metaltest-<fecha>/` y `oracles-<fecha>/`. MetalFX aborta el proceso entero: no ponerlo en `--only` | MTL, AIR |

Lecturas de solo lectura tras el arranque:

```bash
ioreg -rxw0 -c XnuNvgRM | grep -E 'xnvg-pat|xnvg-pcie'; ioreg -rxw0 -c NVGFramebuffer | grep -E 'nvg-hdr|gamma-|cursor-|vbl-|nvgfb-flips'; ioreg -rxw0 -c NVGAccelerator | grep -E 'pace-|nvga-copy-stats|pipe-transactions'
```

`xnvg-pcie` x8 a 8,0 GT/s es el techo medido de esta plataforma (Ryzen 5 5500 = PCIe 3.0; x8 frente a x16 es de ranura/BIOS). `nvg-hdr` debe ser `none` (monitor SDR).

**Todo lo automático en un comando** (sin sudo, con el NVGMetal instalado: PAT/PCIe, MetalTest completo sin MetalFX, micro, escena y `k1_collect.sh`): `/Users/ike/xnu-nvg/tools/k1_todo.sh`. Deja `k1-results/todo-<fecha>/`.

## Fase C · Recoger todo (un comando)

Nada más iniciar sesión tras las pruebas (o justo tras un fallo, antes de reiniciar):

```bash
/Users/ike/xnu-nvg/tools/k1_collect.sh 45
```

Escribe `~/xnu-nvg-work/k1/collect-<fecha>/summary.txt` y un `.tgz`: kexts cargados, propiedades de ioreg, contadores del log (Xid, SPILLED, VRAM -2, rechazos de import, selectores que faltan, `stalling for detach`), informes de caída y CPU de WindowServer. Pegar `summary.txt` en el hilo; subir datos a `k1-results/`.

## Fase D · Volver atrás

```bash
sudo bash /Users/ike/xnu-nvg/kernel/nvgfb/mac/aux_nvgfb.sh install /Users/ike/xnu-nvg/build/nvgfb-017/target/NVGFramebuffer.kext \
; sudo /Users/ike/xnu-nvg/kernel/accel/kext/install_auxkc.sh install /Users/ike/xnu-nvg/build/nvga-0620 \
; sudo /Users/ike/xnu-nvg/metal/install/nvgmetal_install.sh restore
```

(NVGFB anterior que dio imagen, NVGA 0.6.20 y NVGMetal anterior; `remove` quita NVGA/NVGFB del auxKC; el USB se restaura con `kernel/k1/k1_usb.sh uvm`.) Sin pantalla en K1: arrancar el disco normal (no se toca) y repetir la fase C desde allí (el log persiste). Con pantalla negra no se puede usar Terminal en K1.

## Qué hay instalado hoy (para leer los resultados)

**15-dic:** todo de `build/siguiente` (rama a 8b971860, NVGRM con `--uvm`), instalado por `tools/tanda_final.sh instalar`. Boot-args del USB: `-nvkmsnosmooth amfi_get_out_of_my_way=0x1 ipc_control_port_options=0 -v keepsyms=1 debug=0x100 xnvg=1 xnvgcrumb=1 nvgace=1 nvgfbgamma=1 nvgaspm=1 nvgfbhdr=1 nvgfbxform=1` (sin `xnvgbar1`). La tabla siguiente es la tanda anterior (14-dic, 0650), que sirve de vuelta atrás.

| pieza | versión | cambio que importa |
|---|---|---|
| NVG-ACC (NVGA) | 0.6.39 (`build/nvga-0640`, f01a81c6) | 0.6.39: revoca 0x33, ABI 1.5. 0.6.38: re-sube una IOSurface escrita por CPU sin page-off (`getUnlockSeed`). 0.6.37: tabla de planos dinámica |
| NVG-FBR (NVGFB) | 0.1.11 (`build/nvgfb-0647`, 8867c2ce) | rotación con IOFBTransform 0x30 (4d8b7c75, 2be98b41), gamma tras reconectar HDMI (508d8a01), imagen de arranque (opt-in) |
| NVG-RMP (USB) | `build/nvgrm-0648` (XnuNvgRM 097398ee) | copia GOP apagada por defecto (`nvgbootshot=1`); NVGDisplay `build/nvgdisplay-diario` |
| NVG-MTL | `build/nvgmetal-0650` (fa7fb73b) | sección S3 60 (Vista Previa), vídeo (DPB, pool), señales P3 en orden y generación P3, WebGL (claims, gemelo dual source, `--fc` por etapa, texturas sobre buffer), blit BC |

USB (desde el disco normal o K1; luego F12 → USB):
`W=/Users/ike/xnu-nvg-work/wt-diario; cd $W && D=$(diskutil list external physical | awk '/EFI/{print $NF; exit}') && sudo diskutil mount $D && V=$(diskutil info $D | sed -n 's/^ *Mount Point: *//p') && sudo kernel/k1/k1_usb.sh k1 build/nvgrm-0648 --display build/nvgdisplay-diario --with "nvgace=1 nvgfbgamma=1 nvgaspm=1 nvgfbhdr=1 nvgfbxform=1" "$V" && kernel/k1/k1_usb.sh status "$V"`
NVGMetal (en K1, sin reiniciar; luego cerrar sesión): `sudo /Users/ike/xnu-nvg-work/wt-diario/metal/install/nvgmetal_install.sh install /Users/ike/xnu-nvg-work/wt-diario/build/nvgmetal-0650/install/NVGMetal.bundle`
Pruebas (las lanza la RC): `tools/k1_todo.sh`, `tools/k1_rot.sh 20`, Vista Previa, QuickTime, Angry Birds (`~/xnu-nvg-work/ab-chess/k1-14h/ab-captura.sh`), Brave y Firefox en https://cznull.github.io/vsbm.
Vuelta atrás: NVGMetal `build/nvgmetal-0648` (o el `restore.sh` que imprime el instalador); NVGFB `build/nvgfb-0646`; USB, el mismo comando con `build/nvgrm-diario` (15bc421e).

Teselación (12-dic, #198 y #199; sin validar en GPU, apagada por defecto): `NVG_TESSELLATION=1` activa tessellationShader y ensancha el layout gráfico (banda del set 0 de vértice, heap y push con TESS_CONTROL|TESS_EVAL; huella nueva, sin reglas hasta medirla). **Próximo K1, después de `tools/k1_metaltest.sh`: `tools/k1_oracles.sh`** corre ahora **pb50** (`--widened`: el oráculo gráfico y de cómputo normal sobre ese layout; da las reglas de los modelos 0 y 4) y **pb51** (`--widened-tess`: los 20 pipelines de pb48 más `tq_r`, `tt_r`, `ti_r`, `tq_rx`, con textura, sampler, heap, buffer por tabla en la etapa de evaluación y la dirección de factores por push r10/r11; da las reglas de los modelos 1 y 2). pb48 y pb49 ya están decodificados (`PB48=1`/`PB49=1` los repiten). Deja `pb50.tar.xz` y `pb51.tar.xz` en `k1-results/oracles-<fecha>/`. El núcleo de render ya hace `drawPatches` (PATCH_LIST, factores half y escala por push 8/10/11) y pasa `test_tess` en lavapipe. **Lo que falta y depende de esos datos**: reglas del layout ancho (derive_resolved.py), el TCS y el VS de paso generados por air2nvvm (el TCS lee el factor half de la dirección del push; verificar contra el IR del propio driver, pb48 `002-1`/`003-0`), `nvg_s3_tess_pipeline` (VS+TCS+TES+FS; claves donadas por contenido: la del TES difiere por variante) y el frontal `NVGMTLRender.m` (dominio, partición, paso del factor, `drawPatches`; sin compilar en la nube).

Sigue **apagado por defecto**: puerta de VRAM, paginador propio, paginación del driver (`NVG_PAGEABLE`), ASPM, RTD3, HDR.
Abierto: los procesos con GPU despiertan la CPU ~1250 veces/s (`caught waking the CPU`); causa sin confirmar, pedir `sudo sample <proceso> 3`.

## Lo que este K1 no prueba

Audio HDMI real (no se publica el puerto), Metal 4, DLSS, multi-GPU, DSR/surround, emitir HDR, VRR (el monitor no tiene). Desde el 15-dic sí entran en la tanda: GL de NVIDIA, vídeo VT, CUDA (70-cuda), RT (M36) y rotación. Cada uno necesita su propio paquete de arranque: ver PENDIENTES.md secciones 9–13.

**Teselación, estado 12-dic tarde (#204 y siguiente):** el runtime está completo en el código y apagado por defecto (`NVG_TESSELLATION=1`). Pipeline de 4 etapas: `nvg_s3_tess.c` genera en SPIR-V el vertex de paso, el control (factores half desde push 10/11, escala en 8) y el gemelo de evaluación (lee exactamente los componentes que lee el TES real: `air2nvvm_info.patch`, vivos tras optimizar); `nvg_s3_keys_donate_tess` compila las 4 etapas con sal y exporta claves y binarios (slots 0, 3, 4, 1); `nvg_s3_tess_pipeline` usa los binarios del driver para VS/TCS y nuestros NVuc de TES (etapa 7, modelo 2 con `graphics-layout-tess/tese.txt`, estado `nvg_s3_state_tess_eval`) y FS bajo sus claves; `nvg_shader_tess_pipeline` encadena todo y el frontal (`NVGMTLRender.m`, sin compilar en la nube) crea el pipeline si la función de vértice dice `[[patch]]` y encola `drawPatches`. `tools/k1_metaltest.sh` corre ahora `tessellation_quad` aparte con `NVG_TESSELLATION=1`. Probado en la nube: spirv-val, render en lavapipe con las etapas generadas, fake driver, 126 traducciones de air2nvvm. **Si falla en el K1**, el log de NVGMetal dice qué etapa: `tessellation donation` (el driver rechazó la compilación de las 4 etapas: mirar `nvg_s3_keys status`), `tessellation pipeline from the binaries ... COMPILE_REQUIRED` (claves del TES/FS no aceptadas: comparar con `tess_keys.txt`), o un rechazo de nvg_shader (atributo no declarado, estado S3 sin medir).

**Teselación por defecto (12-dic noche, #214 y siguiente):** pasada completa de MetalTest en la GPU con la caché vacía: 41 PASS y 0 FAIL con `NVG_TESSELLATION=1` (40 PASS y 1 FAIL, el propio `tessellation_quad`, sin ella); la caché de pipelines ya no mezcla los dos modos (su identidad lleva los flags de layout). Ahora va por defecto en las apps de NVGMetal (uid >= 500), pero **no en WindowServer** ni en cuentas de sistema, que no teselan y se quedan con el layout fijo validado; `NVG_TESSELLATION=0`/`=1` fuerza apagado/encendido. Si tras instalar algún proceso del escritorio (Dock, Centro de Control...) falla, esa es la primera sospecha.
