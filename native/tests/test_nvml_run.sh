#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-only
# Host test of native/nvml/run_test.sh, the step of native/build_inproc.sh that builds and runs the NVML module's test:
# with this machine's compiler, and with stand-ins for a compiler whose ASan does not work on the macOS it runs on.
#   - where ASan works, the test is built with it;
#   - where a program built with ASan dies before main (Xcode 26.2 on macOS 26.7.5), hangs or does not link, the test is
#     built without it, still runs, and it is said: `xnvg-cuda setup` stopped there, with nothing on the screen;
#   - a test that fails stops the build and says why.
set -u
N=$(cd "$(dirname "$0")/.." && pwd); T=$(mktemp -d); trap 'rm -rf "$T"' EXIT
die() { echo "NVML_RUN FAIL: $*"; sed 's/^/  | /' "$T/out" 2>/dev/null | tail -12; exit 1; }
CC=${CC:-cc}; mkdir -p "$T/bin" "$T/o" "$T/tmp"
# compiler NAME CASE CODE: CC, but the programs of the commands that match CASE get CODE, run before main; or CODE = no: they do not link
compiler() {
  printf '#include <signal.h>\n#include <stdio.h>\n#include <stdlib.h>\n#include <unistd.h>\n__attribute__((constructor)) static void before_main(void) { %s }\n' "$3" > "$T/$1.c"
  { echo '#!/bin/bash'; echo "case \" \$* \" in $2)"
    if [ "$3" = no ]; then echo 'echo "ld: library not found: libclang_rt.asan_osx_dynamic.dylib" >&2; exit 1 ;; esac'
    else echo "exec $CC \"\$@\" $T/$1.c ;; esac"; fi
    echo "exec $CC \"\$@\""; } > "$T/bin/$1"; chmod +x "$T/bin/$1"
}
compiler dies '*-fsanitize=address*' 'raise(SIGILL);'
compiler hangs '*-fsanitize=address*' 'for (;;) pause();'
compiler nolink '*-fsanitize=address*' no
compiler fails '*test_nvml.c*' 'fprintf(stderr, "Assertion failed: made up\n"); abort();'
# 1 s of patience instead of 20, only for the compiler that hangs: a sound ASan program can take longer to start on a busy CI Mac
mkdir "$T/short"; printf '#!/bin/bash\nshift 2; exec %s -e "alarm 1; exec @ARGV" "$@"\n' "$(command -v perl)" > "$T/short/perl"; chmod +x "$T/short/perl"
run() {   # COMPILER: builds and runs the test with it
  rm -f "$T/o/test_nvml"
  PATH="$([ "$1" != "$T/bin/hangs" ] || echo "$T/short:")$T/bin:$PATH" TMPDIR="$T/tmp" "${BASH:-bash}" "$N/nvml/run_test.sh" "$T/o" "$@" '-DNVG_NVML_DRIVER_VERSION="620.85.02"' > "$T/out" 2>&1; rc=$?
  [ -z "$(ls -A "$T/tmp")" ] || die "$1: left files in the temporary folder: $(ls -A "$T/tmp")"
}
asan() { nm "$T/o/test_nvml" 2>/dev/null | grep -q '__asan_init'; }

run "$CC"
[ $rc = 0 ] && [ "$(tail -1 "$T/out")" = 'NVML_TEST PASS' ] || die "with this machine's compiler (rc=$rc)"
echo 'int main(void) { return 0; }' > "$T/empty.c"
if $CC -fsanitize=address "$T/empty.c" -o "$T/empty" 2>/dev/null && ( "$T/empty"; exit $? ) 2>/dev/null; then asan && [ "$(wc -l < "$T/out")" -eq 1 ] || die "ASan works here and the test was built without it"; fi

for c in dies hangs nolink; do
  run "$c"
  [ $rc = 0 ] && [ "$(tail -1 "$T/out")" = 'NVML_TEST PASS' ] || die "$c: the test did not run (rc=$rc)"
  ! asan || die "$c: built with the ASan that does not work"
  grep -q '^NVML_TEST: built without ASan' "$T/out" || die "$c: it is not said that the test has no ASan"
  [ "$(wc -l < "$T/out")" -eq 2 ] || die "$c: more than the two lines"
done

run fails
[ $rc != 0 ] || die "a test that fails passes"
grep -q 'Assertion failed: made up' "$T/out" && grep -q '^NVML_TEST FAIL' "$T/out" || die "a test that fails does not say why"
! grep -q 'NVML_TEST PASS' "$T/out" || die "a test that fails says PASS"

export NVG_BUILD_ONLY=1; run fails
[ $rc = 0 ] && [ -x "$T/o/test_nvml" ] && grep -q '^NVML_TEST SKIPPED' "$T/out" || die "NVG_BUILD_ONLY=1 builds and does not run (rc=$rc)"
echo "NVML_RUN PASS"
