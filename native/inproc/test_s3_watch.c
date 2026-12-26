/* SPDX-License-Identifier: GPL-3.0-only */
/* Host test of the watched compile (nvg_s3_compile.c) with a fake compiler: no NVIDIA libraries, no GPU. A GLVC whose
 * second byte is 1 never comes back from the fake GLVCompileNVVMIRToUCode: the caller gets NVG_S3_COMPILE_TIMEOUT and
 * the next compile still runs. */
#define _GNU_SOURCE
#include "nvg_s3_compile.h"
#include "nvg_s3_blob.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static int hang;
static int f_create(void *req) { (void)req; return 1; }
static int f_deser(void *a0, void *iface, void *a1) { (void)iface; (void)a1; hang = ((const uint8_t *)((void **)a0)[0])[1]; return 0; }
static int f_compile(void *req, void *creq, void *res)
{
    (void)req; (void)creq; (void)res;
    if (hang) for (;;) pause();
    return 1;                                            /* "failed": enough to see the call came back */
}
static void f_destroy(void *req) { (void)req; }
static void *lookup(const char *n)
{
    if (!strcmp(n, "GLVCreateGLVCompilerInstance")) return (void *)(uintptr_t)f_create;
    if (!strcmp(n, "GLVDeserializeGLVC")) return (void *)(uintptr_t)f_deser;
    if (!strcmp(n, "GLVCompileNVVMIRToUCode")) return (void *)(uintptr_t)f_compile;
    return (void *)(uintptr_t)f_destroy;
}
static int getif(uint64_t id, const uint64_t *version, void **iface) { (void)id; (void)version; *iface = &hang; return 0; }

int main(void)
{
    setenv("NVG_COMPILE_TIMEOUT", "1", 1);
    struct nvg_s3_compiler *c = nvg_s3_compiler_create((nvg_s3_lookup_fn)lookup, getif);
    if (!c) { puts("S3_WATCH FAIL create"); return 1; }
    uint8_t ok[28] = { 4, 0 }, stuck[28] = { 4, 1 }, *u;
    size_t n;
    const int a = nvg_s3_compile(c, ok, sizeof ok, &u, &n);
    const int b = nvg_s3_compile(c, stuck, sizeof stuck, &u, &n);
    const int d = nvg_s3_compile(c, ok, sizeof ok, &u, &n);
    nvg_s3_compiler_destroy(c);
    const int pass = a == NVG_S3_COMPILE_FAILED && b == NVG_S3_COMPILE_TIMEOUT && d == NVG_S3_COMPILE_FAILED;
    printf("S3_WATCH %s (%d %d %d)\n", pass ? "PASS" : "FAIL", a, b, d);
    return !pass;
}
