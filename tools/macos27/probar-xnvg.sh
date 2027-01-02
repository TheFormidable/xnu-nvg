#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# probar-xnvg.sh: step 2 on macOS 27 with Anathema. XnuNvgRM loads but stays inert without xnvg=1 in boot-args,
# so: keep it (anathema-driver keep, only in the start that tries it; harmless without xnvg=1) and write
# \anathema\xargs-try.txt = the current \anathema\xargs.txt plus xnvg=1, which Anathema's loader uses for ONE start
# and then renames (docs/boot-report.md): the start after that is back on xargs.txt. xargs.txt itself is not touched.
#   sh probar-xnvg.sh      then restart
set -u
die() { echo "ALTO: $*" >&2; exit 1; }
AD=$(command -v anathema-driver || ls /usr/local/bin/anathema-driver /Library/Anathema/anathema-driver 2>/dev/null | head -1)
[ -n "$AD" ] || die "no encuentro anathema-driver"
if "$AD" list 2>&1 | grep -q 'XnuNvgRM.*being tried now'; then
  echo "Conservando XnuNvgRM (pide tu contraseña; sin xnvg=1 no hace nada)"; "$AD" keep XnuNvgRM || die "keep falló"
else
  "$AD" list 2>&1 | grep -q 'XnuNvgRM' || die "XnuNvgRM no está en Anathema: repite probar-rm.sh"
fi
# the ESP with \anathema\xargs.txt: the EFI partitions, mounted if they are not
E=""
for p in $(diskutil list | awk '$2 == "EFI" {print $NF}'); do
  m=$(diskutil info "$p" | awk -F': *' '/Mount Point/ {print $2}')
  if [ -z "$m" ]; then sudo diskutil mount "$p" >/dev/null 2>&1; m=$(diskutil info "$p" | awk -F': *' '/Mount Point/ {print $2}'); fi
  [ -n "$m" ] && [ -f "$m/anathema/xargs.txt" ] && { E=$m; echo "EFI de Anathema: $p en $m"; break; }
done
[ -n "$E" ] || die "no encuentro la partición EFI con anathema/xargs.txt"
A=$(tr -d '\r\n' < "$E/anathema/xargs.txt")
echo "boot-args actuales: $A" | sed -E 's/(boot-uuid|rd)=[^ ]*/\1=…/g'
case " $A " in *" xnvg="*) N=$(printf '%s' "$A" | sed -E 's/(^| )xnvg=[^ ]*/\1xnvg=1/');; *) N="$A xnvg=1";; esac
printf '%s\n' "$N" | sudo tee "$E/anathema/xargs-try.txt" >/dev/null || die "no pude escribir xargs-try.txt"
echo "xargs-try.txt (un solo arranque): $N" | sed -E 's/(boot-uuid|rd)=[^ ]*/\1=…/g'
echo "LISTO: reinicia. Al entrar: sh ~/registros.sh"
