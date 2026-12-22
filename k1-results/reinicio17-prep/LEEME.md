# reinicio17 (620.85.02, HEAD 2483d679): preparación

## Si se queda sin imagen: arranca desde el disco y pega esto

```sh
cd ~/xnu-nvg-work/wt-diario && D=$(diskutil list external physical | awk '/EFI/{print $NF; exit}') && diskutil mount "$D" && V=$(diskutil info "$D" | sed -n 's/^ *Mount Point: *//p') && sudo tools/tanda_final.sh instalar build/reinicio16b-usb && sudo tools/install/b2_usb.sh "$V"
```

Deja todo como reinicio16b (lo que arrancó bien el 21-dic 22:57): NVGA, NVGFB 65a5cc3c, NVGMetal 0566466b, NVGGL
7bbc34ef y NVGVideo de reinicio16; en la USB XnuNvgRM 51dc227f y NVGDisplay 34a7acba, NMHDA apagado y SimpleHDA
encendido. Luego reinicia y arranca la USB (F12). Probado sobre una copia del stick: `tools/test_vuelta_r17.sh` 6/6
(test_vuelta.txt): tras instalar reinicio17 y volver, Kernel > Add, boot-args y kexts quedan idénticos a hoy.

## Instalar (un solo comando, sin git pull)

```sh
cd ~/xnu-nvg-work/wt-diario && D=$(diskutil list external physical | awk '/EFI/{print $NF; exit}') && diskutil mount "$D" && V=$(diskutil info "$D" | sed -n 's/^ *Mount Point: *//p') && sudo tools/tanda_final.sh instalar build/reinicio17-usb && sudo tools/install/b2_usb.sh "$V" && sudo tools/vulkan-apps.sh --install
```

Después reinicia y arranca la USB (F12).

## Qué lleva (kexts-sha256.txt, final53-SHA256SUMS.txt)

| pieza | sha256 | cambio frente a reinicio16 |
|---|---|---|
| XnuNvgRM (USB) | 51dc227f | igual (sin cambios en kernel/k1, kernel/xnu) |
| NVGDisplay (USB) | 0e55c356 | parche 615 (escalado del viewport, para HiDPI) |
| NVGFramebuffer (aux KC) | f82961a9 | HiDPI, color y HDR en código, APAGADOS por defecto |
| NVGAccelerator (aux KC) | 8a1708ea | igual |
| NMHDA (USB) | 2146870b | reconstruido desde f036efe7: inerte al arrancar, solo engancha con `debug.nmhda_on=1` |
| NVGMetal (final53) | firmado B2 c5612a96, frontal 2e7f2ae5 | 2483d679 (Load+DontCare se guarda), máscara reactiva DLSS (57aa1ee), NVG_CB_TRACE (db3df06c) |
| NVGGL | 48e0254b | recompilado de HEAD |
| NVGVideo | 2a231405 | PA7 por defecto (9e27a130) |

check_paquete del paquete y --fuente: PASS. test_abi_runtime: 0 FAIL.

## Pruebas tras arrancar, de una en una

Tras cada paso que pide reiniciar: arranca la USB y avísame antes del siguiente.

1. **Imagen con todo apagado.** Solo arrancar. Yo compruebo: kexts y sha cargados, NMHDA cargado pero sin enganchar
   (`sysctl debug.nmhda`), 0 Xid, 0 AMFI, WindowServer en NVGMetal c5612a96, y la tanda.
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

## Tanda en GPU sin instalar
## Tanda en GPU sin instalar (final53, cerrojo, sin DPMS, k1_diario ni CUDA)

Parada a petición a las 00:04:09 (Isaac desconectó el HDMI): de 10-rmp a 46-mtl-rechazos, 55 PASS / 0 FAIL
(reinicio17-tanda-20261221-2357). Falta de 50-mtl-sondas en adelante.

---

# Notas previas del hilo de pantalla (preparadas antes del paquete)


Punta probada en CPU: `claude/nvga-24H241` b19706f9. Recompilar **NVGDisplay** (parche 615) y **NVGFramebuffer**.

| Qué | Cómo se enciende (todo apagado) | Comprobar |
|---|---|---|
| Color (F13) | `nvgfbbpc=`, `nvgfbformat=`, `nvgfbvib=` | imagen |
| HiDPI (F7) | `nvgfbhidpi=1` | si macOS ofrece las resoluciones |
| HDR10 (F6) | `nvgfbhdr=1` | interruptor HDR en Pantallas; nombrar `rgb10a2-fourcc` (NVGA-A5 §3) |
| Gamma al iniciar sesión (F12) | ya activa | a la vista |
