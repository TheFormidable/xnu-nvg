# reinicio18 (620.85.02): preparado en la nube, sin compilar aún en el Mac

Nada de esto está instalado ni validado en GPU.

## 1. Compilar (sin sudo, no instala nada)

```sh
cd ~/xnu-nvg-work/wt-diario && git pull --ff-only origin claude/nvga-24H241 && tools/reinicio18.sh
```

Termina en `REINICIO18 PASS`. Después Claude pasa las sondas del bundle sin instalar, con el cerrojo de GPU.

## 2. Instalar (solo cuando Claude diga que las sondas pasan)

```sh
cd ~/xnu-nvg-work/wt-diario && D=$(diskutil list external physical | awk '/EFI/{print $NF; exit}') && diskutil mount "$D" && V=$(diskutil info "$D" | sed -n 's/^ *Mount Point: *//p') && sudo tools/tanda_final.sh instalar build/reinicio18-usb && sudo tools/install/b2_usb.sh "$V" && sudo tools/vulkan-apps.sh --install && sudo shutdown -r now
```

Se reinicia solo si todo sale bien; arranca la USB (F12).

## Vuelta atrás (a reinicio17, desde el disco si no hay imagen)

```sh
cd ~/xnu-nvg-work/wt-diario && D=$(diskutil list external physical | awk '/EFI/{print $NF; exit}') && diskutil mount "$D" && V=$(diskutil info "$D" | sed -n 's/^ *Mount Point: *//p') && sudo tools/tanda_final.sh instalar build/reinicio17-usb && sudo tools/install/b2_usb.sh "$V" && sudo shutdown -r now
```

## Qué lleva

| pieza | cambio frente a reinicio17 |
|---|---|
| NVGAccelerator | Terminal vuelve a redibujar (09917926), menos ruido «prepared read only» (d71582be), contadores de copia directa (8879209a) |
| NVGMetal y su runtime | tile shading con MSAA (8db8ec42), arreglos del cargador para las librerías CUDA, y lo que el hilo de Metal cierre de PolyStrata |
| XnuNvgRM, NVGDisplay (USB) | los mismos binarios de reinicio17 |
| NVGFramebuffer, NVGGL, NVGVideo | no se tocan |
| NMHDA (audio HDMI) | fuera: colgó el Mac al activarlo (22-dic 08:27Z). Vuelve SimpleHDA |

## Comprobar tras arrancar

`tools/tanda_final.sh pruebas` (incluye `39-acc-f4`, que abre una ventana pequeña unos 10 s): F4SONDA 0 de 8 perdidas
(con reinicio17: 8 de 8), 0 Xid. Después, Terminal a mano y el ritmo de líneas «prepared read only» en el registro.

## Solo se puede en el Mac (pendiente)

- Compilar, sondas sin instalar, instalar y la tanda.
- Encendidos de reinicio17 que quedaron a medias: HiDPI, HDR, color, recuperación de WindowServer, PA7, pestañas y
  desconexión de HDMI. Se pueden hacer sobre reinicio17 o sobre reinicio18.
