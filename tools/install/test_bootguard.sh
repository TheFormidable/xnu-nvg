#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-only
# Host test of xnvg-bootguard.sh with shims (nvram, pgrep, ioreg, sysctl, stat, shutdown, sleep): no root, no Mac.
set -u
H=$(cd "$(dirname "$0")" && pwd); T=$(mktemp -d); trap 'rm -rf "$T"' EXIT
fails=0; checks=0
ok() { checks=$((checks + 1)); if eval "$2"; then echo "ok   $1"; else echo "FAIL $1"; fails=$((fails + 1)); fi; }
mkdir -p "$T/bin"
cat > "$T/bin/nvram" <<'EOF'
#!/bin/bash
S=$XNVG_GUARD_ROOT/nvram; mkdir -p "$S"
case "$1" in
  -d) rm -f "$S/$2";;
  *=*) printf '%s' "${1#*=}" > "$S/${1%%=*}";;
  *) [ -f "$S/$1" ] || exit 1; printf '%s\t%s\n' "$1" "$(cat "$S/$1")";;
esac
EOF
cat > "$T/bin/pgrep" <<'EOF'
#!/bin/bash
# one pid per call, from the list in $XNVG_GUARD_ROOT/pids (the last one repeats)
f=$XNVG_GUARD_ROOT/pids; [ -s "$f" ] || exit 1
p=$(head -1 "$f"); [ "$(wc -l < "$f")" -gt 1 ] && { tail -n +2 "$f" > "$f.t"; mv "$f.t" "$f"; }; [ "$p" = - ] && exit 1; echo "$p"
EOF
cat > "$T/bin/ioreg" <<'EOF'
#!/bin/bash
for a; do case " $IOREG_HAS " in *" $a "*) echo "+-o $a  <class $a>";; esac; done
EOF
cat > "$T/bin/sysctl" <<'EOF'
#!/bin/bash
echo "{ sec = 1000, usec = 912475 } Thu Jan  1"
EOF
cat > "$T/bin/stat" <<'EOF'
#!/bin/bash
[ "$2" = %Su ] && { echo "$CONSOLE"; exit 0; }
echo 2000
EOF
cat > "$T/bin/shutdown" <<'EOF'
#!/bin/bash
echo "$*" >> "$XNVG_GUARD_ROOT/shutdown"
EOF
printf '#!/bin/bash\nexit 0\n' > "$T/bin/sleep"
chmod +x "$T/bin"/*
run() {  # run NAME BOOTARGS PIDS... : a fresh root with those boot-args
  R=$T/$1; rm -rf "$R"; mkdir -p "$R/nvram" "$R/Library/Logs/DiagnosticReports"
  printf '%s' "$2" > "$R/nvram/boot-args"; shift 2
  printf '%s\n' "$@" > "$R/pids"
}
go() { PATH="$T/bin:$PATH" XNVG_GUARD_ROOT=$R XNVG_GUARD_WAIT=1 bash "$H/xnvg-bootguard.sh"; }
# 1. no xnvgguard=1: nothing at all
run a "xnvg=1" 100; printf '%%01' > "$R/nvram/xnvg-starts"
IOREG_HAS="XnuNvgRM" CONSOLE=ike go
ok "without xnvgguard=1 the count stays" '[ "$(cat $T/a/nvram/xnvg-starts)" = %01 ]'
# 2. a good start: same WindowServer, no report
run b "xnvg=1 xnvgguard=1" 100; printf '%%01' > "$R/nvram/xnvg-starts"
IOREG_HAS="XnuNvgRM NVGFramebuffer" CONSOLE=ike go
ok "a stable desktop clears xnvg-starts" '[ ! -e $T/b/nvram/xnvg-starts ]'
ok "and says so in the log" 'grep -q "a good start" "$T/b/Library/Logs/xnvg-bootguard.log"'
# 3. WindowServer loop on our display at the login window: count 2 and one restart
run c "xnvg=1 xnvgguard=1" 100 101 102 103 104 105 106 107 108
printf '%%01' > "$R/nvram/xnvg-starts"; for i in 1 2 3; do : > "$R/Library/Logs/DiagnosticReports/WindowServer-$i.ips"; done
IOREG_HAS="XnuNvgRM NVGFramebuffer" CONSOLE=root go
ok "a WindowServer loop sets xnvg-starts to 2" '[ "$(cat $T/c/nvram/xnvg-starts)" = %02 ]'
ok "and restarts once from the login window" '[ "$(wc -l < $T/c/shutdown | tr -d " ")" = 1 ]'
IOREG_HAS="XnuNvgRM NVGFramebuffer" CONSOLE=root go
ok "a second loop does not restart again" '[ "$(wc -l < $T/c/shutdown | tr -d " ")" = 1 ]'
# 4. a loop on someone else's display (NVGFramebuffer absent) changes nothing
run d "xnvg=1 xnvgguard=1" 100 101 102 103 104 105 106 107 108; printf '%%01' > "$R/nvram/xnvg-starts"
IOREG_HAS="XnuNvgRM" CONSOLE=root go
ok "a loop without NVGFramebuffer neither turns the driver off nor restarts" '[ "$(cat $T/d/nvram/xnvg-starts 2>/dev/null)" != %02 ] && [ ! -e $T/d/shutdown ]'
# 5. the gate closed (count 2, no XnuNvgRM) with a previous driver kept: restore, clear, restart
run e "xnvg=1 xnvgguard=1" 100; printf '%%02' > "$R/nvram/xnvg-starts"
S="$R/Library/Application Support/xnu-nvg/bootguard"; mkdir -p "$S"; printf '#!/bin/bash\ntouch "%s/did-restore"\n' "$R" > "$S/restore.sh"; chmod +x "$S/restore.sh"
IOREG_HAS="" CONSOLE=root go
ok "a closed gate restores the previous driver" '[ -e $T/e/did-restore ] && [ ! -e $T/e/nvram/xnvg-starts ] && [ "$(wc -l < $T/e/shutdown | tr -d " ")" = 1 ]'
# 6. closed gate without a previous driver: it only logs
run f "xnvg=1 xnvgguard=1" 100; printf '%%02' > "$R/nvram/xnvg-starts"
IOREG_HAS="" CONSOLE=root go
ok "a closed gate without a backup only logs" '[ "$(cat $T/f/nvram/xnvg-starts)" = %02 ] && [ ! -e $T/f/shutdown ] && grep -q "kept the driver off" "$T/f/Library/Logs/xnvg-bootguard.log"'
echo "test_bootguard: $checks checks, $fails failed: $([ $fails = 0 ] && echo PASS || echo FAIL)"
[ $fails = 0 ]
