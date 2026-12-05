/* SPDX-License-Identifier: Apache-2.0 */
/* S3 compile: GLVC -> NVuc through NVIDIA's own compiler, in process (nvg_s3_compile.h). */
#include "nvg_s3_compile.h"
#include "nvg_s3_blob.h"
#include <pthread.h>
#include <stdlib.h>
#include <string.h>

#define REGION 0x2000u                                 /* the request blocks, as large as the harness gives them */
#define GLSPIRVC 0x474c535049525643ull

typedef void *(*create_fn)(void *req);
typedef int (*deser_fn)(void *blob_len, void *iface, void *req_creq);
typedef int (*compile_fn)(void *req, void *creq, void *res);
typedef int (*destroy_fn)(void *req);

struct nvg_s3_compiler {
    pthread_mutex_t lock;
    void *iface;
    void *alloc_tbl[16];                               /* 0x80-byte callback table: alloc, free, the rest null */
    create_fn create; deser_fn deser; compile_fn compile; destroy_fn destroy;
};

static void *a_alloc(void *ctx, size_t n) { (void)ctx; return malloc(n); }
static void a_free(void *ctx, void *p) { (void)ctx; free(p); }

struct nvg_s3_compiler *nvg_s3_compiler_create(nvg_s3_lookup_fn lookup, nvg_s3_getif_fn getif)
{
    if (!lookup || !getif) return NULL;
    struct nvg_s3_compiler *c = calloc(1, sizeof *c);
    if (!c) return NULL;
    pthread_mutex_init(&c->lock, NULL);
    c->alloc_tbl[0] = (void *)a_alloc;
    c->alloc_tbl[1] = (void *)a_free;
    c->create = (create_fn)lookup("GLVCreateGLVCompilerInstance");
    c->deser = (deser_fn)lookup("GLVDeserializeGLVC");
    c->compile = (compile_fn)lookup("GLVCompileNVVMIRToUCode");
    c->destroy = (destroy_fn)lookup("GLVDestroyGLVCompilerInstance");
    const uint64_t version[2] = { 1, 1 };
    if (!c->create || !c->deser || !c->compile || !c->destroy || getif(GLSPIRVC, version, &c->iface) || !c->iface) {
        nvg_s3_compiler_destroy(c);
        return NULL;
    }
    /* one instance created and destroyed as a check that the compiler answers (each compile makes its own) */
    uint8_t *req = calloc(1, REGION);
    if (!req) { nvg_s3_compiler_destroy(c); return NULL; }
    *(void **)req = c->alloc_tbl;
    *(void **)(req + 0x200) = c->iface;
    *(uint32_t *)(req + 0x208) = 3;
    void *inst = c->create(req);
    if (inst) c->destroy(req);
    free(req);
    if (!inst) { nvg_s3_compiler_destroy(c); return NULL; }
    return c;
}

void nvg_s3_compiler_destroy(struct nvg_s3_compiler *c)
{
    if (!c) return;
    pthread_mutex_destroy(&c->lock);
    free(c);
}

int nvg_s3_compile(struct nvg_s3_compiler *c, const uint8_t *glvc, size_t len, uint8_t **nvuc, size_t *nvuc_len)
{
    return nvg_s3_compile_info(c, glvc, len, nvuc, nvuc_len, NULL);
}

int nvg_s3_compile_info(struct nvg_s3_compiler *c, const uint8_t *glvc, size_t len, uint8_t **nvuc, size_t *nvuc_len,
                        struct nvg_s3_compile_info *info)
{
    *nvuc = NULL; *nvuc_len = 0;
    if (info) memset(info, 0, sizeof *info);
    if (len < 28 || glvc[0] != 4) return NVG_S3_COMPILE_BAD_GLVC;
    uint8_t *req = calloc(1, REGION), *creq = calloc(1, REGION), *res = calloc(1, REGION), *blob = malloc(len);
    int rc = NVG_S3_COMPILE_NO_MEMORY;
    if (!req || !creq || !res || !blob) goto out;
    memcpy(blob, glvc, len);                           /* the compiler may keep pointers into it */
    pthread_mutex_lock(&c->lock);
    /* the ICD's own order for every compile (pb35's trace of GLV* calls): GLVCreateGLVCompilerInstance(req), the
     * module, GLVCompileNVVMIRToUCode, then GLVDestroyGLVCompilerInstance(req) on the same request, a stack block
     * the ICD reuses afterwards; so once destroyed nothing of the compiler points into ours */
    *(void **)req = c->alloc_tbl;
    *(void **)(req + 0x200) = c->iface;
    *(uint32_t *)(req + 0x208) = 3;
    if (!c->create(req)) { rc = NVG_S3_COMPILE_FAILED; goto unlock; }
    void *a0[2] = { blob, (void *)(uintptr_t)len }, *a1[2] = { req, creq };
    if (c->deser(a0, c->iface, a1)) { rc = NVG_S3_COMPILE_DESERIALIZE; goto destroy; }
    *(void **)req = c->alloc_tbl;
    *(void **)(req + 0x200) = c->iface;
    *(uint32_t *)(req + 0x208) = 3;
    if (c->compile(req, creq, res)) { rc = NVG_S3_COMPILE_FAILED; goto destroy; }
    const uint8_t *u = *(uint8_t **)res;
    if (!u || memcmp(u, "NVuc", 4)) { rc = NVG_S3_COMPILE_NO_NVUC; goto destroy; }
    uint32_t n;
    memcpy(&n, u + 0x18, 4);
    if (n < 0x20 || !(*nvuc = malloc(n))) { rc = n < 0x20 ? NVG_S3_COMPILE_NO_NVUC : NVG_S3_COMPILE_NO_MEMORY; goto destroy; }
    memcpy(*nvuc, u, n);                               /* copied before the instance (which owns it) goes */
    size_t total;
    if (nvg_s3_nvuc_normalize(*nvuc, n, &total) || total != n) { free(*nvuc); *nvuc = NULL; rc = NVG_S3_COMPILE_NO_NVUC; goto destroy; }
    *nvuc_len = n;
    if (info) memcpy(&info->bank0_16, creq + 0x90, 4);   /* the compiler's bank-0 extent (nvg_s3_compile.h) */
    rc = NVG_S3_COMPILE_OK;
destroy:
    c->destroy(req);
unlock:
    pthread_mutex_unlock(&c->lock);
out:
    free(req); free(creq); free(res); free(blob);
    return rc;
}
