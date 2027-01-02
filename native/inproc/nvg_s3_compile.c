/* SPDX-License-Identifier: GPL-3.0-only */
/* S3 compile: GLVC -> NVuc through NVIDIA's own compiler, in process (nvg_s3_compile.h). */
#ifndef _GNU_SOURCE
#define _GNU_SOURCE               /* clock_gettime under -std=c11 */
#endif
#include "nvg_s3_compile.h"
#include "nvg_s3_blob.h"
#include <errno.h>
#include <pthread.h>
#include <time.h>
#include <unistd.h>
#include <stdlib.h>
#include <string.h>

#define REGION 0x2000u                                 /* the request blocks, as large as the harness gives them */
#define GLSPIRVC 0x474c535049525643ull

typedef void *(*create_fn)(void *req);
typedef int (*deser_fn)(void *blob_len, void *iface, void *req_creq);
typedef int (*compile_fn)(void *req, void *creq, void *res);
typedef int (*destroy_fn)(void *req);

struct nvg_s3_worker;
struct nvg_s3_compiler {
    pthread_mutex_t lock;          /* one compile at a time */
    struct nvg_s3_worker *worker;
    unsigned stuck;               /* compiles left behind past the limit (under lock): their thread still uses this */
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
    if (c->stuck) return;                 /* leaked on purpose: a compile that never returned still reads it */
    pthread_mutex_destroy(&c->lock);   /* an idle worker stays parked: it does not touch c without a job */
    free(c);
}

int nvg_s3_compile(struct nvg_s3_compiler *c, const uint8_t *glvc, size_t len, uint8_t **nvuc, size_t *nvuc_len)
{
    return nvg_s3_compile_info(c, glvc, len, nvuc, nvuc_len, NULL);
}

static int compile_unwatched(struct nvg_s3_compiler *c, const uint8_t *glvc, size_t len, uint8_t **nvuc, size_t *nvuc_len,
                        struct nvg_s3_compile_info *info)
{
    *nvuc = NULL; *nvuc_len = 0;
    if (info) memset(info, 0, sizeof *info);
    if (len < 28 || glvc[0] != 4) return NVG_S3_COMPILE_BAD_GLVC;
    uint8_t *req = calloc(1, REGION), *creq = calloc(1, REGION), *res = calloc(1, REGION), *blob = malloc(len);
    int rc = NVG_S3_COMPILE_NO_MEMORY;
    if (!req || !creq || !res || !blob) goto out;
    memcpy(blob, glvc, len);                           /* the compiler may keep pointers into it */
    /* the ICD's own order for every compile (pb35's trace of GLV* calls): GLVCreateGLVCompilerInstance(req), the
     * module, GLVCompileNVVMIRToUCode, then GLVDestroyGLVCompilerInstance(req) on the same request, a stack block
     * the ICD reuses afterwards; so once destroyed nothing of the compiler points into ours */
    *(void **)req = c->alloc_tbl;
    *(void **)(req + 0x200) = c->iface;
    *(uint32_t *)(req + 0x208) = 3;
    if (!c->create(req)) { rc = NVG_S3_COMPILE_FAILED; goto out; }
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
out:
    free(req); free(creq); free(res); free(blob);
    return rc;
}

/* A watched compile: NVIDIA's compiler has kernels it never returns from at NVVM_OPT_LEVEL_1..3 (PolyStrata's
 * poly_mm_m3_q4_K, reproduced in the cloud with 620.85.02), and no call of an app may block for ever. Compiles run on
 * one worker thread per compiler; past the limit the caller gets NVG_S3_COMPILE_TIMEOUT and the worker is left behind
 * (it cannot be cancelled inside the compiler, and keeps a core until the process ends). The worker never exits: the
 * compiler's thread-local state is not torn down between compiles. */
struct nvg_s3_worker {
    struct nvg_s3_compiler *c;
    pthread_mutex_t mu;
    pthread_cond_t wake, done;
    pid_t pid;                                  /* a forked child has no worker thread: it makes its own */
    uint8_t *glvc, *nvuc;
    size_t len, nvuc_len;
    struct nvg_s3_compile_info info;
    int rc, pending, finished;
};

static void *worker_run(void *arg)
{
    struct nvg_s3_worker *w = arg;
    pthread_mutex_lock(&w->mu);
    for (;;) {
        while (!w->pending) pthread_cond_wait(&w->wake, &w->mu);
        w->pending = 0;
        pthread_mutex_unlock(&w->mu);
        const int rc = compile_unwatched(w->c, w->glvc, w->len, &w->nvuc, &w->nvuc_len, &w->info);
        pthread_mutex_lock(&w->mu);
        w->rc = rc;
        w->finished = 1;
        pthread_cond_signal(&w->done);
    }
    return NULL;
}

static struct nvg_s3_worker *worker_start(struct nvg_s3_compiler *c)
{
    struct nvg_s3_worker *w = calloc(1, sizeof *w);
    if (!w) return NULL;
    w->c = c; w->pid = getpid();
    pthread_mutex_init(&w->mu, NULL);
    pthread_cond_init(&w->wake, NULL);
    pthread_cond_init(&w->done, NULL);
    pthread_attr_t at;
    pthread_t t;
    pthread_attr_init(&at);
    pthread_attr_setdetachstate(&at, PTHREAD_CREATE_DETACHED);
    pthread_attr_setstacksize(&at, 16u << 20);          /* the compiler recurses deeply */
    const int started = !pthread_create(&t, &at, worker_run, w);
    pthread_attr_destroy(&at);
    if (!started) { free(w); return NULL; }
    return w;
}

/* NVG_COMPILE_TIMEOUT: seconds (default 60); 0 waits for ever on the caller's thread */
static unsigned limit_seconds(void)
{
    const char *e = getenv("NVG_COMPILE_TIMEOUT");
    return e ? (unsigned)strtoul(e, NULL, 10) : 60u;
}

/* c->lock held */
static int compile_watched(struct nvg_s3_compiler *c, const uint8_t *glvc, size_t len, uint8_t **nvuc, size_t *nvuc_len,
                           struct nvg_s3_compile_info *info, unsigned limit)
{
    if (!c->worker || c->worker->pid != getpid()) c->worker = worker_start(c);
    struct nvg_s3_worker *w = c->worker;
    uint8_t *copy = w ? malloc(len) : NULL;            /* an abandoned worker keeps reading it */
    if (!copy) return NVG_S3_COMPILE_NO_MEMORY;
    memcpy(copy, glvc, len);
    struct timespec until;
    clock_gettime(CLOCK_REALTIME, &until);
    until.tv_sec += limit;
    pthread_mutex_lock(&w->mu);
    w->glvc = copy; w->len = len; w->pending = 1; w->finished = 0;
    pthread_cond_signal(&w->wake);
    while (!w->finished && pthread_cond_timedwait(&w->done, &w->mu, &until) != ETIMEDOUT) { }
    if (!w->finished) {
        pthread_mutex_unlock(&w->mu);
        c->worker = NULL;
        c->stuck++;
        return NVG_S3_COMPILE_TIMEOUT;
    }
    const int rc = w->rc;
    *nvuc = w->nvuc; *nvuc_len = w->nvuc_len; w->nvuc = NULL;
    if (info) *info = w->info;
    pthread_mutex_unlock(&w->mu);
    free(copy);
    return rc;
}

int nvg_s3_compile_info(struct nvg_s3_compiler *c, const uint8_t *glvc, size_t len, uint8_t **nvuc, size_t *nvuc_len,
                        struct nvg_s3_compile_info *info)
{
    *nvuc = NULL; *nvuc_len = 0;
    if (info) memset(info, 0, sizeof *info);
    if (len < 28 || glvc[0] != 4) return NVG_S3_COMPILE_BAD_GLVC;
    const unsigned limit = limit_seconds();
    pthread_mutex_lock(&c->lock);
    const int rc = limit ? compile_watched(c, glvc, len, nvuc, nvuc_len, info, limit)
                         : compile_unwatched(c, glvc, len, nvuc, nvuc_len, info);
    pthread_mutex_unlock(&c->lock);
    return rc;
}
