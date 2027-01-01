# xnu-nvg v0.1.0 (versión previa) — BORRADOR, sin publicar

Drivers NVIDIA para macOS en PC (hackintosh), licencia GPL-3.0-only. Es una versión de prueba: puede colgar el equipo. Úsala solo si tienes
un disco que arranque sin ella y copia de tus datos.

## Requisitos

| | |
|---|---|
| macOS | 26.7.5 (25G450, en prueba) o 15.8.3 (24H241, **no verificado** con este paquete), x86_64. Ninguna otra |
| GPU | Una sola tarjeta NVIDIA del driver 620.85.02 (Turing o posterior). Verificada solo la RTX 5050; las demás, no verificadas |
| Arranque | OpenCore con Lilu y `boot-args` en `NVRAM > Delete`, en una **USB externa** (recomendada) o en el disco de arranque |
| Red y disco | ~400 MB del driver oficial de NVIDIA 620.85.02 y 20 GB libres |

El instalador comprueba esto y se niega si no se cumple. Para comprobar sin instalar nada: `sudo tools/xnvg comprobar`.

## Equipo probado

Un único equipo: Ryzen 5 5500, RTX 5050, monitor MSI MP242L (1080p) por HDMI, macOS 15.8.3, OpenCore 1.x en USB.
El instalador se ha usado en este equipo, no en uno limpio.

## Instalar

```bash
tar -xzf xnu-nvg-*.tar.gz && cd xnu-nvg-*/ && sudo tools/xnvg comprobar && sudo ./instalar.command
```

Sin descargas durante la instalación (primero baja el `.run` 620.85.02 de NVIDIA a Descargas,
<https://download.nvidia.com/XFree86/Linux-x86_64/620.85.02/NVIDIA-Linux-x86_64-620.85.02.run>):

```bash
sudo tools/xnvg instalar --no-descarga
```

Si usas el `.pkg`: no está notarizado, así que macOS lo bloquea la primera vez; permítelo en Ajustes › Privacidad y
seguridad. El `.pkg` no pregunta nada: los extras quedan sin activar (CUDA se añade luego con `xnvg cuda`; para los demás,
instala con el `.tar.gz`).

Después reinicia (con USB, F12 y elígela). Comprueba con `xnvg estado`.

El paquete no lleva nada de NVIDIA: el instalador baja el `.run` oficial (o usa el de Descargas), verifica su SHA-256 y
saca de él bibliotecas y firmware. Al instalar aceptas la licencia de NVIDIA. AMFI queda encendido: se crea una clave
de firma propia de tu Mac y se añade AMFIAnchor (BSD-3, b00t0x) a la USB.

## Qué se instala

CUDA y HDR10 van de serie; la única pregunta es aceptar las licencias de NVIDIA (`xnvg licencias`; sin terminal,
`XNVG_ACEPTO=si`). Hacen falta las Command Line Tools y 20 GB libres. HiDPI, sin testear, queda apagado.
Este instalador aún no se ha probado en el Mac.

| Componente | Qué hace | Estado | Sin terminal / después |
|---|---|---|---|
| CUDA | Compilador y bibliotecas en `~/xnu-nvg-motores` (~4 GB de descarga, ~7 GB). Pide las Command Line Tools de Apple | Validado en la RTX 5050 | De serie; repetir: `xnvg cuda` |
| HiDPI | `boot-args` de la USB; solo si el monitor lo admite | **Sin validar** | `XNVG_HIDPI=si` |
| HDR10 | `boot-args` de la USB y ajuste del monitor | Validado en la RTX 5050 (reinicio34) | De serie; apagar: `XNVG_HDR=no` |

Vienen activados: audio HDMI (desde el siguiente inicio de sesión), Smooth Motion en apps Vulkan y recuperación de GPU
(`xnvg ajustes recuperacion no` la apaga). El dibujo acelerado de WebKit queda apagado para tu usuario (rodeo de cuadros
negros); `volver` y `quitar` lo reponen.

El `.pkg` pide «Acepto» para las licencias de NVIDIA.

Pasos que el instalador no puede hacer: crear la USB de OpenCore de tu placa, tocar la BIOS o elegir la USB con F12,
aceptar la ventana de las Command Line Tools, permitir el `.pkg` en Ajustes y apagar SIP (desde Recuperación).

## Apagado por defecto o fuera

- HiDPI: no testeado, apagado (`XNVG_HIDPI=si`). Safari no usa la GPU. ASTC no existe.

## Fallos conocidos

- Una congelación de pantalla sin causa conocida (26-dic).
- Mapas: cuadro de ruido sobre el marcador (arreglado en el código).
- Cuadros negros en Strata sin el rodeo de WebKit.
- Safari no usa la GPU.
- El ratón USB puede necesitar reenchufarse al despertar.

La lista viva: [PENDIENTES.md](PENDIENTES.md).

## Volver atrás

Hay dos apps en `/Applications/xnu-nvg` (Volver atrás y Desinstalar). La instalación sin USB está sin probar en el Mac.

1. Con USB, sin terminal y en cualquier momento: reinicia, F12 y arranca el **disco interno** (no carga el driver).
2. `sudo xnvg volver`: deja lo que había antes de la última instalación.
3. `sudo xnvg quitar` (o `desinstalar.command` del paquete): quita xnu-nvg, sus ajustes y los archivos de NVIDIA, y devuelve la USB a su perfil guardado; pregunta si borrar CUDA.

## Ajustes

Sin editar ficheros: `xnvg ajustes` los muestra y `xnvg ajustes NOMBRE VALOR` los cambia.

| Nombre | Valores |
|---|---|
| `fps` | `60`, `"Juego=144,*=0"` o `no` |
| `raytracing` | `si`, `no`, `auto` |
| `recuperacion` | `si` (como viene, también en el escritorio) o `no`; el escritorio lo toma al reiniciar el Mac |
| `registro-caidas` | `si`, `no` |

`xnvg ajustes defecto` los deja todos como vienen.

Cada cambio del `config.plist` deja una copia al lado en la USB.

## Avisar de fallos

Abre una incidencia en <https://github.com/TheFormidable/xnu-nvg/issues> con:

1. El archivo que genera `xnvg informe` (va al Escritorio; quita serie, usuario y MAC, pero revísalo antes de subirlo).
2. Placa, CPU, GPU, monitor y conexión, y versión de OpenCore.
3. Qué hacías, la hora exacta y si se colgó, reinició o solo fue la app. Una foto de la pantalla si hay pánico.

Si el equipo se colgó: arranca de nuevo con la USB y ejecuta `xnvg informe` cuanto antes.
