# shellcheck shell=bash
# SPDX-License-Identifier: GPL-3.0-only
# tools/tanda/lib-cc.sh (sourced): tanda_cc NAME OUT puts the program NAME at OUT: the built one of NVG_PRUEBA_BIN (the
# package: a user's Mac has no compiler), else compiled here. The one list of build commands is tools/prueba/compilar.sh.
NVG_LIBCC_DIR=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
tanda_cc() {
  if [ -n "${NVG_PRUEBA_BIN:-}" ]; then cp "$NVG_PRUEBA_BIN/$1" "$2"; return; fi
  bash "$NVG_LIBCC_DIR/../prueba/compilar.sh" --uno "$1" "$2"
}
# md5_iguales SW.md5 HW.md5: two framemd5 files, frame by frame: "PASS|FAIL n/m cuadros iguales (hw k)"
md5_iguales() {
  [ -s "$1" ] && [ -s "$2" ] || { echo "FAIL sin md5"; return; }
  awk -F, '/^#/ || !NF { next } { v = $NF; gsub(/ /, "", v) } FNR == NR { s[++n] = v; next } { h[++m] = v }
    END { bad = 0; for (i = 1; i <= n; i++) if (h[i] != s[i]) bad++
          printf "%s %d/%d cuadros iguales (hw %d)\n", (n > 0 && !bad && m == n) ? "PASS" : "FAIL", n - bad, n, m }' "$1" "$2"
}
