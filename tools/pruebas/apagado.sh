#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# Read only, after restarting: did the last shutdown or restart wait on a driver that would not detach?
P='eventMessage CONTAINS "stalling for detach" OR eventMessage CONTAINS "NVRM: shutdown" OR eventMessage CONTAINS "busy timeout"'
S=$(log show --last 1d --style compact --predicate "$P" 2>/dev/null | grep -v '^Timestamp' | grep -v '^Filtering')
printf '%s\n' "$S" | tail -20
if printf '%s\n' "$S" | grep -q 'stalling for detach'; then echo "APAGADO FAIL: hubo espera de detach"; exit 1; fi
if printf '%s\n' "$S" | grep -q 'NVRM: shutdown'; then echo "APAGADO PASS"; else echo "APAGADO SIN DATOS: el registro no guardó el apagado"; fi
