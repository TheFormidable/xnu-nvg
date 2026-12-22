# reinicio17 (620.85.02, HEAD b54c34d7): preparación

## Si se queda sin imagen: arranca desde el disco y pega esto

```sh
cd ~/xnu-nvg-work/wt-diario && D=$(diskutil list external physical | awk '/EFI/{print $NF; exit}') && diskutil mount "$D" && V=$(diskutil info "$D" | sed -n 's/^ *Mount Point: *//p') && sudo tools/tanda_final.sh instalar build/reinicio16c-full && sudo tools/install/b2_usb.sh "$V" && sudo shutdown -r now
```

Deja todo como reinicio16c (lo instalado y probado el 22-dic 00:50: 79 PASS, 0 FAIL): NVGA, NVGFB 65a5cc3c, NVGGL
7bbc34ef y NVGVideo de reinicio16, NVGMetal 7479f4c9 (libnvg_abi d881401c); en la USB XnuNvgRM 51dc227f y NVGDisplay
34a7acba, NMHDA apagado y SimpleHDA encendido. Reinicia solo si todo sale bien; luego F12 y la USB. Probado sobre una
copia del stick: `tools/test_vuelta_r17.sh build/reinicio17-usb build/reinicio16c-full` 6/6 (test_vuelta.txt): tras
instalar reinicio17 y volver, Kernel > Add, boot-args y kexts quedan idénticos a hoy.

## Instalar (un solo comando, sin git pull)

```sh
cd ~/xnu-nvg-work/wt-diario && D=$(diskutil list external physical | awk '/EFI/{print $NF; exit}') && diskutil mount "$D" && V=$(diskutil info "$D" | sed -n 's/^ *Mount Point: *//p') && sudo tools/tanda_final.sh instalar build/reinicio17-usb && sudo tools/install/b2_usb.sh "$V" && sudo tools/vulkan-apps.sh --install && sudo shutdown -r now
```

Se reinicia solo si todo sale bien; arranca la USB (F12).

## Qué lleva (kexts-sha256.txt, final56-SHA256SUMS.txt)

| pieza | sha256 | cambio frente a reinicio16 |
|---|---|---|
| XnuNvgRM (USB) | 51dc227f | igual (sin cambios en kernel/k1, kernel/xnu) |
| NVGDisplay (USB) | 0e55c356 | parche 615 (escalado del viewport, para HiDPI) |
| NVGFramebuffer (aux KC) | f82961a9 | HiDPI, color y HDR en código, APAGADOS por defecto |
| NVGAccelerator (aux KC) | 8a1708ea | igual: el ya instalado y validado (el de 8879209a, solo contadores, no entra) |
| NMHDA (USB) | 2146870b | reconstruido desde f036efe7: inerte al arrancar, solo engancha con `debug.nmhda_on=1` |
| NVGMetal (final56) | firmado B2 bcf431c6, frontal 029c8636 | 2483d679 (Load+DontCare), máscara reactiva DLSS (57aa1ee), NVG_CB_TRACE (db3df06c), tile shading M14 (d6aebf71), convolución MPSGraph (b54c34d7) |
| libnvg_abi.dylib (en el bundle) | 0919d43f | arreglo de los rectángulos negros ampliado (a37e2c32 + c606b511, antes e24ec5d9; traza NVG_WORKER_MAP_BIG_PAGE) |
| NVGGL | 22850c25 | recompilado de HEAD |
| NVGVideo | 31e63c5f | PA7 por defecto (9e27a130) |

check_paquete del paquete y --fuente: PASS. test_abi_runtime: 0 FAIL.

## Pruebas tras arrancar, de una en una

Tras cada paso que pide reiniciar: arranca la USB y avísame antes del siguiente.

1. **Imagen con todo apagado.** Solo arrancar. Yo compruebo: kexts y sha cargados, NMHDA cargado pero sin enganchar
   (`sysctl debug.nmhda`), 0 Xid, 0 AMFI, NVGMetal bcf431c6 y libnvg_abi 0919d43f instalados, 0 «RM_MAP_MEMORY_DMA refused» sin su BIG_PAGE status=0x0, y la tanda.
2. **Audio HDMI** (con el escritorio arriba y nada importante abierto): `sudo sysctl debug.nmhda_on=1`, luego Ajustes >
   Sonido > Salida: la pantalla NVIDIA. Se apaga reiniciando (no admite 0). Si se cuelga: reinicia; si no hay imagen,
   el bloque de arriba.
3. **Recuperación de WindowServer**: docs/B5-PRUEBA-ESCRITORIO.md (el bundle lleva `fault test asked`). Activa con
   `NVG_RECOVER=1` en /Users/Shared/xnu-nvg/env.txt y reinicio; se apaga quitando esa línea y reiniciando.
4. **Máscara reactiva (MetalFX → DLSS)**: la sonda M35 (mfxrun) de la tanda; nada que hacer en pantalla.
5. **PA7 (NVGVideo escribe en las páginas de la IOSurface)**: ya es lo normal; abre el vídeo de Angry Birds y un vídeo
   cualquiera. Se apaga con `NVGVIDEO_HOST=0` en /Users/Shared/xnu-nvg/env.txt (`=1` importa por cuadro) y reabriendo la app.
6. **HDR, HiDPI y color** (los tres apagados por defecto; cada uno pide reinicio). Se activan añadiendo boot-args:
   ```sh
   cd ~/xnu-nvg-work/wt-diario && D=$(diskutil list external physical | awk '/EFI/{print $NF; exit}') && diskutil mount "$D" && V=$(diskutil info "$D" | sed -n 's/^ *Mount Point: *//p') && sudo kernel/k1/k1_usb.sh k1 build/reinicio17-usb/nvgrm --display build/reinicio17-usb/nvgdisplay --nmhda build/reinicio17-usb/nmhda --with "nvgfbhidpi=1" "$V" && sudo tools/install/b2_usb.sh "$V"
   ```
   - HiDPI: `nvgfbhidpi=1` (luego Ajustes > Pantallas: resoluciones «parece»).
   - HDR10: `nvgfbhdr=1` (luego Ajustes > Pantallas: interruptor HDR, si el monitor lo anuncia).
   - Color: `nvgfbbpc=6|8|10|12` (bits por canal), `nvgfbformat=0|1|2` (RGB, YCbCr 4:2:2, YCbCr 4:4:4),
     `nvgfbvib=0..200` (saturación, 100 = neutra). Varios a la vez: `--with "nvgfbbpc=10 nvgfbvib=120"`.
   - Se apaga cualquiera con el mismo comando sin `--with "..."` (probado en copia: los boot-args vuelven a los de hoy).
     Si alguno deja la pantalla negra: el bloque de arriba, o el mismo comando sin `--with` desde el disco.
7. **Traza de pestañas (Brave)**: `tools/pestanas/pestanas.sh` (Brave aislado con perfil en /tmp, modos gpu y sw, con
   el cerrojo) y, si sale lento, una vuelta con `NVG_CB_TRACE=1` para ver por fases dónde se va el tiempo. Abre Brave en
   pantalla: solo contigo delante.

8. **Desconectar y reconectar el HDMI** (lo que provocó los rectángulos negros el 22-dic): con la app de Claude y un par
   de ventanas abiertas, desconecta el HDMI 10 s y vuelve a conectarlo; repítelo una vez. Pasa si vuelve a 1920x1080,
   sin ventanas ni rectángulos negros, con 0 Xid y sin «NVG_WORKER_MAP_BIG_PAGE … status=0x1f» (un primer «rmt refused»
   seguido de BIG_PAGE status=0x0 es normal). Lo compruebo yo en el log.

## Tanda en GPU sin instalar (final56)

Corrida el 22-dic de 02:17 a 02:31, con el cerrojo de la GPU, sobre el bundle de final56 sin instalarlo (sin DPMS, k1_diario ni CUDA). Resultados en k1-results/reinicio17-tanda-20261222-0217.

- Primero: iosurf2m 0 de 64 malas; nvgmetal_tile PASS (bgra8 twin, bgra8 direct y srgb, 0/7000 cada una); winograd 15/15 (incluye las 3 convoluciones de MPSGraph, error máximo 0,0005); accout PASS.
- Tanda: 78 PASS, 2 FAIL, 10 SKIP. 0 Xid, 0 «RM_MAP_MEMORY_DMA refused» y 0 BIG_PAGE status=0x1f durante la tanda. M27 pretrans pasa (894 frente a 505 ms).
- FAIL «Estabilidad en uso largo (0 Xid)»: cuenta los 14 Xid 13 desde el arranque, todos anteriores a esta tanda y de sondas de otros hilos (nvgmetal_tile de desarrollo a la 01:53 y las 02:08, q36_metal_parity a las 02:13). Ninguno es de final56.
- FAIL «Política de BAR1 grande arranque/apagado»: la línea bar1-auto del arranque (00:50) ya no está en el registro, que la rotó tras 1 h 40 min. En reinicio16c-post, con el mismo XnuNvgRM, pasó.
- SKIP: ASPM L1 (el puerto no lo admite), detach y apagado, VRR, rotación y DSR, DPMS, borrado de VRAM por el RM, multi-head, multi-GPU, Firefox y CUDA. No se pueden validar en este equipo sin Isaac delante; quedan como «no validado físicamente».

---

# Notas previas del hilo de pantalla (preparadas antes del paquete)


Punta probada en CPU: `claude/nvga-24H241` b19706f9. Recompilar **NVGDisplay** (parche 615) y **NVGFramebuffer**.

| Qué | Cómo se enciende (todo apagado) | Comprobar |
|---|---|---|
| Color (F13) | `nvgfbbpc=`, `nvgfbformat=`, `nvgfbvib=` | imagen |
| HiDPI (F7) | `nvgfbhidpi=1` | si macOS ofrece las resoluciones |
| HDR10 (F6) | `nvgfbhdr=1` | interruptor HDR en Pantallas; nombrar `rgb10a2-fourcc` (NVGA-A5 §3) |
| Gamma al iniciar sesión (F12) | ya activa | a la vista |
