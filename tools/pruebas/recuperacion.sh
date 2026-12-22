#!/bin/sh
# tools/pruebas/recuperacion.sh activar|probar|quitar: recuperación de la GPU en WindowServer (M1/PB1, docs/B5-PRUEBA-ESCRITORIO.md).
# Sin reiniciar: activar y quitar solo piden cerrar sesión. probar usa sudo y no toca el cerrojo de GPU.
D=${NVG_DIR:-/Users/Shared/xnu-nvg}
ENV=$D/env.txt
F=$D/live/FAULT_TEST-WindowServer

cerrar_sesion() {
    printf '\n*** SE VA A CERRAR LA SESIÓN. Guarda tu trabajo. Enter para seguir, Ctrl-C para no hacerlo. ***\n'
    read -r _ || exit 1
    osascript -e 'tell application "System Events" to log out'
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
    echo "Activado. Entra al volver a iniciar sesión; después, con ventanas abiertas: sh $0 probar"
    cerrar_sesion ;;
probar)
    grep -q '^NVG_RECOVER=1$' "$ENV" 2>/dev/null || { echo "Falta activar: sh $0 activar"; exit 1; }
    a=$(pgrep -x WindowServer) || { echo "No hay WindowServer"; exit 1; }
    printf '\n*** Fallo de GPU provocado en el escritorio. Si falla: vuelta al inicio de sesión o pantalla negra (botón de apagado).\n    Guarda tu trabajo. Enter para seguir, Ctrl-C para salir. ***\n'
    read -r _ || exit 1
    sudo -v || exit 1
    x=$(sudo dmesg | grep -c Xid)
    trap 'sudo rm -f "$F"' EXIT
    trap 'exit 130' INT TERM HUP
    sudo touch "$F" || exit 1
    echo "Mueve el ratón; 30 s..."
    sleep 30
    b=$(pgrep -x WindowServer)
    y=$(sudo dmesg | grep -c Xid)
    l=$(log show --last 2m --style compact --predicate 'process == "WindowServer" AND eventMessage CONTAINS "NVGMetal:"' | grep -E 'fault test|rebuilt|not rebuilt')
    echo "$l"
    echo "WindowServer $a -> $b; Xid $x -> $y"
    if [ "$a" = "$b" ] && echo "$l" | grep -q 'device rebuilt after'; then
        echo "RECUPERACION PASS (comprueba a ojo que la pantalla dibuja y abre una ventana nueva)"
    else
        echo "RECUPERACION FAIL: pásame esta salida y ejecuta: sh $0 quitar"
        exit 1
    fi ;;
quitar)
    sudo rm -f "$F"
    quitar_linea || exit 1
    echo "Quitado."
    cerrar_sesion ;;
*)
    echo "uso: sh $0 activar|probar|quitar"; exit 2 ;;
esac
