#!/bin/sh
# tools/pruebas/recuperacion.sh activar|probar|quitar: recuperación de la GPU en WindowServer (M1/PB1, docs/B5-PRUEBA-ESCRITORIO.md).
# WindowServer lee env.txt al arrancar y cerrar sesión no lo reinicia: activar pide reiniciar el Mac. probar usa sudo y
# no toca el cerrojo de GPU.
D=${NVG_DIR:-/Users/Shared/xnu-nvg}
ENV=$D/env.txt
F=$D/live/FAULT_TEST-WindowServer

reiniciar() {
    printf '\n*** SE VA A REINICIAR EL MAC. Guarda tu trabajo. Enter para seguir, Ctrl-C para no hacerlo. ***\n'
    read -r _ || exit 1
    sudo reboot
}
# 1 si el proceso $1 arrancó después de la última escritura de env.txt (si no, no ha leído NVG_RECOVER)
leyo_env() {
    e=$(ps -o etime= -p "$1" | awk '{ n = split($1, t, "[-:]"); s = 0; m[1] = 1; m[2] = 60; m[3] = 3600; m[4] = 86400
        for (i = 0; i < n; i++) s += t[n - i] * m[i + 1]; print s }')
    w=$(stat -c %Y "$ENV" 2>/dev/null || stat -f %m "$ENV")
    [ -n "$e" ] && [ -n "$w" ] && [ "$e" -le $(($(date +%s) - w)) ]
}
quitar_linea() {
    [ -f "$ENV" ] || return 0
    t=$(grep -v '^NVG_RECOVER=1$' "$ENV")
    printf '%s\n' "$t" > "$ENV"
}

case "$1" in
activar)
    grep -q '^NVG_RECOVER=1$' "$ENV" 2>/dev/null || { [ -s "$ENV" ] && [ -n "$(tail -c1 "$ENV")" ] && echo >> "$ENV"; echo NVG_RECOVER=1 >> "$ENV"; } || exit 1
    mkdir -p "$D/live" || exit 1
    echo "Activado. Entra al reiniciar; después, con ventanas abiertas: sh $0 probar"
    reiniciar ;;
probar)
    grep -q '^NVG_RECOVER=1$' "$ENV" 2>/dev/null || { echo "Falta activar: sh $0 activar"; exit 1; }
    a=$(pgrep -x WindowServer) || { echo "No hay WindowServer"; exit 1; }
    leyo_env "$a" || { echo "WindowServer arrancó antes de activar y no lo ha leído: reinicia el Mac (sudo reboot) y repite."; exit 1; }
    printf '\n*** Fallo de GPU provocado en el escritorio. Si falla: vuelta al inicio de sesión o pantalla negra (botón de apagado).\n    Guarda tu trabajo. Enter para seguir, Ctrl-C para salir. ***\n'
    read -r _ || exit 1
    sudo -v || exit 1
    x=$(sudo dmesg | grep -c Xid)
    trap 'sudo rm -f "$F"' EXIT
    trap 'exit 130' INT TERM HUP
    sudo touch "$F" || exit 1
    echo "Mueve el ratón; hasta 60 s..."
    i=0; l=; b=$a
    while [ $i -lt 15 ]; do
        sleep 4; i=$((i + 1))
        b=$(pgrep -x WindowServer)
        l=$(log show --last 3m --style compact --predicate 'process == "WindowServer" AND eventMessage CONTAINS "NVGMetal:"' | grep -E 'fault test|rebuilt')
        [ "$a" = "$b" ] || break
        echo "$l" | grep -qE 'fault test not run|device rebuilt after' && break
    done
    y=$(sudo dmesg | grep -c Xid)
    echo "$l"
    echo "WindowServer $a -> $b; Xid $x -> $y"
    if echo "$l" | grep -q 'fault test not run'; then
        echo "RECUPERACION NO PROBADA: el fallo no se provocó porque el escritorio no se habría reconstruido (motivo arriba). La pantalla sigue igual. Pásame esta salida."
        exit 3
    elif [ "$a" = "$b" ] && echo "$l" | grep -q 'device rebuilt after'; then
        if echo "$l" | grep -q 'could not stay at their address'; then
            echo "RECUPERACION A MEDIAS: reconstruido, pero hubo memoria que cambió de dirección (línea arriba). Pásame esta salida."
            exit 1
        fi
        echo "RECUPERACION PASS (comprueba a ojo que la pantalla dibuja y abre una ventana nueva)"
    else
        echo "RECUPERACION FAIL: pásame esta salida y ejecuta: sh $0 quitar"
        exit 1
    fi ;;
quitar)
    sudo rm -f "$F"
    quitar_linea || exit 1
    echo "Quitado. WindowServer lo deja al próximo reinicio." ;;
*)
    echo "uso: sh $0 activar|probar|quitar"; exit 2 ;;
esac
