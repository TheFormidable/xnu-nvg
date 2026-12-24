# Dormir y despertar: revisión por código (24-dic, sin probar en el Mac)

Comparado con `docs/SLEEP-WAKE.md` de la referencia.

- **Ventana de sueño de NVAccel: no nos hace falta.** La referencia la necesita porque su `deallocPhysical` suelta la
  VRAM de la superficie y luego recibe otra distinta. En NVGA la VRAM es del plano, no del objeto de la familia:
  `NVGAVidMemory::deallocPhysical` no libera nada (`kernel/accel/kext/nvga_cache.cpp`). El RM guarda toda la VRAM al
  dormir (`PreserveVideoMemoryAllocations`, `kernel/xnu/src/nvxnu_registry.c`).
- **Hueco: NVGA no pasa por la compuerta de sueño.** `nvxnu_pm_enter/leave` solo envuelve los escapes RMT
  (`kernel/xnu/src/nvxnu_rmt.c`). NVGA llama al RM por la API de kernel (`nvga_call`, `kernel/accel/rm/nvga_rm_int.h`)
  y toca el timbre del canal de copia directamente (`push_end`, `kernel/accel/rm/nvga_ce.c`), y macOS no congela
  procesos al dormir. Una copia lanzada con la GPU apagada vencería a los 2 s y dejaría el canal marcado como roto
  (copias lentas por BAR1 hasta reiniciar). No se ha visto en ningún registro.
- **Arreglo propuesto (sin implementar):** al recibir el aviso de sueño, NVGA deja de enviar trabajo, espera a que
  el canal quede libre (con tope) y solo entonces XnuNvgRM suspende; reanuda al despertar.
- **Prueba en el Mac:** dormir desde el menú Apple con ventanas abiertas, despertar, y buscar en el registro
  `NVRM: sleep:`, `NVRM: wake:` y `channel taken for hung`.
