#!/bin/bash
# Shaders que las apps rechazaron en ejecución (auditoría 17-dic, causa 3). NVGMetal guarda cada etapa que air2nvvm o el
# compilador rechaza en <HOME>/Library/Caches/com.theformidable.nvgmetal/refused (<clave>.air + <clave>.job; NVG_REFUSED_DIR
# cambia la carpeta, "0" lo apaga; máximo 512).
#   refused_shaders.sh recoger [salida.tgz] [dir..]  (Mac) junta las carpetas por defecto, las de los contenedores de
#                                                apps, NVG_REFUSED_DIR y los dir dados
#   refused_shaders.sh repetir <air2nvvm> <dir>  (nube) repite cada traducción con air2nvvm y lista PASS o el motivo
set -u
here=$(cd "$(dirname "$0")/.." && pwd)
case "${1:-}" in
recoger)
  out=${2:-$HOME/xnu-nvg-work/refused-$(date +%Y%m%d-%H%M%S).tgz}
  shift; [ $# -gt 0 ] && shift
  t=$(mktemp -d)
  n=0
  for d in "$HOME/Library/Caches/com.theformidable.nvgmetal/refused" \
           "$HOME"/Library/Containers/*/Data/Library/Caches/com.theformidable.nvgmetal/refused \
           /private/var/folders/*/*/C/com.theformidable.nvgmetal/refused ${NVG_REFUSED_DIR:+"$NVG_REFUSED_DIR"} "$@"; do
    [ -d "$d" ] || continue
    for j in "$d"/*.job; do
      [ -f "$j" ] || continue
      k=$(basename "$j" .job)
      [ -f "$d/$k.air" ] || continue
      cp "$j" "$d/$k.air" "$t/" 2>/dev/null && n=$((n + 1))
      printf '%s\t%s\n' "$k" "$d" >> "$t/origen.tsv"
    done
  done
  tar -czf "$out" -C "$t" . && rm -rf "$t"
  echo "recoger: $n etapas rechazadas en $out"
  ;;
repetir)
  a2n=$2; dir=$3
  tpl=$here/research/nvvm_graphics/air2nvvm/templates; dpt=$here/research/nvvm_graphics/interpose/dp-templates
  w=$(mktemp -d); pass=0; fail=0
  printf 'clave\tetapa\tresultado\tmotivo en la app\tmotivo ahora\n' > "$dir/repetir.tsv"
  for j in "$dir"/*.job; do
    [ -f "$j" ] || continue
    k=$(basename "$j" .job)
    args=()
    while IFS= read -r l; do
      case "$l" in
        "arg @templates") args+=("$tpl") ;;
        "arg @dp-templates") args+=("$dpt") ;;
        arg\ *) args+=("${l#arg }") ;;
      esac
    done < "$j"
    st=$(sed -n 's/^stage //p' "$j"); was=$(sed -n 's/^error //p' "$j")
    out=(-o "$w/x.bc"); case "$st" in info*|reflection) ;; *) out+=(--glvc "$w/x.glvc") ;; esac   # info: the reflection alone
    if msg=$("$a2n" "$dir/$k.air" "${args[@]}" "${out[@]}" 2>&1 >/dev/null); then
      r=PASS; pass=$((pass + 1)); msg=""
    else
      r=FAIL; fail=$((fail + 1)); msg=$(printf '%s' "$msg" | tr '\n\t' '  ' | cut -c1-300)
    fi
    printf '%s\t%s\t%s\t%s\t%s\n' "$k" "$st" "$r" "$was" "$msg" >> "$dir/repetir.tsv"
  done
  rm -rf "$w"
  echo "repetir: $pass PASS, $fail FAIL (detalle en $dir/repetir.tsv)"
  [ "$fail" = 0 ]
  ;;
*) sed -n "2,8p" "$0"; exit 2 ;;
esac
