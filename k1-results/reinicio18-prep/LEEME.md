# reinicio18 (620.85.02): preparado en la nube, sin compilar aún en el Mac

Nada de esto está instalado ni validado en GPU.

## 1. Compilar (sin sudo, no instala nada)

```sh
cd ~/xnu-nvg-work/wt-diario && git pull --ff-only origin claude/nvga-24H241 && tools/reinicio18.sh
```

Construye la punta de la rama que haya al hacer el `git pull` (como mínimo e6508f5f). Termina en `REINICIO18 PASS`. Después Claude pasa las
sondas 40, 46 y 50 contra el bundle sin instalar, con el cerrojo de GPU (modo nuevo, sin probar aún en el Mac):

```sh
tools/tanda_final.sh sondas build/reinicio18-usb build/independent/metal
```

## 2. Instalar (solo cuando Claude diga que las sondas pasan)

```sh
cd ~/xnu-nvg-work/wt-diario && D=$(diskutil list external physical | awk '/EFI|NO NAME/{print $NF; exit}') && diskutil mount "$D" && V=$(diskutil info "$D" | sed -n 's/^ *Mount Point: *//p') && sudo tools/tanda_final.sh instalar build/reinicio18-usb && sudo tools/install/b2_usb.sh "$V" && sudo tools/vulkan-apps.sh --install && sudo shutdown -r now
```

Se reinicia solo si todo sale bien; arranca la USB (F12).

### Con el color a 10 bits en el mismo reinicio

```sh
cd ~/xnu-nvg-work/wt-diario && D=$(diskutil list external physical | awk '/EFI|NO NAME/{print $NF; exit}') && diskutil mount "$D" && V=$(diskutil info "$D" | sed -n 's/^ *Mount Point: *//p') && sudo tools/tanda_final.sh instalar build/reinicio18-usb && sudo kernel/k1/k1_usb.sh k1 build/reinicio18-usb/nvgrm --display build/reinicio18-usb/nvgdisplay --with "nvgfbbpc=10" "$V" && sudo tools/install/b2_usb.sh "$V" && sudo tools/vulkan-apps.sh --install && sudo shutdown -r now
```

Tras arrancar: `~/xnu-nvg-work/wt-diario/tools/pruebas/pantalla.sh estado`. Para quitar el color, el comando normal de
arriba (sin `--with`). HiDPI y HDR siguen apagados. Para encenderlos, de uno en uno y con Isaac delante (cada uno escribe la USB con los
binarios de reinicio18, pide Enter y reinicia): `tools/pruebas/pantalla.sh hidpi`, luego `estado`, `apagar`, y lo mismo
con `hdr`. Con HiDPI o HDR el boot-arg de color no se conserva; para los dos juntos: `pantalla.sh color "nvgfbbpc=10 ..."`.

Lo mismo en un guion que espera el cerrojo de GPU y no reinicia sin Enter:

```sh
cd ~/xnu-nvg-work/wt-diario && git pull --ff-only origin claude/nvga-24H241 && tools/reinicio18_instalar.sh
```

## Vuelta atrás (a reinicio17, desde el disco si no hay imagen)

```sh
cd ~/xnu-nvg-work/wt-diario && D=$(diskutil list external physical | awk '/EFI|NO NAME/{print $NF; exit}') && diskutil mount "$D" && V=$(diskutil info "$D" | sed -n 's/^ *Mount Point: *//p') && sudo tools/tanda_final.sh instalar build/reinicio17-usb && sudo tools/install/b2_usb.sh "$V" && sudo shutdown -r now
```

## Qué lleva

| pieza | cambio frente a reinicio17 |
|---|---|
| NVGAccelerator | Terminal vuelve a redibujar (09917926), menos ruido «prepared read only» (d71582be), contadores de copia directa (8879209a) |
| NVGMetal y su runtime | tile shading con MSAA (8db8ec42), atómicos sobre texturas de argument buffer (8f6c0125, sin GPU), límite de tiempo al compilar (66de9e02) y reintento que de verdad compila sin optimizar (96381ab1), texturas con uso ShaderAtomic ya se crean (3073d4e2), cuenta de expiraciones del timerfd (4dcaf793), carrera al reconstruir el dispositivo (d11acfaf), eventos correctos solo al anillo de registro (af8a1a4f), arreglos del cargador para las librerías CUDA, y lo que el hilo de Metal cierre de PolyStrata |
| XnuNvgRM, NVGDisplay (USB) | los mismos binarios de reinicio17 |
| NVGGL | el registro del present separa el blit de Apple (95b5d324, para medir PC3) |
| NVGFramebuffer, NVGVideo | no se tocan |
| NMHDA (audio HDMI) | fuera: colgó el Mac al activarlo (22-dic 08:27Z). Vuelve SimpleHDA |

## Comprobar tras arrancar

`tools/tanda_final.sh pruebas` (incluye `39-acc-f4`, que abre una ventana pequeña unos 10 s): F4SONDA 0 de 8 perdidas
(con reinicio17: 8 de 8), 0 Xid. Después, Terminal a mano y el ritmo de líneas «prepared read only» en el registro.

Además, con el bundle ya instalado:

- `gemv_parity` de PolyStrata (binario en `~/xnu-nvg-work/polystrata/engine/build-metal`), con el cerrojo. Sigue
  fallando con 3 tokens (error L2 0,42 a 0,46 en F32): es la optimización de NVIDIA y se sigue aparte. No bloquea.
- PolyStrata, resto: validar la sección 0x1204 (`poly_mul_q*`) y exp2/MUFU (flash MMA) con
  `k1-results/polystrata-repros/`, y sacar una muestra del proceso si `poly_mm_m3` no termina.
- Atómicos sobre texturas de argument buffer (8f6c0125): compilado solo en la nube, sin prueba en GPU.
- Compilación con límite de 60 s (66de9e02, `NVG_COMPILE_TIMEOUT`): ningún shader de WindowServer ni de la tanda debe
  caer en el reintento sin optimizar. Lo cuenta `80-mtl-compilacion` en la tanda (0 líneas). Si sale alguna, no se da
  por bueno: avisar al coordinador con las líneas. Pasar la tanda antes que las pruebas de PolyStrata: `poly_mm_m3` sí cae
  en el reintento (a los 61 s) y dejaría su línea en el mismo arranque.

## Solo se puede en el Mac (pendiente)

- Compilar, sondas sin instalar, instalar y la tanda.
- Encendidos de reinicio17 que quedaron a medias: HiDPI, HDR, color, recuperación de WindowServer, PA7, pestañas y
  desconexión de HDMI. Se pueden hacer sobre reinicio17 o sobre reinicio18.
