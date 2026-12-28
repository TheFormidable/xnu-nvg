/* SPDX-License-Identifier: GPL-3.0-only */
#include "nvga_version.h"

#include <stdio.h>
#include <string.h>

#define CHECK(expr) do { if (!(expr)) { \
    fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #expr); \
    return 1; \
} } while (0)

static int expect_version(const char *text, uint32_t major, uint32_t minor, uint32_t patch)
{
    uint32_t out[3] = { 0, 0, 0 };
    CHECK(nvga_parse_version_triplet(text, out));
    CHECK(out[0] == major);
    CHECK(out[1] == minor);
    CHECK(out[2] == patch);
    return 0;
}

int main(void)
{
    uint32_t out[3] = { 0, 0, 0 };
    CHECK(expect_version("620.70.06", 620, 70, 6) == 0);
    CHECK(expect_version("620.85.02", 620, 85, 2) == 0);
    CHECK(expect_version("1.2.3", 1, 2, 3) == 0);
    CHECK(expect_version("4294967295.0.0", UINT32_MAX, 0, 0) == 0);

    CHECK(!nvga_parse_version_triplet(NULL, out));
    CHECK(!nvga_parse_version_triplet("", out));
    CHECK(!nvga_parse_version_triplet("620.85", out));
    CHECK(!nvga_parse_version_triplet("620..02", out));
    CHECK(!nvga_parse_version_triplet("620.85.02.1", out));
    CHECK(!nvga_parse_version_triplet("620.85.02beta", out));
    CHECK(!nvga_parse_version_triplet("4294967296.0.0", out));
    CHECK(!nvga_parse_version_triplet("620.-1.2", out));
    CHECK(!nvga_parse_version_triplet("620.85.02", NULL));

    puts("NVGA version parser: PASS");
    return 0;
}
