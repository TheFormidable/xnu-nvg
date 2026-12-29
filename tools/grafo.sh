#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# Mapa consultable del repo con Graphify (Apache-2.0). Local: sin IA, sin claves, 0 tokens.
# Uso: tools/grafo.sh                      reconstruye graphify-out/
#      tools/grafo.sh query "pregunta"     (o: explain X, path A B, affected X)
#      tools/grafo.sh muertas              documentos que citan cosas que ya no existen
# Solo necesita uv; la primera vez descarga Graphify con versión fijada.
set -e
cd "$(dirname "$0")/.."
g() {
  env -u ANTHROPIC_API_KEY -u OPENAI_API_KEY -u GEMINI_API_KEY -u GOOGLE_API_KEY \
      -u MOONSHOT_API_KEY -u DEEPSEEK_API_KEY \
      uvx --exclude-newer 2026-12-30T00:00:00Z --from graphifyy==0.9.137 graphify "$@"
}
build() { g update . && python3 tools/grafo_limpia.py; }
case "${1:-update}" in
  update) build ;;
  muertas) python3 tools/refs_muertas.py ;;
  query|explain|path|affected) build >/dev/null 2>&1; g "$@" ;;
  *) echo "uso: tools/grafo.sh [update|muertas|query|explain|path|affected] ..." >&2; exit 2 ;;
esac
