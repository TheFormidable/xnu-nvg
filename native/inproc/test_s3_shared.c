/* SPDX-License-Identifier: GPL-3.0-only
 * Host test (native/tests/test_s3_blob.sh): a compute NVuc with section 60 (the shared memory it declares itself; CoreImage's
 * lanczosDownH/V through the stitcher, K1 14-dic: 40 and 48 KiB) is accepted, and nvg_s3_nvuc_shared_bytes reads its size;
 * without the section, or in another stage, it reads 0. pb52 (layout_oracle shared): the driver's own exports carry the
 * size in the launch word NVG_S3_STATE_THREADGROUP only, which nvg_s3_pipeline.c raises to it. */
#include "nvg_s3_blob.h"
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static void w32(uint8_t *p, uint32_t v) { memcpy(p, &v, 4); }
static void w16(uint8_t *p, uint16_t v) { memcpy(p, &v, 2); }
static void w64(uint8_t *p, uint64_t v) { memcpy(p, &v, 8); }
/* records 3(8) 69(0) [60(0) word5=shared] 1(code 64): the shape of the refused lanczos NVuc */
static size_t mk(uint8_t *uc, uint16_t stage, uint32_t shared) {
    const int with60 = shared != 0;
    const uint32_t n = with60 ? 4 : 3, hdr = 0x20 + 0x20 * n, code = 64;
    const uint32_t total = hdr + 8 + code;
    memset(uc, 0, total);
    memcpy(uc, "NVuc", 4); w32(uc + 4, 1); w16(uc + 8, (uint16_t)n); w16(uc + 0x10, stage); w16(uc + 0x12, 4); w32(uc + 0x18, total);
    uint8_t *r = uc + 0x20;
    w32(r, 3); w32(r + 4, 8); w64(r + 8, hdr); r += 0x20;
    w32(r, 69); w32(r + 16, 0xd); r += 0x20;
    if (with60) { w32(r, 60); w32(r + 20, shared); r += 0x20; }
    w32(r, 1); w32(r + 4, code); w64(r + 8, hdr + 8);
    return total;
}
int main(void) {
    static uint8_t uc[4096], out[1 << 16];
    int bad = 0;
    size_t n = mk(uc, NVG_S3_STAGE_COMPUTE, 0xa000), sz = sizeof out;
    uint32_t got = nvg_s3_nvuc_shared_bytes(uc, n);
    if (got != 0xa000) { printf("FAIL shared bytes %u, want 40960\n", got); bad = 1; }
    int rc = nvg_s3_blob_build(uc, n, NULL, 32, 32, 1, 0, out, &sz);
    if (rc) { printf("FAIL section 60 refused: %d\n", rc); bad = 1; }
    n = mk(uc, NVG_S3_STAGE_COMPUTE, 0);
    /* the compiler's own shared memory (spills: STS past the declared arrays) comes after them: gemv 512 + 2560, 22-dic */
    if ((got = nvg_s3_shared_total(512, 2560)) != 3072) { printf("FAIL total 512+2560: %u\n", got); bad = 1; }
    if ((got = nvg_s3_shared_total(1152, 128)) != 1280) { printf("FAIL total 1152+128: %u\n", got); bad = 1; }
    if ((got = nvg_s3_shared_total(100, 64)) != 192) { printf("FAIL total rounds the declared to 128: %u\n", got); bad = 1; }
    if ((got = nvg_s3_shared_total(100, 0)) != 100) { printf("FAIL total without section 60: %u\n", got); bad = 1; }
    if ((got = nvg_s3_shared_total(0, 40960)) != 40960) { printf("FAIL total, nothing declared: %u\n", got); bad = 1; }
    if ((got = nvg_s3_nvuc_shared_bytes(uc, n))) { printf("FAIL no section 60: %u\n", got); bad = 1; }
    n = mk(uc, NVG_S3_STAGE_FRAGMENT, 0xc000);
    if ((got = nvg_s3_nvuc_shared_bytes(uc, n))) { printf("FAIL fragment: %u\n", got); bad = 1; }
    if ((got = nvg_s3_nvuc_shared_bytes(uc, 16))) { printf("FAIL short NVuc: %u\n", got); bad = 1; }
    printf("S3 SHARED %s\n", bad ? "FAIL" : "PASS");
    return bad;
}
