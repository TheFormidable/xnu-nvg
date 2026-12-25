# Dormir y despertar (24-dic): arreglado en código, **no validado físicamente**

Comparado con `docs/SLEEP-WAKE.md` de la referencia.

- **Ventana de sueño de NVAccel: no nos hace falta.** La referencia la necesita porque su `deallocPhysical` suelta la
  VRAM de la superficie y luego recibe otra distinta. En NVGA la VRAM es del plano, no del objeto de la familia:
  `NVGAVidMemory::deallocPhysical` no libera nada (`kernel/accel/kext/nvga_cache.cpp`). El RM guarda toda la VRAM al
  dormir (`PreserveVideoMemoryAllocations`, `kernel/xnu/src/nvxnu_registry.c`).
- **Hueco cerrado: NVGA pasa por la compuerta de sueño de NVGRM** (`pm_enter/leave/epoch` en `nvg_rm_ptrs.h`), como
  la referencia en su NVRM: toda llamada al RM, el timbre del canal de copia y las copias de la CPU por BAR1 esperan
  (con tope de 10 s, porque NVGA lleva el cerrojo de la familia). Si el timbre no se pudo tocar o el sueño pilló una
  copia en vuelo, al agotarse la espera se toca otra vez antes de dar el canal por roto. La telemetría se salta la
  muestra con la GPU dormida. Pruebas de host: `accel/rm/host/run_rm_host.sh`.
- **Límite conocido:** NVGRM no espera a que el canal de copia de NVGA quede libre antes de suspender; lo cubre el
  reintento de arriba.

## Prueba en el Mac (tras reinicio26, con Isaac delante)

1. Abrir varias ventanas, un vídeo y una app Metal. Menú Apple > Reposo, esperar 1 minuto, despertar.
   Con el audio HDMI encendido, comprobar además que suena por el monitor antes de dormir y después de despertar
   (sin probar; si falla, sospechoso: los bytes de coherencia 0x4c-0x4e que NMHDA escribe solo al arrancar el
   controlador, y que Linux vuelve a escribir al reanudar).
2. Pasa si vuelve la imagen, el vídeo y las ventanas siguen, y se puede repetir 3 veces.
3. Registro (copiar y pegar en Terminal):

```sh
log show --last 15m --predicate 'process == "kernel"' | grep -E "NVRM: sleep:|NVRM: wake:|channel taken for hung|channel error|GPU LOST|Xid"
```

Debe haber `NVRM: sleep:` y `NVRM: wake: ... 0x0`, y ninguna de las otras líneas. Antes, cerrar cualquier sesión SSH
(con una abierta, macOS hace solo un reposo oscuro).
