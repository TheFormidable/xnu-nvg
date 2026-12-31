#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-only
# Host test of how tools/cuinit/cuinit.sh reads the kernel's log around a run: the script itself, in a made-up checkout
# with stand-ins for `log`, the probe's launcher and what the Mac's ioreg and sysctl say. No GPU, nothing loaded.
#   - the whole boot is read once, before the run; after it only what was written since, added to the first read without
#     repeating a line nor losing one that reached the log late (a second whole read cost 37 s at 33 minutes of uptime);
#   - if that short read fails, the whole boot is read again, and a failed read never passes for "nothing new";
#   - an assert of a kind that was already in the log before the run is said, not taken for the run's (on macOS 26 the
#     desktop makes the RM write them all the time); a new kind, or any Xid, trips the guard;
#   - CUDA needs nobody's yes, nor to be the first of the boot.
set -u
X=$(cd "$(dirname "$0")" && pwd); T=$(mktemp -d); trap 'rm -rf "$T"' EXIT
die() { echo "CUINIT FAIL: $*"; exit 1; }
C=$T/x/tools/cuinit; mkdir -p "$C" "$T/bin"
cp "$X/cuinit.sh" "$X/avisos.sh" "$C/" || die "cuinit.sh or avisos.sh missing"
printf 'pass\n' > "$C/fence_latency.py"
# hace SECONDS: the log's own date for that long ago
hace() { local s=$(( $(date +%s) - $1 )); date -r "$s" '+%Y-%m-%d %H:%M:%S' 2>/dev/null || date -d "@$s" '+%Y-%m-%d %H:%M:%S'; }
cat > "$T/bin/log" <<'E'
#!/bin/bash
echo "$*" >> "$TC/llamadas"
d=; [ "$2" = --start ] && { d=$3; [ ! -f "$TC/rota" ] || { echo "log: Must specify a valid start date"; exit 64; }; }
echo 'Filtering the log data using "eventMessage CONTAINS "NVRM:""'
echo 'Timestamp               Ty Process[PID:TID]'
awk -v d="$d" 'd == "" || substr($0, 1, 19) >= d' "$TC/registro"
E
printf '#!/bin/bash\ncase "$*" in *XnuNvgRM*) echo "    | \\"xnvg-state\\" = \\"ready\\"" ;; esac\n' > "$T/bin/ioreg"
printf '#!/bin/bash\necho "{ sec = 1798489623, usec = 221422 } Mon Dec 28 15:27:03 2026"\n' > "$T/bin/sysctl"
printf '#!/bin/bash\necho 0123456789abcdef0123456789abcdef01234567\n' > "$T/bin/git"
printf '#!/bin/bash\nexit 0\n' > "$T/bin/sleep"
printf '#!/bin/bash\nmkdir -p "$(dirname "$0")/runs/$1"; echo probe > "$(dirname "$0")/runs/$1/probe.log"; cat "$TC/gana" >> "$TC/registro" 2>/dev/null; echo rc=0; exit "$(cat "$TC/rc" 2>/dev/null || echo 0)"\n' > "$C/rt-probe-run.sh"
chmod +x "$T"/bin/*
VA='nvAssertFailedNoLog: Assertion failed: vaHi <= pMemBlock->end @ gpu_vaspace.c:1801'
k() { echo "$(hace "$1").$2 Df kernel[0:1a2b] (NVGRM) NVRM: $3"; }   # k SECONDS-AGO MS TEXT: one line of the kernel's log
# caso: a log with an old line, one of this very moment (both reads see it) and the asserts given; gana: what the run adds
N=0
caso() { rm -f "$T/rota" "$T/rc" "$T/gana"; : > "$T/llamadas"; { k 5000 100 'XnuNvgRM: xnvg-state ready'; for a in "$@"; do k 4000 200 "$a"; done; k 0 300 'NVRM: channel up'; } > "$T/registro"; }
run() { N=$((N + 1)); ( PATH="$T/bin:$PATH" TC="$T" "${BASH:-bash}" "$C/cuinit.sh" "t$N" "${1:-4}" ) > "$T/out" 2>&1; rc=$?; D=$C/runs/t$N; }
llamada() { sed -n "${1}p" "$T/llamadas" | cut -d' ' -f2-3; }
tiene() { grep -qF -- "$1" "$T/out" || { tail -5 "$T/out"; die "$2"; }; }
notiene() { ! grep -qF -- "$1" "$T/out" || die "$2: $(grep -F -- "$1" "$T/out" | head -2)"; }
veces() { [ "$(grep -cF -- "$2" "$1")" = "$3" ] || die "$4: $(grep -cF -- "$2" "$1") times"; }

caso; run
[ $rc = 0 ] || die "a run that adds nothing ends with $rc: $(tail -3 "$T/out")"
[ "$(wc -l < "$T/llamadas" | tr -d ' ')" = 2 ] || die "the log is read twice, not $(wc -l < "$T/llamadas")"
[ "$(llamada 1)" = '--last boot' ] || die "the first read is the whole boot: $(llamada 1)"
case "$(llamada 2)" in '--start '20*) ;; *) die "the second read starts at a time: $(llamada 2)" ;; esac
cmp -s "$D/kernel-before.log" "$D/kernel-after.log" || die "nothing new, and the two logs differ"
tiene 'kernel Xid/assert lines before 0 after 0' "the counts"

# CUDA goes straight in, and as many times as asked in one boot: it is part of the driver like the rest
for i in 1 2; do caso; run cm; [ $rc = 0 ] || die "CUDA, time $i in this boot, ends with $rc: $(tail -2 "$T/out")"; done
[ -s "$D/summary.txt" ] || die "the second CUDA run left no summary"

caso; k 0 400 'channel down' > "$T/gana"; k 30 500 'a line that reached the log late' >> "$T/gana"; run
[ $rc = 0 ] || die "two harmless lines end with $rc"
veces "$D/kernel-after.log" 'channel up' 1 "a line that both reads saw"
veces "$D/kernel-after.log" 'channel down' 1 "a new line"
veces "$D/kernel-after.log" 'reached the log late' 1 "a line dated before the first read that came after it"
veces "$D/kernel-after.log" 'xnvg-state ready' 1 "the lines of before stay"
[ "$(sed -n '/^--- new kernel lines/,$p' "$D/summary.txt" | grep -c '^>')" = 2 ] || die "the summary's new lines: $(sed -n '/^--- new kernel lines/,$p' "$D/summary.txt")"

caso; k 0 300 'NVRM: channel up' > "$T/gana"; cat "$T/gana" >> "$T/gana.2"; run; rm -f "$T/gana.2"
[ "$(grep -cF 'channel up' "$D/kernel-after.log")" = 2 ] || die "a line written again, equal to one of before, is one more: $(grep -cF 'channel up' "$D/kernel-after.log")"

caso; k 0 400 'Xid (PCI:0000:01:00): 31, pid=77, name=test_rt_probe' > "$T/gana"; run
[ $rc = 10 ] || die "an Xid ends with $rc, not 10"
tiene 'GUARD FAIL: kernel Xid/assert lines 0 -> 1: 1 Xid (PCI:0000:01:00): 31' "the guard names the Xid"
caso 'Xid (PCI:0000:01:00): 31, pid=77'; k 0 400 'Xid (PCI:0000:01:00): 31, pid=77' > "$T/gana"; run
[ $rc = 10 ] || die "an Xid like one of before ends with $rc, not 10"

caso "$VA" "$VA"; { k 0 400 "$VA"; k 0 401 "$VA"; k 0 402 "$(echo "$VA" | cut -c1-50)"; } > "$T/gana"; run
[ $rc = 0 ] || die "asserts of a kind the driver was already writing end with $rc"
notiene 'GUARD FAIL' "asserts of a known kind"
tiene 'NOTE: 3 assert lines more of a kind that was in the log before the run (2 then): nvAssertFailedNoLog: Assertion failed: vaHi' "they are said"
tiene 'kernel Xid/assert lines before 2 after 5' "and counted"
caso "$VA"; { k 0 400 "$VA"; k 0 401 'nvAssertFailedNoLog: Assertion failed: pKernelChannel != NULL @ kernel_channel.c:123'; } > "$T/gana"; run
[ $rc = 10 ] || die "an assert of a new kind ends with $rc, not 10"
tiene 'GUARD FAIL: kernel Xid/assert lines 1 -> 3: 1 nvAssertFailedNoLog: Assertion failed: pKernelChannel != NULL @ kernel_channel.c:123' "the guard names the new kind"
caso; k 0 400 "$VA" > "$T/gana"; run
[ $rc = 10 ] || die "the first assert of the boot ends with $rc, not 10"
caso "$VA"; k 0 400 'nvAssertFailedNoLog: Assertion fai' > "$T/gana"; run
[ $rc = 10 ] || die "an assert cut before it says which one it is ends with $rc, not 10"

caso; : > "$T/rota"; k 0 400 'Xid (PCI:0000:01:00): 13, pid=9' > "$T/gana"; run
[ "$(wc -l < "$T/llamadas" | tr -d ' ')" = 3 ] && [ "$(llamada 3)" = '--last boot' ] || die "a short read that fails is followed by a whole one: $(tr '\n' ';' < "$T/llamadas")"
[ $rc = 10 ] || die "the Xid of a run whose short read failed ends with $rc, not 10"
caso; : > "$T/rota"; run; [ $rc = 0 ] || die "a whole second read with nothing new ends with $rc"
caso; echo 5 > "$T/rc"; run; [ $rc = 5 ] || die "the probe's own status: $rc, not 5"
echo "CUINIT PASS"
