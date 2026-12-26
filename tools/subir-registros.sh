#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-only
# subir-registros.sh: los registros en crudo van a github.com/TheFormidable/k1-results; aquí quedan *.md y checks.txt.
#   tools/subir-registros.sh k1-results/CARPETA [...]
# Clona ese repositorio junto a este (o usa NVG_K1_REPO), copia las carpetas sin el número de serie ni el UUID del
# equipo, hace commit y push.
set -euo pipefail
X=$(cd "$(dirname "$0")/.." && pwd -P)
R=${NVG_K1_REPO:-$(dirname "$X")/k1-results-repo}
die() { echo "REGISTROS FAIL $*" >&2; exit 1; }
[ $# -gt 0 ] || die "uso: tools/subir-registros.sh k1-results/CARPETA [...]"
[ -d "$R/.git" ] || git clone -q https://github.com/TheFormidable/k1-results "$R" || die "no pude clonar en $R"
git -C "$R" pull -q --rebase || die "no pude actualizar $R"
IDS=$(ioreg -rd1 -c IOPlatformExpertDevice 2>/dev/null | awk -F'"' '/"IOPlatform(SerialNumber|UUID)"/{print $4}') || IDS=
for d in "$@"; do
  s=$(cd "$d" 2>/dev/null && pwd -P) || die "no existe $d"
  case $s in "$X"/k1-results/?*) ;; *) die "$d no está dentro de k1-results/" ;; esac
  n=${s#"$X"/k1-results/}
  mkdir -p "$R/$n"; cp -R "$s/." "$R/$n/"
  for i in $IDS; do
    { grep -rlaF -- "$i" "$R/$n" || true; } | while IFS= read -r f; do LC_ALL=C sed "s/$i/OMITIDO/g" "$f" > "$f.tmp"; cat "$f.tmp" > "$f"; rm -f "$f.tmp"; done
  done
  # el número de serie también sale en hexadecimal (serial-number = <...>)
  { grep -rlaE 'serial-number"? *= *<[0-9a-f]+>' "$R/$n" || true; } | while IFS= read -r f; do LC_ALL=C sed -E 's/(serial-number"? *= *)<[0-9a-f]+>/\1<omitido>/g' "$f" > "$f.tmp"; cat "$f.tmp" > "$f"; rm -f "$f.tmp"; done
  git -C "$R" add -A -f -- "$n"
done
if git -C "$R" diff --cached --quiet; then echo "REGISTROS sin cambios"; exit 0; fi
git -C "$R" commit -qm "Registros: $*" && git -C "$R" push -q || die "no pude subir; la copia está en $R"
echo "REGISTROS PASS $* -> github.com/TheFormidable/k1-results"
