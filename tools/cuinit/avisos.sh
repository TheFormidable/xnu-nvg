# SPDX-License-Identifier: GPL-3.0-only
# tools/cuinit/avisos.sh: the Xid and assert lines that a run added to the kernel's log, and which of them are of a kind
# that was already there. Sourced by tools/cuinit/cuinit.sh and tools/tanda/70-cuda.sh (bash 3.2, the Mac's awk).
#
# On macOS 26 the desktop alone makes NVIDIA's RM write asserts all the time ("vaHi <= pMemBlock->end @
# gpu_vaspace.c:1801": 455 in 130 minutes on 28-dic-2026, no Xid), so a count that goes up during a run says nothing
# about the run. An assert whose text was in the log before the run is told apart, and always said; a new text, or any
# Xid, is the run's. macOS cuts a long line short: 42 characters of an assert are enough to know which one it is.

# avisos BEFORE AFTER [ERE]: compares two readings of the log, leaving out the lines that match ERE, and sets
#   AV_ANTES   Xid and assert lines in BEFORE        AV_NUEVO   what the new ones are: "2 TEXT; 1 TEXT"
#   AV_MAS     those that AFTER has besides           AV_SABIDO  the kinds, already in BEFORE, of the others
#   AV_NUEVOS  of these, an Xid or an assert of a new kind
avisos() {
  local antes=$1 tras=$2 r
  [ -r "$antes" ] || antes=/dev/null
  [ -r "$tras" ] || tras=/dev/null
  r=$(LC_ALL=C awk -v fuera="${3:-}" '
    function tipo(l) { sub(/^[^]]*\] */, "", l); sub(/.*NVRM: /, "", l); return substr(l, 1, 160) }   # without its date and process
    function sabido(t,   i) {   # the kind of BEFORE that it is, by its longest text; "" if it is none
      if (tolower(t) ~ /xid/) return ""
      if (t in visto) return t
      for (i = 1; i <= n; i++) {
        if (length(t) >= 42 && index(orden[i], t) == 1) return orden[i]
        if (length(orden[i]) >= 42 && index(t, orden[i]) == 1) return t
      }
      return ""
    }
    tolower($0) !~ /xid|assert/ || /log run noninteractively/ { next }   # `log` writes its own command line, with these words
    fuera != "" && $0 ~ fuera { next }
    p == 1 { antes++; linea[$0]++; t = tipo($0); if (!(t in visto)) { visto[t] = 1; orden[++n] = t } next }
    linea[$0] > 0 { linea[$0]--; next }
    { mas++; t = tipo($0); k = sabido(t); if (k != "") { if (!s[k]++) sab = sab (sab == "" ? "" : "; ") k } else { nuevos++; if (!c[t]++) quien[++m] = t } }
    END { print antes + 0, mas + 0, nuevos + 0
      for (i = 1; i <= m && i <= 2; i++) nue = nue (i > 1 ? "; " : "") c[quien[i]] " " quien[i]
      print nue (m > 2 ? "; ..." : ""); print sab }' p=1 "$antes" p=2 "$tras")
  { read -r AV_ANTES AV_MAS AV_NUEVOS; IFS= read -r AV_NUEVO; IFS= read -r AV_SABIDO; } <<< "$r"
}
