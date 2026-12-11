# K1 de paridad: todo lo que sigue sin probar, en un solo arranque

Estado a 11-dic (ramas `claude/nvga-24H241`, PR #182, #183). Todo lo de abajo tiene pruebas de host y **ninguna en GPU**. Un solo arranque con lo que ya está instalado más los boot-args de abajo; nada escribe estado persistente (quitar los boot-args lo deshace).

## 1. Boot-args extra (en la línea habitual)

`nvgfbgamma=1 nvgfbvrr=1`

- El cursor por hardware ya va activo por defecto desde NVGFramebuffer 0.1.7 (`nvgfbcursor=0` lo apaga).
- **No** poner `nvgpatwc=1` en este arranque: solo si la lectura 2.1 dice que la entrada 6 es UC- (ver 3).

## 2. Lecturas (solo lectura, sin riesgo), tras el arranque

```
ioreg -rxw0 -c XnuNvgRM | grep -E 'xnvg-pat|xnvg-pcie'
ioreg -rxw0 -c NVGFramebuffer | grep -E 'nvg-hdr|gamma-|cursor-|vrr-on|nvg-audio'
ioreg -rxw0 -c NVGAccelerator | grep -E 'pace-'
```

| Propiedad | Qué esperar | Si no |
|---|---|---|
| `xnvg-pat` / `xnvg-pat-wc` | "entry 6 = WC" y `wc=1` | UC- ⇒ BAR1 lento (~300 MB/s): hacer el arranque 3 |
| `xnvg-pcie` | x16 a la velocidad de la placa; "below capability" solo en reposo | x4 o Gen1 sostenido ⇒ ranura/riser (explica subidas lentas) |
| `nvg-hdr` | `none` (el MSI MP242L es SDR) | cualquier otra cosa: pegarla tal cual |
| `pace-slow-reads` / `pace-stopped` | 0 / 0 | >0 ⇒ el RM tarda >500 ms en leer telemetría: pegar el log |

## 3. Pruebas funcionales (2-3 minutos con el escritorio puesto)

1. **Gamma**: activar Night Shift (Centro de control → Pantalla) y quitarlo. Esperado: la pantalla se calienta y vuelve; `gamma-commits` sube, `gamma-fails` = 0.
2. **Cursor**: mover el ratón unos segundos, pasar sobre ventanas y el Dock. Esperado: sin parpadeo ni cursor doble; `cursor-commits` sube, `cursor-fails` = 0.
3. **VRR**: el MP242L no lo soporta; esperado `vrr-on` = 0 y ningún efecto. No cuenta como fallo.
4. **Puerta de VRAM** (NVGMetal): `NVG_VRAM_GATE=1 <app Metal que llene VRAM>` desde Terminal. Esperado en el log: líneas `SPILLED ... soft VRAM gate` cuando queda poco margen y ninguna textura -2. Para WindowServer hace falta el entorno que da el instalador: no activarla ahí en este arranque.
5. **Paginador de VRAM** (NVGMetal, opcional): `NVG_PAGER=1 NVG_VRAM_GATE=1 <app Metal que llene VRAM>`. Esperado en stderr: `nvg: pager is moving N MiB of cold images to system memory`, sin texturas -2 ni colores corruptos al volver a usar lo movido. Pegar las líneas del paginador. No activarlo en WindowServer en este arranque.
6. **PAT** (solo si 2 dijo UC-): segundo arranque con `nvgpatwc=1`; esperado `xnvg-pat` "entry 6 = WC (put back)" y subida a VRAM más rápida; si el sistema se vuelve inestable, quitar el boot-arg.

## 4. Qué pegar de vuelta

La salida de los tres `ioreg` de arriba antes y después de las pruebas 1-2, y `log show --last 5m --predicate 'process == "kernel"' | grep -iE 'XnuNvgRM|NVGFB'`.

## 5. Todavía NO enganchado (hace falta código antes de un K1)

| Pieza | Estado | Por qué no |
|---|---|---|
| ASPM L1 (`nvxnu_aspm_plan`) | decide, no escribe | falta leer el puerto superior y un K1 que lo valide |
| RTD3 (`nvxnu_rtd3.h`) | máquina de estados | exige `_PR3` en la placa; es un portátil/ACPI; no aplica a este hackintosh de sobremesa |
| Emitir HDR | solo capacidad (`nvg-hdr`) | IOGraphics no tiene atributo público y faltan superficie FP16/PQ; el monitor es SDR, así que no se puede validar aquí |
| Tabla de fences / espera de eventos del fork | no aplica | son el contrato entre su kext y NVK; nuestra pila usa los holds y el event machine de NVGA y los semáforos de NVGMetal |
| DDC/I2C y retroiluminación | no aplica con este monitor | la KAPI de NVKMS no los expone; irían por RM controls y un monitor DDC/CI |
