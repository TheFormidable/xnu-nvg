# Instalar xnu-nvg desde cero (borrador del release)

> **Estado (28-dic-2026):** todavía no hay versión publicada y el instalador se ha usado en un solo equipo (reinicio36 y 37), no en uno limpio.
> Puede colgar el Mac: hace falta un disco que arranque sin el driver y copia de tus datos.

## 1. Qué necesitas

- macOS **26.7.5 (25G450, en prueba)** o Sequoia **15.8.3 (24H241, no verificado con este paquete)**, Intel x86_64.
- **Una sola** GeForce RTX 50. Probada solo la RTX 5050, en un Ryzen 5 5500 con un monitor 1080p por HDMI.
- En la BIOS, si el equipo arranca sin Metal, prueba a desactivar *Resizable BAR* (visto una vez en macOS 26; causa sin demostrar).
- OpenCore con Lilu. Con **USB externa**, el instalador escribe en ella; sin USB, usa el OpenCore del disco de arranque y añade una guardia de arranque. Solo instala en el sistema que está arrancado.
- 20 GB libres, conexión (baja el driver oficial de NVIDIA y CUDA, unos 5 GB) y las Command Line Tools de Apple.
- Lo único que pregunta el instalador es si aceptas las licencias de NVIDIA (`xnvg licencias` las muestra).

## 2. Conseguir el paquete

Compílalo en cualquier Mac Intel (no hace falta la tarjeta; solo Xcode 26 o sus Command Line Tools):

```bash
git clone --branch claude/nvga-24H241 https://github.com/TheFormidable/xnu-nvg.git && cd xnu-nvg && tools/compilar.sh
```

Termina en `COMPILAR PASS build/paquete/xnu-nvg-<versión>-lite.tar.gz`.

## 3. Instalar

Con USB de OpenCore (recomendada: es la vuelta más segura), déjala puesta. Comprueba primero el equipo y no cambia nada si algo falla:

```bash
cd build/paquete && tar -xzf xnu-nvg-*.tar.gz && cd xnu-nvg-*/ && sudo tools/xnvg comprobar && sudo ./instalar.command
```

Se instala todo de serie: CUDA, HDR10 (se usa solo si el monitor es HDR), audio HDMI, Smooth Motion y la recuperación
tras un fallo de la GPU. Sin terminal: `XNVG_ACEPTO=si`. HiDPI no está testeado y queda apagado
(`XNVG_HIDPI=si`). Este instalador, incluida la instalación sin USB, aún no se ha probado en el Mac.

Reinicia desde el menú Apple (con USB, pulsa **F12** y elígela). No apagues a la fuerza mientras instala.

**macOS 26.7.5:** el instalador lo admite, pero allí el driver solo se ha instalado con `tools/reinicio.sh` en el Mac de referencia; no actualices para instalar.

## 4. Comprobar

```bash
xnvg estado
```

Cada línea dice OK, AVISO o FALLO y qué hacer. `sudo xnvg comprobar` comprueba además que el equipo se admite. La pantalla queda negra durante el arranque, sin la manzana.

Prueba corta (unos 5 minutos), vista en el Mac (26-dic): funciona y señala un fallo real, el vídeo H.264 High10.

```bash
sudo xnvg comprobar
```

La prueba del release, `tools/prueba/curioso.sh` (~12 min, como la haría un usuario nuevo), todavía no ha terminado en
limpio. Qué se afirma y con qué prueba: [PRUEBAS.md](PRUEBAS.md).

## 5. Volver atrás

| Situación | Qué hacer |
|---|---|
| No hay imagen o no arranca (con USB) | Reinicia, F12 y elige el disco interno: arranca sin el driver |
| No hay imagen (sin USB) | La guardia de arranque deja el driver inerte tras fallar el escritorio y repone la versión anterior |
| Quiero la versión anterior | App **Volver atrás** en `/Applications/xnu-nvg` (o `sudo xnvg volver`) y reinicia |
| La USB no arranca y no tengo este Mac | Desde cualquier ordenador, repón lo de `EFI/OC/xnvg-antes` (lee su `LEEME.txt`) |
| Quiero quitarlo todo | App **Desinstalar xnu-nvg** en `/Applications/xnu-nvg` (o `sudo xnvg quitar`) y reinicia |

## 6. Problemas

| Problema | Qué hacer |
|---|---|
| Gatekeeper bloquea el `.pkg` | Ajustes › Privacidad y seguridad › «Abrir igualmente», o usa el `.tar.gz` |
| Algo falla y quieres avisar | `xnvg informe` deja un archivo en el Escritorio, sin número de serie, usuario ni MAC |
| Una app va peor o falla | `xnvg ajustes` muestra los ajustes; `xnvg normal` los devuelve a como vienen |
| Smooth Motion molesta (latencia) | `sudo xnvg ajustes smooth-motion no` |
| El ratón USB no responde al despertar | Desenchufar y enchufar (es el controlador USB de la placa) |
| macOS dice «Core i5» con un Ryzen | Esperado: es `revcpu=0`, evita cierres de apps causados por RestrictEvents |

Lo que no funciona o no está probado: [PENDIENTES.md](PENDIENTES.md). Compilar y mantener: [MANTENER.md](MANTENER.md).
