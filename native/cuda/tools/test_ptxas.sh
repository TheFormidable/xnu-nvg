#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-only
# Host test of bin/ptxas (nvg_ptxas.c) with a stand-in for NVIDIA's PTX compiler that writes down the options it is given:
# the command lines of clang and nvcc reach it whole, and what it reports reaches the person who compiles.
set -uo pipefail
H=$(cd "$(dirname "$0")" && pwd); T=$(mktemp -d); trap 'rm -rf "$T"' EXIT; fails=0; n=0
t() { n=$((n + 1)); if "${@:2}"; then :; else fails=$((fails + 1)); echo "FAIL $1"; sed 's/^/    /' "$T/options" "$T/err" 2>/dev/null | head -6; fi; }
C=(${CC:-cc}); [ "$(uname -s)" = Darwin ] && C=(xcrun --sdk macosx clang -arch x86_64)
cat > "$T/compiler.c" <<'C'
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static char src[256];
int nvPTXCompilerCreate(void **h, size_t n, const char *s) { *h = src; snprintf(src, sizeof src, "%.*s", (int)n, s); return 0; }
int nvPTXCompilerDestroy(void **h) { *h = NULL; return 0; }
int nvPTXCompilerCompile(void *h, int n, const char *const *o) { (void)h; FILE *f = fopen(getenv("OPTIONS"), "w"); for (int i = 0; i < n; i++) fprintf(f, "%s\n", o[i]); fclose(f); return strstr(src, "wrong") ? 5 : 0; }
int nvPTXCompilerGetCompiledProgramSize(void *h, size_t *n) { (void)h; *n = 4; return 0; }
int nvPTXCompilerGetCompiledProgram(void *h, void *o) { (void)h; memcpy(o, "CUBE", 4); return 0; }
static const char *text(int error) { return error ? (strstr(src, "wrong") ? "ptxas error   : Unknown symbol" : "") : strstr(src, "report") ? "ptxas info    : Used 8 registers" : ""; }
int nvPTXCompilerGetErrorLogSize(void *h, size_t *n) { (void)h; *n = strlen(text(1)); return 0; }
int nvPTXCompilerGetErrorLog(void *h, char *o) { (void)h; strcpy(o, text(1)); return 0; }
int nvPTXCompilerGetInfoLogSize(void *h, size_t *n) { (void)h; *n = strlen(text(0)); return 0; }
int nvPTXCompilerGetInfoLog(void *h, char *o) { (void)h; strcpy(o, text(0)); return 0; }
int nvPTXCompilerGetVersion(unsigned *a, unsigned *b) { *a = 13; *b = 5; return 0; }
C
"${C[@]}" -std=c11 -O2 -Wall -Wextra -Werror "$H/nvg_ptxas.c" "$T/compiler.c" -o "$T/ptxas" || exit 1
export OPTIONS=$T/options; echo ".version 8.5" > "$T/k.ptx"; echo "// report" > "$T/r.ptx"; echo "// wrong" > "$T/w.ptx"
px() { rm -f "$OPTIONS" "$T/k.o"; "$T/ptxas" "$@" > "$T/out" 2> "$T/err"; rc=$?; got=$(cat "$OPTIONS" 2>/dev/null | tr '\n' ' '); }
px -m64 -O3 --gpu-name sm_120 --output-file "$T/k.o" "$T/k.ptx"
t "as clang calls it" eval '[ $rc = 0 ] && [ "$got" = "-O3 --gpu-name=sm_120 " ] && [ "$(cat "$T/k.o")" = CUBE ]'
t "with nothing to report it says nothing" eval '[ ! -s "$T/out" ] && [ ! -s "$T/err" ]'
px -m64 -O3 --gpu-name sm_120 --output-file "$T/k.o" "$T/k.ptx" --maxrregcount 32 --fmad false
t "an option whose value comes apart, after the file (clang's -Xcuda-ptxas)" eval '[ $rc = 0 ] && [ "$got" = "-O3 --gpu-name=sm_120 --maxrregcount=32 --fmad=false " ]'
px -arch sm_90 -maxrregcount 32 -e kernel -O 2 -o "$T/k.o" "$T/k.ptx"
t "before it, and by the short names" eval '[ $rc = 0 ] && [ "$got" = "--gpu-name=sm_90 -maxrregcount=32 -e=kernel -O=2 " ]'
px -m64 -O3 --gpu-name sm_120 -o "$T/k.o" "$T/k.ptx" -O2; t "the level asked last is the one, without a word" eval '[ "$got" = "--gpu-name=sm_120 -O2 " ]'
px -O3 --gpu-name sm_120 -o "$T/k.o" "$T/k.ptx" --opt-level 1; t "by its long name too" eval '[ "$got" = "--gpu-name=sm_120 --opt-level=1 " ]'
px --machine 64 --gpu-name=sm_90 -c -o "$T/k.o" "$T/k.ptx"
t "the size of a pointer is the only one there is" eval '[ $rc = 0 ] && [ "$got" = "--gpu-name=sm_90 -c " ]'
px --gpu-name=sm_90 -v -o "$T/k.o" "$T/r.ptx"
t "what it reports is shown (nvcc -res-usage, ptxas -v)" eval '[ $rc = 0 ] && [ "$(cat "$T/err")" = "ptxas info    : Used 8 registers" ] && [ ! -s "$T/out" ]'
px --gpu-name=sm_90 -o "$T/k.o" "$T/w.ptx"
t "an error is shown, with the file, and there is no result" eval '[ $rc != 0 ] && grep -q "Unknown symbol" "$T/err" && grep -q w.ptx "$T/err" && [ ! -e "$T/k.o" ]'
px --version; t "its version" eval '[ $rc = 0 ] && grep -q "API 13.5" "$T/out"'
px --gpu-name=sm_90; t "no file" eval '[ $rc != 0 ] && grep -q "no input" "$T/err"'
[ $fails = 0 ] && { echo "PTXAS PASS $n checks"; exit 0; }
echo "PTXAS FAIL $fails of $n"; exit 1
