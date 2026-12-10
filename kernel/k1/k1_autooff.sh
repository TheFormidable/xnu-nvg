#!/bin/sh
# k1_autooff.sh - a clean power-off after a K1 test boot, instead of holding the power button.
#
# The K1 24H241 test boots of 2026-12-10 all ended without a shutdown record: the screen was dead after WindowServer's
# crash and the machine was cut. The test boot runs from the same APFS volume as the daily one, so every cut risks it.
#
# Installed as a LaunchDaemon, it does nothing unless the boot-args carry xnvgcrumb=1 (the stick's boot only). Then:
#   - a WindowServer crash report written during this boot: wait 30 s (the logs reach the disk), power off;
#   - 8 minutes with no such report: power off if no one is logged in, else leave the machine alone.
# A login does not end the watch: the 17:40 boot logged in by itself (auto-login) and WindowServer died 90 s later.
# "touch /Users/Shared/nvg-k1-keep" (over SSH, say) cancels it.
#
# usage: sudo sh kernel/k1/k1_autooff.sh install | uninstall        (the daemon runs the installed copy with "run")
set -u
DIR="/Library/Application Support/xnu-nvg"
BIN="$DIR/k1-autooff.sh"
PLIST=/Library/LaunchDaemons/com.theformidable.xnu-nvg.k1-autooff.plist
REPORTS=${NVG_K1_REPORTS:-/Library/Logs/DiagnosticReports}
KEEP=${NVG_K1_KEEP:-/Users/Shared/nvg-k1-keep}

k1_boot() { case " $1 " in *" xnvgcrumb=1 "*) return 0 ;; *) return 1 ;; esac; }
crashed() { [ -n "$(find "$REPORTS" -name 'WindowServer*.ips' -newer "$1" 2>/dev/null | head -1)" ]; }
logged_in() { u=$(stat -f %Su /dev/console 2>/dev/null); [ -n "$u" ] && [ "$u" != root ] && [ "$u" != _windowserver ]; }

watch() {   # watch <marker file> <step seconds> <limit seconds>: prints why to power off, or nothing
    t=0
    while [ "$t" -lt "$3" ]; do
        sleep "$2"; t=$((t + $2))
        [ -e "$KEEP" ] && return 0
        if crashed "$1"; then echo "WindowServer crashed"; return 0; fi
    done
    logged_in || echo "no one logged in"
}

case "${1:-}" in
run)
    k1_boot "$(/usr/sbin/sysctl -n kern.bootargs)" || exit 0
    rm -f "$KEEP"
    mark=/var/run/nvg-k1-autooff.start
    : > "$mark"
    why=$(watch "$mark" 10 480)
    [ -n "$why" ] || exit 0
    logger -p user.notice "xnu-nvg K1: clean power off ($why)"
    sleep 30
    [ -e "$KEEP" ] && exit 0
    sync; sync
    exec /sbin/shutdown -h now
    ;;
install)
    [ "$(id -u)" = 0 ] || { echo "run with sudo" >&2; exit 1; }
    mkdir -p "$DIR" && cp "$0" "$BIN" && chown root:wheel "$BIN" && chmod 755 "$BIN" || exit 1
    cat > "$PLIST" <<EOF
<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">
<plist version="1.0"><dict>
  <key>Label</key><string>com.theformidable.xnu-nvg.k1-autooff</string>
  <key>ProgramArguments</key><array><string>/bin/sh</string><string>$BIN</string><string>run</string></array>
  <key>RunAtLoad</key><true/>
</dict></plist>
EOF
    chown root:wheel "$PLIST" && chmod 644 "$PLIST" || exit 1
    echo "K1_AUTOOFF INSTALLED: acts only on boots with xnvgcrumb=1"
    ;;
uninstall)
    [ "$(id -u)" = 0 ] || { echo "run with sudo" >&2; exit 1; }
    rm -f "$PLIST" "$BIN"
    echo "K1_AUTOOFF REMOVED"
    ;;
test)   # the decisions, with no root, no daemon and no power off
    t=$(mktemp -d) || exit 1
    REPORTS=$t KEEP=$t/keep
    : > "$t/mark"
    fail=0
    k1_boot "-v xnvgcrumb=1 nvga=1" || fail=1
    k1_boot "-v nvfb=1 nvaccel=1" && fail=1
    logged_in() { return 1; }
    [ "$(watch "$t/mark" 1 2)" = "no one logged in" ] || fail=1
    logged_in() { return 0; }
    [ -z "$(watch "$t/mark" 1 2)" ] || fail=1
    sleep 1; : > "$t/WindowServer-x.ips"
    [ "$(watch "$t/mark" 1 3)" = "WindowServer crashed" ] || fail=1
    : > "$t/keep"
    [ -z "$(watch "$t/mark" 1 3)" ] || fail=1
    rm -rf "$t"
    [ "$fail" = 0 ] && echo "K1_AUTOOFF_TEST PASS" || { echo "K1_AUTOOFF_TEST FAIL"; exit 1; }
    ;;
*)
    echo "usage: sudo sh $0 install | uninstall   (test: no root)" >&2; exit 2 ;;
esac
