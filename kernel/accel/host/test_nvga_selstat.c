// SPDX-License-Identifier: GPL-3.0-only
// Host test of kext/nvga_selstat.h (NVGA A4, "nvga-selectors"): records, error codes, overflow, full table, and
// concurrent callers (the kext calls it from every user client thread without a lock).
#include "nvga_selstat.h"

#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int failures;
#define CHECK(c) do { if (!(c)) { fprintf(stderr, "%s:%d: CHECK(%s)\n", __FILE__, __LINE__, #c); failures++; } } while (0)

static struct nvga_selstat_rec *find(struct nvga_selstat *t, unsigned kind, uint32_t sel, const char *name)
{
    uint64_t key = nvga_selstat_key(kind, sel, name);
    for (unsigned i = 0; i < NVGA_SELSTAT_SLOTS; i++)
        if (t->rec[i].key == key)
            return &t->rec[i];
    return NULL;
}

static uint64_t rc_count(const struct nvga_selstat_rec *r, uint32_t rc)
{
    for (unsigned i = 0; i < NVGA_SELSTAT_RCS; i++)
        if (r->rc_code[i] == rc)
            return r->rc_n[i];
    return 0;
}

static void test_basic(void)
{
    struct nvga_selstat *t = calloc(1, sizeof(*t));
    nvga_selstat_hit(t, NVGA_UC_DEVICE, 5, "WindowServer", 0);
    nvga_selstat_hit(t, NVGA_UC_DEVICE, 5, "WindowServer", 0xe00002c2u);
    nvga_selstat_hit(t, NVGA_UC_DEVICE, 5, "WindowServer", 0xe00002c2u);
    nvga_selstat_hit(t, NVGA_UC_DEVICE, 5, "MetalTest", 0);
    nvga_selstat_hit(t, NVGA_UC_SHARED, 5, "WindowServer", 0);
    nvga_selstat_hit(t, NVGA_UC_OPEN, 4, "WindowServer", 0xe00002beu);
    struct nvga_selstat_rec *ws = find(t, NVGA_UC_DEVICE, 5, "WindowServer");
    CHECK(ws && ws->ready == 1 && strcmp(ws->name, "WindowServer") == 0);
    CHECK(ws && ws->calls == 3 && rc_count(ws, 0xe00002c2u) == 2 && ws->rc_other == 0);
    struct nvga_selstat_rec *mt = find(t, NVGA_UC_DEVICE, 5, "MetalTest");
    CHECK(mt && mt->calls == 1 && mt->rc_code[0] == 0);
    struct nvga_selstat_rec *sh = find(t, NVGA_UC_SHARED, 5, "WindowServer");
    CHECK(sh && sh->calls == 1);
    struct nvga_selstat_rec *op = find(t, NVGA_UC_OPEN, 4, "WindowServer");
    CHECK(op && op->calls == 1 && rc_count(op, 0xe00002beu) == 1);
    CHECK(op && nvga_selstat_kind(op->key) == NVGA_UC_OPEN && nvga_selstat_selector(op->key) == 4);
    CHECK(strcmp(nvga_selstat_kind_name(NVGA_UC_QUEUE), "CommandQueue") == 0);
    // NVGA's own client: an open keeps its type's low half under NVGA_SELSTAT_OPEN, apart from selector 1
    nvga_selstat_hit(t, NVGA_UC_NVGA, NVGA_SELSTAT_OPEN | 0x0001u, "nvga_ctl", 0);
    nvga_selstat_hit(t, NVGA_UC_NVGA, 1, "nvga_ctl", 0);
    struct nvga_selstat_rec *no = find(t, NVGA_UC_NVGA, NVGA_SELSTAT_OPEN | 0x0001u, "nvga_ctl");
    struct nvga_selstat_rec *nc = find(t, NVGA_UC_NVGA, 1, "nvga_ctl");
    CHECK(no && nc && no != nc && no->calls == 1 && nc->calls == 1);
    CHECK(no && nvga_selstat_selector(no->key) == (NVGA_SELSTAT_OPEN | 1u));
    CHECK(strcmp(nvga_selstat_kind_name(NVGA_UC_NVGA), "NVGA") == 0);
    CHECK(t->total == 8 && t->dropped == 0);
    free(t);
}

static void test_rc_overflow_and_names(void)
{
    struct nvga_selstat *t = calloc(1, sizeof(*t));
    for (uint32_t rc = 1; rc <= NVGA_SELSTAT_RCS + 3; rc++)
        nvga_selstat_hit(t, NVGA_UC_QUEUE, 1, "p", 0xe0000000u + rc);
    struct nvga_selstat_rec *r = find(t, NVGA_UC_QUEUE, 1, "p");
    CHECK(r && r->calls == NVGA_SELSTAT_RCS + 3 && r->rc_other == 3);
    for (unsigned i = 0; r && i < NVGA_SELSTAT_RCS; i++)
        CHECK(r->rc_n[i] == 1);
    // a selector beyond 24 bits saturates; a name longer than the record is cut and still NUL-terminated
    nvga_selstat_hit(t, NVGA_UC_2D, 0x12345678u, "a-process-name-longer-than-twenty", 0);
    struct nvga_selstat_rec *s = find(t, NVGA_UC_2D, 0xffffffu, "a-process-name-longer-than-twenty");
    CHECK(s && nvga_selstat_selector(s->key) == 0xffffffu && strlen(s->name) == NVGA_SELSTAT_NAME - 1);
    free(t);
}

static void test_full(void)
{
    struct nvga_selstat *t = calloc(1, sizeof(*t));
    for (uint32_t sel = 0; sel < NVGA_SELSTAT_SLOTS + 10; sel++)
        nvga_selstat_hit(t, NVGA_UC_SURFACE, sel, "x", 0);
    unsigned used = 0;
    for (unsigned i = 0; i < NVGA_SELSTAT_SLOTS; i++)
        used += t->rec[i].key != 0;
    CHECK(used == NVGA_SELSTAT_SLOTS && t->dropped == 10 && t->total == NVGA_SELSTAT_SLOTS + 10);
    // a key already in the full table still counts
    nvga_selstat_hit(t, NVGA_UC_SURFACE, 3, "x", 0);
    CHECK(t->dropped == 10 && find(t, NVGA_UC_SURFACE, 3, "x")->calls == 2);
    free(t);
}

#define THREADS 8
#define ITERS 50000
#define KEYS 40
static struct nvga_selstat *shared;
static void *worker(void *arg)
{
    unsigned id = (unsigned) (uintptr_t) arg;
    char name[8];
    snprintf(name, sizeof(name), "p%u", id % 2);
    for (unsigned i = 0; i < ITERS; i++) {
        uint32_t sel = (i * 7u + id) % KEYS;
        uint32_t rc = (i % 5 == 0) ? 0xe0000001u + (i / 5) % 6 : 0;
        nvga_selstat_hit(shared, NVGA_UC_DEVICE, sel, name, rc);
    }
    return NULL;
}

static void test_threads(void)
{
    shared = calloc(1, sizeof(*shared));
    pthread_t th[THREADS];
    for (uintptr_t i = 0; i < THREADS; i++)
        CHECK(pthread_create(&th[i], NULL, worker, (void *) i) == 0);
    for (unsigned i = 0; i < THREADS; i++)
        pthread_join(th[i], NULL);
    uint64_t calls = 0, errs = 0, recs = 0;
    for (unsigned i = 0; i < NVGA_SELSTAT_SLOTS; i++) {
        struct nvga_selstat_rec *r = &shared->rec[i];
        if (!r->key)
            continue;
        recs++;
        CHECK(r->ready == 1 && (strcmp(r->name, "p0") == 0 || strcmp(r->name, "p1") == 0));
        calls += r->calls;
        errs += r->rc_other;
        for (unsigned j = 0; j < NVGA_SELSTAT_RCS; j++) {
            errs += r->rc_n[j];
            for (unsigned k = 0; k < j; k++)
                CHECK(!r->rc_code[j] || r->rc_code[j] != r->rc_code[k]);   // one bucket per code
        }
    }
    CHECK(recs == 2 * KEYS);
    CHECK(calls == (uint64_t) THREADS * ITERS && shared->total == calls && shared->dropped == 0);
    CHECK(errs == (uint64_t) THREADS * (ITERS / 5));
    free(shared);
}

int main(void)
{
    test_basic();
    test_rc_overflow_and_names();
    test_full();
    test_threads();
    if (failures) {
        fprintf(stderr, "test_nvga_selstat: %d FAILED\n", failures);
        return 1;
    }
    printf("test_nvga_selstat: PASS\n");
    return 0;
}
