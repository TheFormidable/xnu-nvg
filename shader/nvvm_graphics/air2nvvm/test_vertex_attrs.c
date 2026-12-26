/* SPDX-License-Identifier: GPL-3.0-only
 * air2nvvm_vertex_attributes (MTLFunction vertexAttributes / stageInputAttributes, SEL-001) on the fixtures:
 * a vertex function with five [[attribute(n)]] inputs, a post-tessellation vertex function's control point field, a
 * kernel's [[stage_in]] and a function with none. tools/check_vertex_attributes.sh builds and runs it.
 * usage: test_vertex_attrs <fixtures dir> */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "air2nvvm_api.h"

static int checks, failures;
#define CHECK(c) do { checks++; if (!(c)) { failures++; fprintf(stderr, "FAIL %s:%d %s\n", __FILE__, __LINE__, #c); } } while (0)

static char *slurp(const char *dir, const char *file, size_t *n)
{
    char path[1024]; snprintf(path, sizeof path, "%s/%s", dir, file);
    FILE *f = fopen(path, "rb");
    if (!f) { fprintf(stderr, "read %s\n", path); exit(2); }
    fseek(f, 0, SEEK_END); long l = ftell(f); fseek(f, 0, SEEK_SET);
    char *p = malloc((size_t)l + 1);
    if (!p || fread(p, 1, (size_t)l, f) != (size_t)l) exit(2);
    fclose(f); p[l] = 0; *n = (size_t)l;
    return p;
}
static int is(const char *dir, const char *file, const char *fn, const char *want)
{
    size_t n; char *air = slurp(dir, file, &n);
    char *j = air2nvvm_vertex_attributes(air, n, fn);
    int ok = want ? j && !strcmp(j, want) : !j;
    if (!ok) fprintf(stderr, "  %s %s: got %s\n       want %s\n", file, fn, j ? j : "NULL", want ? want : "NULL");
    free(j); free(air);
    return ok;
}
int main(int argc, char **argv)
{
    if (argc < 2) { fprintf(stderr, "usage: test_vertex_attrs <fixtures dir>\n"); return 2; }
    const char *d = argv[1];
    CHECK(is(d, "metaltest/raster2.ll", "stageInVert",
             "[{\"name\":\"pos\",\"index\":0,\"type\":\"float2\",\"active\":1,\"patch\":0,\"cp\":0},"
             "{\"name\":\"color\",\"index\":1,\"type\":\"float4\",\"active\":1,\"patch\":0,\"cp\":0},"
             "{\"name\":\"k\",\"index\":2,\"type\":\"half2\",\"active\":1,\"patch\":0,\"cp\":0},"
             "{\"name\":\"offset\",\"index\":3,\"type\":\"float\",\"active\":1,\"patch\":0,\"cp\":0},"
             "{\"name\":\"icolor\",\"index\":4,\"type\":\"float4\",\"active\":1,\"patch\":0,\"cp\":0}]"));
    CHECK(is(d, "metaltest/raster2.ll", "posVert", "[]"));
    CHECK(is(d, "metaltest/tess.ll", "tessVert",
             "[{\"name\":\"position\",\"index\":0,\"type\":\"float4\",\"active\":1,\"patch\":0,\"cp\":1}]"));
    CHECK(is(d, "audit-src/audit2.ll", "m_stagein",
             "[{\"name\":\"a\",\"index\":0,\"type\":\"float4\",\"active\":1,\"patch\":0,\"cp\":0},"
             "{\"name\":\"b\",\"index\":1,\"type\":\"uint2\",\"active\":1,\"patch\":0,\"cp\":0},"
             "{\"name\":\"c\",\"index\":2,\"type\":\"half2\",\"active\":1,\"patch\":0,\"cp\":0}]"));
    CHECK(is(d, "metaltest/raster2.ll", "noSuchFunction", NULL));
    printf("test_vertex_attrs: %d checks, %d failures\n", checks, failures);
    return failures != 0;
}
