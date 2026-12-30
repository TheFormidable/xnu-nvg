#!/bin/sh
# tools/pruebas/recuperacion.sh activar|probar|quitar: recuperación de la GPU en WindowServer (M1/PB1, docs/B5-PRUEBA-ESCRITORIO.md).
# La recuperación viene activada (nvg_device.c, nvg_recover_wanted); quitar la apaga con NVG_RECOVER=0 en env.txt y activar
# borra esa línea. WindowServer lee env.txt al arrancar y cerrar sesión no lo reinicia: los dos piden reiniciar el Mac.
# probar usa sudo y no toca el cerrojo de GPU; si el escritorio no se reconstruiría, el driver no provoca el fallo y lo dice.
D=${NVG_DIR:-/Users/Shared/xnu-nvg}
ENV=$D/env.txt
F=$D/live/FAULT_TEST-WindowServer
SUDO=${NVG_SUDO-sudo}   # env.txt is root's

reiniciar() {
    printf '\n*** SE VA A REINICIAR EL MAC. Guarda tu trabajo. Enter para seguir, Ctrl-C para no hacerlo. ***\n'
    read -r _ || exit 1
    sudo reboot
}
quitar_linea() {
    [ -f "$ENV" ] || return 0
    t=$(grep -v '^NVG_RECOVER=' "$ENV")
    if [ -n "$t" ]; then printf '%s\n' "$t"; fi | $SUDO tee "$ENV" > /dev/null
}

case "$1" in
activar)
    quitar_linea || exit 1
    mkdir -p "$D/live" || exit 1
    echo "Activado. Entra al reiniciar; después, con ventanas abiertas: sh $0 probar"
    reiniciar ;;
probar)
    grep -q '^NVG_RECOVER=0' "$ENV" 2>/dev/null && { echo "La recuperación está apagada: sh $0 activar"; exit 1; }
    a=$(pgrep -x WindowServer) || { echo "No hay WindowServer"; exit 1; }
    printf '\n*** Fallo de GPU provocado en el escritorio. Si falla: vuelta al inicio de sesión o pantalla negra (botón de apagado).\n    Guarda tu trabajo. Enter para seguir, Ctrl-C para salir. ***\n'
    read -r _ || exit 1
    sudo -v || exit 1
    x=$(sudo dmesg | grep -c Xid)
    trap 'sudo rm -f "$F"' EXIT
    trap 'exit 130' INT TERM HUP
    { [ -d "$D/live" ] || sudo mkdir -p "$D/live"; } && sudo touch "$F" || exit 1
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
    mkdir -p "$D" 2>/dev/null; quitar_linea && echo NVG_RECOVER=0 | $SUDO tee -a "$ENV" > /dev/null || exit 1
    echo "Apagada desde el próximo reinicio del Mac. Volver a activarla: sh $0 activar" ;;
*)
    echo "uso: sh $0 activar|probar|quitar"; exit 2 ;;
esac
