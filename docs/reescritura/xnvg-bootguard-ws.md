# tools/install/xnvg-bootguard-ws.sh

Lo carga `xnvg-bootguard.sh` al final (`.`); usa sus `say`, `$DR`, `$STATE`, `$WAIT` y `$n`, y termina el proceso con
`exit 0`. Bash 3.2.

- Cuenta como caída cada `WindowServer*.ips` de `$DR` modificado desde el arranque (`sysctl -n kern.boottime`; `stat -f %m`).
  Sin hora de arranque, cero.
- Vigila unos 240 s. Sin WindowServer (`pgrep -x`, el primero): espera 5 s. Anota cada PID distinto que vea.
- Con uno: cuenta informes, espera `$WAIT` s y vuelve a mirar. Mismo PID y sin informes nuevos = arranque bueno: borra
  `xnvg-starts` y `xnvg-ws-loop` de NVRAM y `$STATE/restored`, registra «... a good start (xnvg-starts cleared)» y sale.
- Bucle de caídas = 3 o más informes desde el arranque, o 4 o más PID distintos, y `NVGFramebuffer` presente en
  `ioreg`: pone `xnvg-starts=%02` y `xnvg-ws-loop=1` y lo registra. Reinicia (`shutdown -r now`) solo si antes no
  existía `xnvg-ws-loop` y la consola es de `root` (ventana de inicio de sesión). Sale.
- Si se agota el tiempo: registra que no hubo escritorio estable y que el arranque conserva su cuenta (`$n`).

Prueba: `tools/install/test_bootguard.sh` (9 casos).
