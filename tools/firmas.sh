#!/bin/bash
# firmas.sh guardar|poner DIR: codesign keeps the signature of a file that is not Mach-O (the bundle's manifests) in
# extended attributes, which the .pkg and the archive do not carry. guardar writes them into DIR/FIRMAS; poner puts them back.
die() { echo "FIRMAS FAIL $*" >&2; exit 1; }
d=${2:?usage: firmas.sh guardar|poner DIR}; cd "$d" || die "$d"
case "${1:-}" in
  guardar)
    find . -type f ! -name FIRMAS | sort | while IFS= read -r f; do
      for a in $(xattr "$f" | grep '^com\.apple\.cs\.'); do printf '%s\t%s\t%s\n' "$f" "$a" "$(xattr -px "$a" "$f" | tr -d ' \n')"; done
    done > FIRMAS
    [ -s FIRMAS ] || rm -f FIRMAS ;;
  poner)
    [ -f FIRMAS ] || exit 0
    while IFS=$'\t' read -r f a v; do xattr -wx "$a" "$v" "$f" || die "$f"; done < FIRMAS ;;
  *) die "usage: firmas.sh guardar|poner DIR" ;;
esac
