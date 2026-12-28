#!/bin/sh
# Saca del árbol de trabajo lo listado en copiados.txt, para no leerlo al reescribir.
# Uso: sh tools/reescritura/sala_limpia.sh      (volver: git sparse-checkout disable)
set -eu
cd "$(git rev-parse --show-toplevel)"
{ echo '/*'; grep -vE '^(#|$)' tools/reescritura/copiados.txt | sed 's|^|!/|'; } |
	git sparse-checkout set --no-cone --stdin
