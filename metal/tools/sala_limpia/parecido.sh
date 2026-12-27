#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# Comprobación de parecido de sala limpia: líneas AÑADIDAS por los commits dados frente a un árbol externo.
# uso: parecido.sh <dir del árbol externo> <commit> [<commit>...]
# No imprime código del árbol externo: solo porcentajes de k-gramas e identificadores compartidos
# (kernel/accel/tools/clean_room_similarity.py). Calibración histórica: 0–6 % en norm k=24.
set -e
REF=$1; shift
REPO=$(git rev-parse --show-toplevel)
T=$(mktemp -d); mkdir -p "$T/new" "$T/base"
for c in "$@"; do
  git show --format= -U0 "$c" -- '*.c' '*.h' '*.m' '*.cpp' | awk -v d="$T/new" '/^\+\+\+ b\//{f=$2; sub(/^b\//,"",f); gsub("/","_",f); next} /^\+/{print substr($0,2) >> (d"/"f)}'
  for f in $(git show --format= --name-only "$c" -- '*.c' '*.h' '*.m' '*.cpp'); do
    git show "$c^:$f" > "$T/base/$(echo "$f" | tr / _)" 2>/dev/null || true
  done
done
ORIG=$(find "$REF" -type f \( -name '*.c' -o -name '*.h' -o -name '*.m' -o -name '*.mm' -o -name '*.cpp' -o -name '*.rs' \) | paste -sd, -)
BASE=$(ls "$T"/base/* 2>/dev/null | paste -sd, -)
NEW=$(ls "$T"/new/* | paste -sd, -)
python3 "$REPO/kernel/accel/tools/clean_room_similarity.py" "$BASE" "$ORIG" "$NEW"
rm -rf "$T"
