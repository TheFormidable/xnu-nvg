#!/bin/bash
# recoger.sh [DESDE] [HASTA] [CARPETA]
#
# Recoge lo que deja macOS cuando una app se cierra sola, antes de que el sistema lo borre: los informes de fallo,
# un tramo del registro del sistema, los procesos y lo que escribían nuestros trabajos en ese rato.
#
# SOLO LEE. No usa sudo, no abre la tarjeta, no mata ni cambia nada. Escribe únicamente en CARPETA (por defecto
# ~/xnu-nvg-work/reinicio24-cierres): los informes copiados, el registro en bruto y resumen.txt. Al acabar enseña el
# resumen y lo copia al portapapeles. Lo copiado en bruto lleva datos de ese Mac: no se sube a ningún sitio.
#
# Probado solo en Linux, con imitaciones de las órdenes de macOS (log, stat, date, ioreg, vm_stat, pbcopy): en un Mac
# todavía no se ha ejecutado.
#
#   DESDE, HASTA  tramo del registro, hora local 'AAAA-MM-DD HH:MM:SS' (por defecto, el del 23-dic-2026: 21:35 a 21:45)
#   CARPETA       dónde dejarlo
set -u
DESDE="${1:-2026-12-23 21:35:00}"
HASTA="${2:-2026-12-23 21:45:00}"
D="${3:-$HOME/xnu-nvg-work/reinicio24-cierres}"
for t in "$DESDE" "$HASTA"; do
  case "$t" in ????-??-??\ ??:??:??) ;; *) echo "recoger.sh: '$t' no es 'AAAA-MM-DD HH:MM:SS'" >&2; exit 2;; esac
done
menos() { date -j -v-"$1"M -f '%Y-%m-%d %H:%M:%S' "$2" '+%Y-%m-%d %H:%M:%S' 2>/dev/null || printf '%s\n' "$2"; }
INF=$(menos 15 "$DESDE")      # los informes, desde un cuarto de hora antes
ANCHO=$(menos 35 "$DESDE")    # el registro del driver, desde bastante antes: lo que venía pasando
mkdir -p "$D/informes" || { echo "recoger.sh: no puedo crear $D" >&2; exit 1; }
cd "$D" || exit 1
G="$D/resumen.txt"; : > "$G"
di() { printf '%s\n' "$*" >> "$G"; }
corta() { cut -c1-"${1:-280}"; }
tope() { perl -e 'alarm shift; exec @ARGV' "$@"; }   # segundos y la orden: no deja nada corriendo si se pasa
echo "Recogiendo en $D. Solo lee; tarda uno o dos minutos..."

# ---- 0. cómo está el equipo ahora
BOOT=$(sysctl -n kern.boottime 2>/dev/null | sed -n 's/^{ sec = \([0-9]*\),.*/\1/p')
ARR="sin dato"; [ -n "$BOOT" ] && ARR=$(date -r "$BOOT" '+%m-%d %H:%M:%S' 2>/dev/null)
di "== recoger.sh, $(date '+%Y-%m-%d %H:%M:%S %z') | arrancado el $ARR | carga $(uptime | sed 's/.*load averages*: //')"
di "disco: $(df -h / 2>/dev/null | awk 'NR==2{print $4" libres de "$2" en /"}'); $(df -h "$HOME" 2>/dev/null | awk 'NR==2{print $4" libres de "$2" en la carpeta personal"}')"
MEM=$(vm_stat 2>/dev/null | awk '/page size of/{p=$8} /^Pages free/{gsub(/\./,"",$3); f=$3} /^Pages inactive/{gsub(/\./,"",$3); i=$3} /^Pages speculative/{gsub(/\./,"",$3); s=$3} END{if (p) printf "%.1f GiB libres o recuperables", (f+i+s)*p/1073741824; else printf "sin dato"}')
di "memoria: $MEM | intercambio: $(sysctl -n vm.swapusage 2>/dev/null | tr -s ' ')"
V=$(ioreg -r -c NVGAccelerator -d 1 -w0 2>/dev/null | sed -n 's/.*"vramFreeBytes"=\([0-9]*\).*/\1/p' | head -1)
if [ -n "$V" ]; then di "tarjeta: $((V / 1048576)) MiB libres"; else di "tarjeta: sin dato"; fi

# ---- 1. informes de fallo
di ""; di "== 1. Informes de fallo desde $INF"
for dir in "$HOME/Library/Logs/DiagnosticReports" /Library/Logs/DiagnosticReports; do
  [ -d "$dir" ] || continue
  find "$dir" -maxdepth 2 -type f -newermt "$INF" 2>/dev/null | while IFS= read -r f; do
    case "$f" in *.ips|*.crash|*.diag|*.spin|*.hang|*.panic) ;; *) continue;; esac
    cp -p "$f" "$D/informes/" 2>/dev/null || printf '   (no se pudo copiar %s)\n' "${f##*/}" >> "$G"
  done
done
NINF=0
for f in "$D"/informes/*; do
  [ -f "$f" ] || continue
  NINF=$((NINF + 1))
  [ "$NINF" -le 40 ] && di "   $(stat -f '%Sm' -t '%m-%d %H:%M:%S' "$f" 2>/dev/null) $(stat -f '%z' "$f" 2>/dev/null) B  ${f##*/}"
done
di "   total: $NINF"
rm -f "$D/momento.txt"
if python3 -c 1 2>/dev/null; then
  python3 -B - "$D/informes" "$D/momento.txt" >> "$G" 2>&1 <<'PY'
import sys, os, json, glob, re
d, fmom = sys.argv[1], sys.argv[2]
def corto(s, n=170):
    s = ' '.join(str(s).split())
    return s if len(s) <= n else s[:n] + '…'
IMPORTA = re.compile(r'brave|terminal|windowserver|loginwindow|claude|jetsam|dock|finder|kernel|panic|systemuiserver', re.I)
NUESTRO = re.compile(r'nvg|nvidia|libnv|vfd', re.I)
fs = sorted((f for f in glob.glob(os.path.join(d, '*')) if os.path.isfile(f)), key=os.path.getmtime)
prim = [f for f in fs if IMPORTA.search(os.path.basename(f))]
otros = [os.path.basename(f) for f in fs if f not in prim]
if len(prim) > 14:
    print(f"   (hay {len(prim)} informes de interés; se leen los 14 últimos)")
    prim = prim[-14:]
momentos = []
def img(b, i):
    try:
        u = b['usedImages'][i]
        return u.get('name') or os.path.basename(u.get('path', '')) or '?'
    except Exception:
        return '?'
def marco(b, fr):
    s = fr.get('symbol')
    if s:
        return f"{img(b, fr.get('imageIndex', -1))}  {corto(s, 90)} + {fr.get('symbolLocation', 0)}"
    return f"{img(b, fr.get('imageIndex', -1))}  + 0x{int(fr.get('imageOffset', 0)):x}"
def texto(n, t):
    claves = ('Process:', 'Path:', 'Date/Time:', 'Exception Type:', 'Exception Codes:', 'Termination Reason:',
              'Terminating Process:', 'Crashed Thread:', 'Event:', 'Action taken:', 'Command:', 'Duration:', 'Reason:', 'Steps:')
    k = 0
    for l in t.splitlines():
        if l.startswith(claves):
            print("   " + corto(l)); k += 1
            if k >= 14: break
    if k == 0:
        for l in t.splitlines()[:6]: print("   " + corto(l))
def jetsam(b):
    ms = b.get('memoryStatus') or {}
    print("   mayor proceso:", b.get('largestProcess'), "| memoria:", corto({k: ms.get(k) for k in ('pageSize', 'compressorSize', 'memoryPages') if k in ms}, 200))
    ps = b.get('processes') or []
    pg = int(ms.get('pageSize') or 4096)
    for p in [p for p in ps if p.get('reason')][:12]:
        print(f"   MATADO {p.get('name')} [{p.get('pid')}] motivo {p.get('reason')}, {int(p.get('rpages') or 0) * pg // 1048576} MiB")
    for p in sorted(ps, key=lambda p: -(p.get('rpages') or 0))[:6]:
        print(f"   grande: {p.get('name')} [{p.get('pid')}] {int(p.get('rpages') or 0) * pg // 1048576} MiB")
def fallo(n, b):
    ex, te = b.get('exception') or {}, b.get('termination') or {}
    print(f"   {b.get('procName')} [pid {b.get('pid')}] | cayó {b.get('captureTime')} | lanzado {b.get('procLaunch')} | padre {b.get('parentProc')} [{b.get('parentPid')}] | responsable {b.get('responsibleProc')}")
    print(f"   excepción: {ex.get('type')} ({ex.get('signal')}) {corto(ex.get('subtype', ''), 110)} | códigos {corto(ex.get('codes', ''), 70)}")
    print(f"   terminación: {te.get('namespace')} código {te.get('code')} «{corto(te.get('indicator', ''), 90)}» por {te.get('byProc')} [{te.get('byPid')}]" + (f" | motivos {corto(te.get('reasons'), 160)}" if te.get('reasons') else ''))
    for k in ('asi', 'vmRegionInfo', 'ktriageinfo', 'lastExceptionBacktrace'):
        if b.get(k) and k != 'lastExceptionBacktrace': print(f"   {k}: {corto(b[k], 230)}")
    ths = b.get('threads') or []
    ft = b.get('faultingThread')
    if isinstance(ft, int) and 0 <= ft < len(ths):
        th = ths[ft]
        print(f"   hilo que cae: {ft} ({th.get('queue') or th.get('name') or 'sin nombre'})")
        for i, fr in enumerate((th.get('frames') or [])[:16]):
            print(f"      {i:2d} {marco(b, fr)}")
    leb = b.get('lastExceptionBacktrace')
    if leb:
        print("   pila de la última excepción:")
        for i, fr in enumerate(leb[:10]): print(f"      {i:2d} {marco(b, fr)}")
    ui = b.get('usedImages') or []
    nu = [u for u in ui if NUESTRO.search(u.get('name') or '') or NUESTRO.search(u.get('path') or '')]
    if nu:
        print("   imágenes nuestras o de NVIDIA cargadas: " + corto(', '.join(sorted({(u.get('name') or os.path.basename(u.get('path', ''))) for u in nu})), 260))
    con = []
    for i, th in enumerate(ths):
        c = sum(1 for fr in (th.get('frames') or []) if NUESTRO.search(img(b, fr.get('imageIndex', -1))))
        if c: con.append(f"{i} ({c})")
    print("   hilos con marcos nuestros: " + (', '.join(con[:14]) if con else 'ninguno'))
    if re.search(r'brave|terminal', n, re.I) and b.get('captureTime'):
        momentos.append(str(b['captureTime']))
for f in prim:
    n = os.path.basename(f)
    print(f"--- {n}")
    try:
        t = open(f, errors='replace').read()
    except Exception as e:
        print("   no se pudo leer:", e); continue
    if not n.endswith('.ips'):
        texto(n, t); continue
    cab, _, cuerpo = t.partition('\n')
    try: h = json.loads(cab)
    except Exception: h = {}
    try: b = json.loads(cuerpo)
    except Exception:
        try: b = json.loads(t); h = b
        except Exception:
            print("   no es JSON; primeras líneas:"); texto(n, t); continue
    print(f"   tipo {h.get('bug_type')} | {h.get('name') or h.get('app_name')} {h.get('app_version', '')} | {h.get('timestamp')}")
    try:
        if 'processes' in b and ('memoryStatus' in b or 'largestProcess' in b): jetsam(b)
        elif 'exception' in b or 'termination' in b or 'threads' in b: fallo(n, b)
        else: print("   claves:", corto(', '.join(list(b.keys())[:30]), 260))
    except Exception as e:
        print("   no se pudo interpretar:", repr(e))
if otros:
    print(f"--- otros {len(otros)} informes, sin leer: " + corto(', '.join(otros[:20]), 600))
if momentos:
    m = re.search(r'(\d\d:\d\d:\d\d)', sorted(momentos)[0])
    if m: open(fmom, 'w').write(m.group(1) + '\n')
PY
else
  di "   (sin python3: los informes quedan copiados en informes/, sin leer)"
fi

# ---- 2. registro del sistema
L="$D/log-tramo.txt"; LA="$D/log-driver-ancho.txt"
P1='process != "log" AND (process == "kernel" OR process == "WindowServer" OR process == "launchd" OR process == "runningboardd" OR process == "loginwindow" OR process == "ReportCrash" OR process == "osanalyticshelper" OR process BEGINSWITH "Brave" OR process == "Terminal" OR eventMessage CONTAINS "HEAP32" OR eventMessage CONTAINS[c] "nvg" OR eventMessage CONTAINS[c] "jetsam" OR eventMessage CONTAINS[c] "memorystatus" OR eventMessage CONTAINS "Xid" OR eventMessage CONTAINS "Brave" OR eventMessage CONTAINS "Terminal")'
P2='process != "log" AND (eventMessage CONTAINS "HEAP32" OR eventMessage CONTAINS "Xid" OR eventMessage CONTAINS "REFUSED" OR eventMessage CONTAINS "GspRm" OR eventMessage CONTAINS[c] "jetsam" OR eventMessage CONTAINS[c] "memorystatus" OR eventMessage CONTAINS "NVGA" OR eventMessage CONTAINS "NVGMetal")'
tope 300 /usr/bin/log show --start "$DESDE" --end "$HASTA" --style compact --info --predicate "$P1" > "$L" 2> "$D/log-tramo.err"
tope 300 /usr/bin/log show --start "$ANCHO" --end "$HASTA" --style compact --info --predicate "$P2" > "$LA" 2> "$D/log-driver-ancho.err"
busca() {   # etiqueta, archivo, patrón de grep -E, cuántas enseñar
  local n
  n=$(grep -c -E -e "$3" "$2" 2>/dev/null); n=${n:-0}
  di "-- $1: $n líneas"
  [ "$n" -gt 0 ] || return 0
  grep -E -e "$3" "$2" | head -"${4:-6}" | corta 300 >> "$G"
  if [ "$n" -gt "${4:-6}" ]; then di "   [...]"; grep -E -e "$3" "$2" | tail -2 | corta 300 >> "$G"; fi
  return 0
}
XID='(^|[^A-Za-z])Xid([^A-Za-z]|$)|GspRm[A-Za-z]* *(fail|error)'
di ""; di "== 2. Registro del sistema, $DESDE a $HASTA: $(wc -l < "$L" | tr -d ' ') líneas$([ -s "$D/log-tramo.err" ] && printf ' | aviso de log: %s' "$(head -c 200 "$D/log-tramo.err" | tr '\n' ' ')")"
di "-- líneas por minuto (kernel | WindowServer | todas):"
awk '$1 ~ /^20/ {m=substr($2,1,5); t[m]++; if ($0 ~ / kernel\[/) k[m]++; if ($0 ~ / WindowServer\[/) w[m]++} END{for (m in t) printf "   %s  %6d | %6d | %6d\n", m, k[m]+0, w[m]+0, t[m]}' "$L" | sort | head -16 >> "$G"
busca "Xid o fallo del gestor de NVIDIA" "$L" "$XID" 8
busca "HEAP32 y rechazos del driver" "$L" 'HEAP32|_REFUSED|swap-refused' 8
busca "falta de memoria (jetsam, memorystatus)" "$L" '[Jj]etsam|memorystatus' 8
busca "launchd sobre Brave y Terminal" "$L" 'launchd\[.*(Brave|brave|Terminal)' 16
busca "quién mandó señales o cerró" "$L" 'sent by|SIGKILL|SIGTERM|SIGHUP|SIGSEGV|SIGABRT|SIGBUS|SIGILL|EXC_[A-Z]|[Tt]ermination [Rr]eason|exited due to|exited with' 16
busca "informes de fallo escritos" "$L" 'ReportCrash\[|osanalyticshelper\[|[Ss]aved crash report' 8
busca "WindowServer sobre Brave o Terminal" "$L" 'WindowServer\[.*(Brave|Terminal)' 8
busca "nuestro driver (NVGA, NVGMetal, NVGFB, XnuNvg)" "$L" 'NVGA|NVGMetal|NVGFB|XnuNvg|nvgmetal' 10
T=""; [ -s "$D/momento.txt" ] && T=$(head -1 "$D/momento.txt")
[ -n "$T" ] || T=$(grep -E 'launchd\[.*(Brave|brave|Terminal).*(exit|signal|SIG|[Kk]ill|crash)' "$L" | head -1 | awk '{print substr($2,1,8)}')
if [ -n "$T" ]; then
  di "-- alrededor del primer cierre ($T; de 4 s antes a 3 s después), sin el kernel:"
  awk -v t="$T" 'function s(x){split(x,a,":"); return a[1]*3600+a[2]*60+a[3]} $1 ~ /^20/ {d=s($2)-s(t); if (d>=-4 && d<=3) print}' "$L" > "$D/log-momento.txt"
  grep -v ' kernel\[' "$D/log-momento.txt" | grep -E 'launchd\[|ReportCrash\[|Brave|Terminal|WindowServer\[|runningboardd\[|loginwindow\[' | head -45 | corta 300 >> "$G"
  di "-- alrededor del primer cierre, el kernel ($(grep -c ' kernel\[' "$D/log-momento.txt") líneas):"
  grep ' kernel\[' "$D/log-momento.txt" | head -25 | corta 300 >> "$G"
else
  di "-- no hay informe ni salida de Brave o Terminal en el tramo: no se sabe el segundo del cierre"
fi
di ""; di "== 2b. El driver y la memoria desde $ANCHO: $(wc -l < "$LA" | tr -d ' ') líneas"
busca "Xid o fallo del gestor de NVIDIA" "$LA" "$XID" 8
busca "HEAP32 y rechazos" "$LA" 'HEAP32|REFUSED' 10
busca "falta de memoria" "$LA" '[Jj]etsam|memorystatus' 6

# ---- 3. procesos
di ""; di "== 3. Procesos ahora ($(date '+%H:%M:%S'))"
ps axww -o pid=,ppid=,lstart=,etime=,pcpu=,rss=,command= > "$D/ps-ahora.txt" 2>/dev/null
di "   total: $(wc -l < "$D/ps-ahora.txt" | tr -d ' ')"
di "-- desde cuándo corre cada pieza del escritorio:"
for n in WindowServer loginwindow Dock Finder SystemUIServer "Brave Browser" Terminal Claude; do
  p=$(pgrep -x "$n" 2>/dev/null | head -1)
  if [ -n "$p" ]; then di "   $n: pid $p, desde $(ps -o lstart= -p "$p" 2>/dev/null | tr -s ' ')"; else di "   $n: no está"; fi
done
di "-- nuestros (carpeta xnu-nvg-work, motores, compilaciones, screen, Remote Control):"
grep -E -i 'xnu-nvg|basalt|strata|llama|cmake|[ /]make( |$)|clang|ptxas|screen|xnvg|sonda|tanda|caffeinate|remote-control' "$D/ps-ahora.txt" | grep -v -E 'recoger\.sh|grep ' |
  awk '{printf "   %s (padre %s) desde %s %s %s, %s%% cpu, %d MiB: ", $1, $2, $4, $5, $6, $9, $10/1024; for (i = 11; i <= NF && i <= 26; i++) printf "%s ", $i; print ""}' | corta 250 | head -45 >> "$G"
di "-- los que más procesador gastan:"
sort -k9 -rn "$D/ps-ahora.txt" | head -6 | awk '{printf "   %s%% cpu, %d MiB: ", $9, $10/1024; for (i = 11; i <= NF && i <= 16; i++) printf "%s ", $i; print ""}' | corta 200 >> "$G"
di "-- screen: $(screen -ls 2>/dev/null | grep -c -E '^[[:space:]]+[0-9]+\.') sesiones | turno de la tarjeta: $(cat "$HOME/xnu-nvg-work/.gpu-lock/owner" 2>/dev/null | head -1 | corta 120 || true)$([ -d "$HOME/xnu-nvg-work/.gpu-lock" ] || echo libre)"

# ---- 4. qué escribían nuestros trabajos en el tramo
di ""; di "== 4. Archivos escritos en ~/xnu-nvg-work entre $DESDE y $HASTA"
W="$HOME/xnu-nvg-work"
if [ -d "$W" ]; then
  find "$W" -maxdepth 5 -type f -newermt "$DESDE" ! -newermt "$HASTA" 2>/dev/null | grep -v "^$D/" > "$D/escritos.txt"
  di "   total: $(wc -l < "$D/escritos.txt" | tr -d ' ') (hasta 5 carpetas de hondo). Por carpeta:"
  sed "s#^$W/##" "$D/escritos.txt" | awk -F/ '{k = $1; if (NF > 2) k = k "/" $2; c[k]++} END{for (k in c) printf "   %5d  %s\n", c[k], k}' | sort -rn | head -20 >> "$G"
  di "-- los que no son piezas de compilación, por hora:"
  grep -v -E '\.(o|d|a|dylib|obj|ptx|fatbin|tmp|pch|gch|make|cmake|bin|marks|internal|includecache)$|/CMakeFiles/|/\.git/|ninja' "$D/escritos.txt" | while IFS= read -r f; do
    printf '   %s  %s\n' "$(stat -f '%Sm' -t '%H:%M:%S' "$f" 2>/dev/null)" "${f#$W/}"
  done | sort | head -60 | corta 200 >> "$G"
else
  di "   no existe $W"
fi

di ""; di "== fin $(date '+%H:%M:%S'). En bruto, sin subir a ningún sitio: $D (informes/, log-tramo.txt, log-driver-ancho.txt, ps-ahora.txt, escritos.txt)"
cat "$G"
if pbcopy < "$G" 2>/dev/null; then echo; echo ">>> El resumen ($(wc -l < "$G" | tr -d ' ') líneas) ya está en el portapapeles: pégalo en el chat."; fi
