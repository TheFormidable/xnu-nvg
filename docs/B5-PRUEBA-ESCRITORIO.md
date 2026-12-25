# Prueba de recuperación en WindowServer (M1/PB1)

> **Nota (24-dic-2026):** escrita para reinicio16 y **no ejecutada** (no validado físicamente). El interruptor sigue igual; el NVGMetal que use debe ser el instalado hoy.
> Con el próximo paquete (compuerta `NVG_GATE` y liberación de retenciones), sin recompilar nada aparte:
> `sh tools/pruebas/recuperacion.sh activar` (reinicia el Mac), luego `probar`; vuelta atrás `quitar`.
>
> 24-dic, reinicio26: FAIL con pantalla negra porque la activación solo cerraba sesión; WindowServer seguía sin
> `NVG_RECOVER` y la recuperación no llegó a ejecutarse (`k1-results/reinicio26-post/recuperacion`). Aparte, sin causa:
> el WindowServer nuevo tras el watchdog no hizo ningún flip.
>
> 25-dic: revisión con errores arreglados (docs/B5-RECONSTRUIR.md, «Revisión del 25-dic»). `probar` ya no provoca el
> fallo si el escritorio no se reconstruiría: dice `RECUPERACION NO PROBADA` y el motivo, y la pantalla sigue igual.

Con Isaac delante, después de reinicio16 y con un NVGMetal que incluya `nvgFaultTestIfAsked` (NVGMTLDevice.m). Guardar el
trabajo abierto antes: si falla, se pierde la sesión.

Todo en un guion: `sh tools/pruebas/recuperacion.sh activar` (reinicia), luego `probar`; vuelta atrás `quitar`.

## 1. Activar (una vez)

El bundle se recompila tras reinicio16 sobre lo instalado (no usar uno armado antes: bajaría de versión). Instalarlo
(`sudo metal/install/nvgmetal_install.sh install <bundle>`), y luego:

```sh
f=/Users/Shared/xnu-nvg/env.txt; grep -q '^NVG_RECOVER=1$' "$f" 2>/dev/null || echo NVG_RECOVER=1 >> "$f"; mkdir -p /Users/Shared/xnu-nvg/live; sudo reboot
```

## 2. Provocar el fallo

Con un par de ventanas abiertas, en Terminal (un solo comando; mover el ratón mientras tanto):

```sh
a=$(pgrep -x WindowServer); x=$(sudo dmesg | grep -c 'Xid'); sudo touch /Users/Shared/xnu-nvg/live/FAULT_TEST-WindowServer; sleep 30; echo "WindowServer $a -> $(pgrep -x WindowServer)"; echo "Xid $x -> $(sudo dmesg | grep -c 'Xid')"; log show --last 2m --style compact --predicate 'process == "WindowServer" AND eventMessage CONTAINS "NVGMetal:"' | grep -E "fault test|rebuilt|not rebuilt"; sudo rm /Users/Shared/xnu-nvg/live/FAULT_TEST-WindowServer
```

El fichero solo vale si es de root y tiene menos de 60 s; cada proceso lo atiende una vez.

## Éxito (todo)

1. Sale `fault test asked` y después `device rebuilt after a GPU fault (generation 1)`.
2. El pid de WindowServer no cambia (no vuelve la pantalla de inicio de sesión).
3. La pantalla sigue dibujando (un parón de pocos segundos vale) y se pueden abrir ventanas nuevas.
4. Sube el contador de Xid solo por ese fallo (una tanda, no sigue creciendo).

Con éxito: `NVG_RECOVER` pasa a activo por defecto también en WindowServer (metal/core/nvg_device.c, `rec_on`), se anota
M1/PB1 y se quita la línea de env.txt.

## Fallo y vuelta atrás

Pantalla de inicio de sesión, pid distinto, pantalla negra más de 30 s o `not rebuilt: <motivo>`: copiar la salida (o el
`log show`) y quitar la activación. Si la pantalla no responde, apagar con el botón y arrancar otra vez: el fichero de
fallo ya no vale y el fallo no se repite.

```sh
sed -i '' '/^NVG_RECOVER=1$/d' /Users/Shared/xnu-nvg/env.txt; sudo rm -f /Users/Shared/xnu-nvg/live/FAULT_TEST-WindowServer
```

El bundle anterior se repone con `sudo metal/install/nvgmetal_install.sh install <bundle anterior>` y un reinicio.

## reinicio16 (bundle ya armado en el Mac)

`~/xnu-nvg-work/b5/NVGMetal-pb1-r16.bundle`: lo instalado (2f2018ea) más solo el fallo a petición, firmado B2. Activar:

```sh
cd ~/xnu-nvg-work/wt-pb1r16 && sudo metal/install/nvgmetal_install.sh install ~/xnu-nvg-work/b5/NVGMetal-pb1-r16.bundle && printf '\nNVG_RECOVER=1\n' >> /Users/Shared/xnu-nvg/env.txt && mkdir -p /Users/Shared/xnu-nvg/live && sudo reboot
```

Provocar el fallo: el comando del apartado 2. Vuelta atrás (deja el NVGMetal de reinicio16):

```sh
sed -i '' '/^NVG_RECOVER=1$/d' /Users/Shared/xnu-nvg/env.txt; sudo rm -f /Users/Shared/xnu-nvg/live/FAULT_TEST-WindowServer; cd ~/xnu-nvg-work/wt-pb1r16 && sudo metal/install/nvgmetal_install.sh restore && sudo reboot
```
