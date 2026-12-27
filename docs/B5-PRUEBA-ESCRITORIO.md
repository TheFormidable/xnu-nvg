# Prueba de recuperación en WindowServer (M1/PB1)

> **26-dic-2026, reinicio35: PASS** con fallo provocado (WindowServer sigue, dispositivo reconstruido). Confirmado a ojo por Isaac.

> Desde el 26-dic la recuperación viene activada también en el escritorio: no hay que activar nada. `probar` no provoca el
> fallo si el escritorio no se reconstruiría: dice `RECUPERACION NO PROBADA` y el motivo, y la pantalla sigue igual.
> Intentos anteriores (reinicio26, 27 y 30): docs/B5-RECONSTRUIR.md.

Con Isaac delante. Guardar el trabajo abierto antes: si falla, se pierde la sesión.

Todo en un guion: `sh tools/pruebas/recuperacion.sh probar`. `quitar` la apaga (`NVG_RECOVER=0`) y `activar` la devuelve;
los dos valen desde el siguiente reinicio del Mac, porque cerrar sesión no reinicia WindowServer.

## 1. Comprobar que está puesta (sin fallo)

```sh
log show --last boot --style compact --predicate 'process == "WindowServer" AND eventMessage CONTAINS "recovery after a GPU fault"' | tail -2
```

Tiene que decir `armed`. Con un paquete hasta reinicio35 no sale esa línea y hace falta `NVG_RECOVER=1` en env.txt.

## 2. Provocar el fallo

Con un par de ventanas abiertas, en Terminal (un solo comando; mover el ratón mientras tanto):

```sh
a=$(pgrep -x WindowServer); x=$(sudo dmesg | grep -c 'Xid'); sudo mkdir -p /Users/Shared/xnu-nvg/live; sudo touch /Users/Shared/xnu-nvg/live/FAULT_TEST-WindowServer; sleep 30; echo "WindowServer $a -> $(pgrep -x WindowServer)"; echo "Xid $x -> $(sudo dmesg | grep -c 'Xid')"; log show --last 2m --style compact --predicate 'process == "WindowServer" AND eventMessage CONTAINS "NVGMetal:"' | grep -E "fault test|rebuilt|not rebuilt"; sudo rm /Users/Shared/xnu-nvg/live/FAULT_TEST-WindowServer
```

El fichero solo vale si es de root y tiene menos de 60 s; cada proceso lo atiende una vez.

## Éxito (todo)

1. Sale `fault test asked` y después `device rebuilt after a GPU fault (generation 1)`.
2. El pid de WindowServer no cambia (no vuelve la pantalla de inicio de sesión).
3. La pantalla vuelve a dibujar (en reinicio35, tras unos 19 s parada) y se pueden abrir ventanas nuevas.
4. Sube el contador de Xid solo por ese fallo (una tanda, no sigue creciendo).

## Fallo y vuelta atrás

Pantalla de inicio de sesión, pid distinto, pantalla negra más de 30 s o `not rebuilt: <motivo>`: copiar la salida (o el
`log show`) y apagar la recuperación. Si la pantalla no responde, apagar con el botón y arrancar otra vez: el fichero de
fallo ya no vale y el fallo no se repite.

```sh
sh tools/pruebas/recuperacion.sh quitar; sudo rm -f /Users/Shared/xnu-nvg/live/FAULT_TEST-WindowServer
```

El bundle anterior se repone con `sudo metal/install/nvgmetal_install.sh install <bundle anterior>` y un reinicio.
