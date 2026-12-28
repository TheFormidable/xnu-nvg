/*
 * NVGDisplay D1 host harness: the unmodified NVKMS core (selected OGKM release, built for the host with its own flags) linked
 * with the display layer (nvgd_os.c, nvgd_q.c) and NVGRM's pthread stand-in for nvxnu_kpi.h. Checks the layer's
 * behaviour against nvidia-modeset-linux.c: the worker queue, timers, ref pointers, the PM lock and the module
 * start with an RM that is not there. Nothing simulates a GPU or a working RM: the only RM here answers every call
 * with NV_ERR_NOT_SUPPORTED, and the test checks that NVKMS gives up cleanly.
 *
 * SPDX-License-Identifier: GPL-3.0-only
 */
#include "nvidia-modeset-os-interface.h"
#include "nvkms.h"
#include "nvkms-kapi.h"
#include "nvUnixVersion.h"
#include "nv-kernel-rmapi-ops.h"
#include "nvos.h"
#include "kernel-open/common/inc/nv-modeset-interface.h"
#include "nvkms-kapi-internal.h"
#include "nvgd_glue.h"
#include "nvgd_display.h"
#include "nvgd_fb.h"
#include "nvgd_console.h"
#include "nvgd_q.h"
#include "nvxnu_kpi.h"
#include <stdio.h>
#include <string.h>
#include <unistd.h>

extern char nvxnu_host_log[];
extern size_t nvxnu_host_log_len;
#include "nvgd_test.h"

static int pass, fail;
#define CHECK(cond, what) do { if (cond) pass++; else { fail++; printf("FAIL %s:%d %s\n", __FILE__, __LINE__, what); } } while (0)

static void log_reset(void) { nvxnu_host_log[0] = 0; nvxnu_host_log_len = 0; }

/* --- the worker queue ---------------------------------------------------------------------------------------- */

static char order[16];
static int order_n;
static nvgd_q_t tq;
static nvgd_q_item_t qa, qb, qc, qself;
static int self_runs;
static void put_char(void *arg) { order[order_n++] = (char)(long)arg; usleep(2000); }
static void requeue_once(void *arg)
{
    (void)arg;
    if (++self_runs == 1)
        (void)nvgd_q_schedule(&tq, &qself);  /* re-queue from its own callback: allowed, as nv_kthread_q */
}

static void test_queue(void)
{
    CHECK(nvgd_q_init(&tq) == 0, "queue starts");
    nvgd_q_item_init(&qa, put_char, (void *)'a');
    nvgd_q_item_init(&qb, put_char, (void *)'b');
    nvgd_q_item_init(&qc, put_char, (void *)'c');
    CHECK(nvgd_q_schedule(&tq, &qa) == 1, "schedule a");
    CHECK(nvgd_q_schedule(&tq, &qb) == 1, "schedule b");
    CHECK(nvgd_q_schedule(&tq, &qb) == 0, "b already queued is refused");
    CHECK(nvgd_q_schedule(&tq, &qc) == 1, "schedule c");
    nvgd_q_flush(&tq);
    CHECK(order_n == 3 && memcmp(order, "abc", 3) == 0, "items run once, in order");
    nvgd_q_item_init(&qself, requeue_once, NULL);
    (void)nvgd_q_schedule(&tq, &qself);
    nvgd_q_flush(&tq);
    CHECK(self_runs == 2, "flush waits for an item that re-queued itself");
    order_n = 0;
    (void)nvgd_q_schedule(&tq, &qa);
    (void)nvgd_q_schedule(&tq, &qb);
    nvgd_q_stop(&tq);
    CHECK(order_n == 2, "stop runs what is still queued");
}

/* --- timers, ref pointers and the PM lock ----------------------------------------------------------------------- */

static volatile int runs, under_lock, on_worker;
static void *seen_ptr;
static NvU32 seen_u32;
static void proc(void *dataPtr, NvU32 dataU32)
{
    runs++;
    seen_ptr = dataPtr;
    seen_u32 = dataU32;
    under_lock = nvgd_test_lock_held();
    on_worker = nvgd_test_on_worker();
}

static void wait_runs(int n, int ms)
{
    while (runs < n && ms-- > 0)
        usleep(1000);
}

static void test_timers(void)
{
    struct nvgd_stats st;
    nvkms_timer_handle_t *t;
    struct nvkms_ref_ptr *r;
    int obj, i, ok;
    unsigned long long t0;

    CHECK(nvgd_test_runtime_start() == 0, "runtime starts");

    /* immediate timer: on the worker, under nvkms_lock, once */
    runs = 0;
    t = nvkms_alloc_timer(proc, &obj, 7, 0);
    CHECK(t != NULL, "immediate timer");
    wait_runs(1, 1000);
    CHECK(runs == 1 && seen_ptr == &obj && seen_u32 == 7, "immediate timer ran with its data");
    CHECK(under_lock && on_worker, "proc runs on the worker under nvkms_lock");
    nvgd_test_lock();
    nvkms_free_timer(t);  /* complete: freed now (LSan checks) */
    nvgd_test_unlock();

    /* delayed timer: not before its delay */
    runs = 0;
    t0 = nvxnu_kpi_uptime_ns();
    t = nvkms_alloc_timer(proc, &obj, 8, 30000);
    CHECK(t != NULL, "delayed timer");
    wait_runs(1, 2000);
    CHECK(runs == 1 && nvxnu_kpi_uptime_ns() - t0 >= 30000000ull, "delayed timer ran after 30 ms, not before");
    nvgd_test_lock();
    nvkms_free_timer(t);
    nvgd_test_unlock();

    /* cancelled before it fires: never runs, freed by the worker */
    runs = 0;
    nvgd_test_lock();
    t = nvkms_alloc_timer(proc, &obj, 9, 20000);
    nvkms_free_timer(t);
    nvgd_test_unlock();
    usleep(80000);
    nvgd_test_flush();
    CHECK(runs == 0, "cancelled timer does not run");

    /* ref-ptr timer: gets the object; once the ref_ptr is freed, it is cancelled */
    runs = 0;
    r = nvkms_alloc_ref_ptr(&obj);
    CHECK(r != NULL, "ref_ptr");
    CHECK(nvkms_alloc_timer_with_ref_ptr(proc, r, 3, 0) == NV_TRUE, "ref timer");
    wait_runs(1, 1000);
    CHECK(runs == 1 && seen_ptr == &obj && seen_u32 == 3, "ref timer ran with the referenced object");
    nvgd_test_lock();
    CHECK(nvkms_alloc_timer_with_ref_ptr(proc, r, 4, 0) == NV_TRUE, "ref timer while the worker waits");
    nvkms_free_ref_ptr(r);  /* the object goes away before the worker can run it */
    nvgd_test_unlock();
    nvgd_test_flush();
    CHECK(runs == 1, "ref timer of a freed object is cancelled");

    /* PB18: a ref-ptr timer with a delay runs after it, as on Linux; cancelled if the object goes first */
    runs = 0;
    r = nvkms_alloc_ref_ptr(&obj);
    t0 = nvxnu_kpi_uptime_ns();
    nvgd_test_lock();
    CHECK(nvkms_alloc_timer_with_ref_ptr(proc, r, 5, 30000) == NV_TRUE, "delayed ref timer");
    nvgd_test_unlock();
    wait_runs(1, 2000);
    CHECK(runs == 1 && seen_ptr == &obj && seen_u32 == 5 && nvxnu_kpi_uptime_ns() - t0 >= 30000000ull,
          "delayed ref timer ran after 30 ms with the object");
    runs = 0;
    nvgd_test_lock();
    CHECK(nvkms_alloc_timer_with_ref_ptr(proc, r, 6, 20000) == NV_TRUE, "delayed ref timer to cancel");
    nvkms_free_ref_ptr(r);
    nvgd_test_unlock();
    usleep(80000);
    nvgd_test_flush();
    nvgd_get_stats(&st);
    CHECK(runs == 0 && st.ref_pool_free == 256, "delayed ref timer of a freed object: not run, back in the pool");

    /* D-D5: the pool */
    r = nvkms_alloc_ref_ptr(&obj);
    runs = 0;
    nvgd_test_lock();
    ok = 0;
    for (i = 0; i < 256; i++)
        ok += nvkms_alloc_timer_with_ref_ptr(proc, r, 0, 0) == NV_TRUE;
    CHECK(ok == 256, "256 ref timers from the pool");
    CHECK(nvkms_alloc_timer_with_ref_ptr(proc, r, 0, 0) == NV_FALSE, "257th refused: pool empty");
    CHECK(nvkms_alloc_timer_with_ref_ptr(proc, r, 0, 1000) == NV_FALSE, "delayed one refused too: pool empty");
    nvgd_test_unlock();
    nvgd_test_flush();
    nvgd_get_stats(&st);
    CHECK(runs == 256 && st.ref_timers_dropped == 2 && st.ref_pool_free == 256, "pool drained and refilled");
    nvgd_test_lock();
    nvkms_free_ref_ptr(r);
    nvgd_test_unlock();

    /* PM lock: the try path fails while suspend holds it for writing (bug 4432810 behaviour) */
    nvgd_test_pm_write_lock();
    CHECK(nvgd_test_pm_trylock() != 0, "PM trylock fails under suspend");
    nvgd_test_pm_write_unlock();
    CHECK(nvgd_test_pm_trylock() == 0, "PM trylock succeeds otherwise");
    nvgd_test_pm_unlock();

    /* stop with a timer still waiting: freed, never run (LSan checks) */
    runs = 0;
    t = nvkms_alloc_timer(proc, &obj, 1, 10000000);
    CHECK(t != NULL, "long timer");
    r = nvkms_alloc_ref_ptr(&obj);
    nvgd_test_lock();
    CHECK(nvkms_alloc_timer_with_ref_ptr(proc, r, 2, 10000000) == NV_TRUE, "long ref timer");
    nvkms_free_ref_ptr(r);  /* the timer's reference keeps r until stop drops it */
    nvgd_test_unlock();
    nvgd_test_runtime_stop();
    CHECK(runs == 0, "stop drops a timer that has not fired");
}

/* --- module start against an RM that is not there ------------------------------------------------------------- */

static int cb_sets, cb_clears, rm_ops_calls, root_allocs;
static const nvidia_modeset_callbacks_t *cb_now;
static int no_rm_alloc_stack(nvidia_modeset_stack_ptr *sp) { *sp = NULL; return 0; }
static void no_rm_free_stack(nvidia_modeset_stack_ptr sp) { (void)sp; }
static NvU32 no_rm_enumerate(nv_gpu_info_t *g) { (void)g; return 0; }
static int no_rm_open(NvU32 id, nvidia_modeset_stack_ptr sp, NvBool r) { (void)id; (void)sp; (void)r; return -19; }
static void no_rm_close(NvU32 id, nvidia_modeset_stack_ptr sp, NvBool r) { (void)id; (void)sp; (void)r; }
static void no_rm_op(nvidia_modeset_stack_ptr sp, void *cmd)
{
    nvidia_kernel_rmapi_ops_t *ops = cmd;

    (void)sp;
    rm_ops_calls++;
    switch (ops->op) {
    case NV04_ALLOC:
        if (ops->params.alloc.hClass == NV01_ROOT)
            root_allocs++;
        ops->params.alloc.status = NV_ERR_NOT_SUPPORTED;
        break;
    case NV01_FREE:
        ops->params.free.status = NV_ERR_NOT_SUPPORTED;
        break;
    case NV04_CONTROL:
        ops->params.control.status = NV_ERR_NOT_SUPPORTED;
        break;
    default:
        break;
    }
}
static int no_rm_set_callbacks(const nvidia_modeset_callbacks_t *cb)
{
    if ((cb_now != NULL && cb != NULL) || (cb_now == NULL && cb == NULL))
        return -22;
    if (cb != NULL)
        cb_sets++;
    else
        cb_clears++;
    cb_now = cb;
    return 0;
}
static NV_STATUS no_rm_get_ops(nvidia_modeset_rm_ops_t *o)
{
    if (strcmp(o->version_string, NV_VERSION_STRING) != 0)
        return NV_ERR_GENERIC;
    o->alloc_stack = no_rm_alloc_stack;
    o->free_stack = no_rm_free_stack;
    o->enumerate_gpus = no_rm_enumerate;
    o->open_gpu = no_rm_open;
    o->close_gpu = no_rm_close;
    o->op = no_rm_op;
    o->set_callbacks = no_rm_set_callbacks;
    return NV_OK;
}
static NV_STATUS old_rm_get_ops(nvidia_modeset_rm_ops_t *o)
{
    o->version_string = "580.95.05";
    return NV_ERR_GENERIC;
}
NV_STATUS nvidia_get_rm_ops(nvidia_modeset_rm_ops_t *o) { return no_rm_get_ops(o); }

static void test_module_start(void)
{
    struct NvKmsKapiFunctionsTable ft;
    unsigned int id = 0;

    log_reset();
    nvgd_os_set_rm_ops_source(old_rm_get_ops);
    CHECK(nvgd_module_start() == -22, "another release's RM is refused");
    CHECK(strstr(nvxnu_host_log, "Version mismatch: NVGRM(580.95.05) NVGDisplay(" NV_VERSION_STRING ")") != NULL,
          "version mismatch is logged with both versions");

    log_reset();
    nvgd_os_set_rm_ops_source(no_rm_get_ops);
    CHECK(nvgd_module_start() == -12, "NVKMS does not load without an RM client");
    CHECK(root_allocs == 1 && rm_ops_calls >= 1, "NVKMS asked the RM for its root client once");
    CHECK(strstr(nvxnu_host_log, "Failed to initialize client") != NULL, "NVKMS logged why");
    CHECK(cb_sets == 1 && cb_clears == 1 && cb_now == NULL, "RM callbacks set, then cleared on failure");
    CHECK(nvgd_gpu_id_for_os_device((void *)0x1, &id) == 0, "no GPU lookup once stopped");
    nvgd_module_stop();  /* never started: nothing to do */

    /* KAPI table (what NVGFramebuffer calls): a wrong version is refused, as on Linux */
    memset(&ft, 0, sizeof(ft));
    ft.versionString = "580.95.05";
    CHECK(nvKmsKapiGetFunctionsTable(&ft) == NV_FALSE, "KAPI refuses another release");
    memset(&ft, 0, sizeof(ft));
    ft.versionString = NV_VERSION_STRING;
    CHECK(nvKmsKapiGetFunctionsTable(&ft) == NV_TRUE && ft.applyModeSetConfig != NULL &&
          ft.registerVblankIntrCallback != NULL, "selected OGKM KAPI table is complete");
    CHECK(strcmp(nvgd_kapi_version(), NV_VERSION_STRING) == 0, "nub version string matches selected OGKM");

    /* D-D12: the pointers NVGFramebuffer gets from the nub */
    {
        struct nvgd_display_ptrs p;
        memset(&p, 0, sizeof(p));
        p.abi = 2;
        CHECK(nvgd_display_ptrs_fill(&p) == 0 && p.get_functions_table == NULL, "another pointer ABI is refused");
        p.abi = NVGD_DISPLAY_PTRS_ABI;
        CHECK(nvgd_display_ptrs_fill(&p) == 1 && p.get_functions_table == (void *)nvKmsKapiGetFunctionsTable &&
              p.mem_bar1 == (void *)nvg_display_mem_bar1 && p.mem_bar1_put == (void *)nvg_display_mem_bar1_put,
              "ABI 1: the three entry points");
        CHECK(nvgd_display_ptrs_fill(NULL) == 0, "NULL refused");
    }
    {   /* nvgDisplayMemRM: NVKMS's client and the memory's handle, for NVGAccelerator's NV04_DUP_OBJECT */
        struct NvKmsKapiDevice dev;
        struct NvKmsKapiMemory mem;
        struct nvgd_display_mem_rm a;
        memset(&dev, 0, sizeof(dev)); memset(&mem, 0, sizeof(mem)); memset(&a, 0, sizeof(a));
        dev.hRmClient = 0xc1d00001u; mem.hRmHandle = 0xcaf00042u;
        a.device = &dev; a.memory = &mem;
        CHECK(nvgd_display_mem_rm_fill(&a) == 1 && a.h_client == 0xc1d00001u && a.h_memory == 0xcaf00042u,
              "mem_rm: client and memory handles");
        a.h_client = a.h_memory = 0; a.memory = NULL;
        CHECK(nvgd_display_mem_rm_fill(&a) == 0 && a.h_client == 0 && nvgd_display_mem_rm_fill(NULL) == 0,
              "mem_rm: NULLs refused, nothing written");
        a.memory = &mem; mem.hRmHandle = 0;
        CHECK(nvgd_display_mem_rm_fill(&a) == 0, "mem_rm: a 0 handle is refused");
    }
}

/* nvg_display_mem_bar1 (nvgd_fb.c): the table's bookkeeping. The four KAPI calls it makes are replaced by these
 * doubles; nothing here stands for the RM or the GPU, and no address below is a real BAR1 address. */
static int map_calls, unmap_calls, gc6_inc, gc6_dec, map_fail, gc6_fail;
static void *last_unmapped;
static NvBool dbl_map(const struct NvKmsKapiDevice *d, const struct NvKmsKapiMemory *m, NvKmsKapiMappingType t,
                      void **addr)
{
    (void)d;
    map_calls++;
    if (map_fail || t != NVKMS_KAPI_MAPPING_TYPE_USER)
        return NV_FALSE;
    *addr = (void *)(NvUPtr)(0x10000000ull + ((NvU64)m->hRmHandle << 24));
    return NV_TRUE;
}
static void dbl_unmap(const struct NvKmsKapiDevice *d, const struct NvKmsKapiMemory *m, NvKmsKapiMappingType t,
                      const void *addr)
{
    (void)d; (void)m;
    if (t == NVKMS_KAPI_MAPPING_TYPE_USER)
        unmap_calls++;
    last_unmapped = (void *)addr;
}
static NvBool dbl_gc6_inc(const struct NvKmsKapiDevice *d) { (void)d; if (gc6_fail) return NV_FALSE; gc6_inc++; return NV_TRUE; }
static NvBool dbl_gc6_dec(const struct NvKmsKapiDevice *d) { (void)d; gc6_dec++; return NV_TRUE; }

static void test_bar1(void)
{
    static struct NvKmsKapiDevice dev;
    static struct NvKmsKapiMemory vid, sys, many[17];
    struct NvKmsKapiFunctionsTable dbl;
    struct nvgd_stats st;
    NvU64 phys = 0, len = 0, phys2 = 0;
    int i, ok;

    CHECK(nvg_display_mem_bar1(&dev, &vid, &phys, &len) == NV_FALSE, "BAR1 refused before the module starts");
    CHECK(nvgd_fb_init() == 0, "BAR1 table starts");
    memset(&dbl, 0, sizeof(dbl));
    dbl.mapMemory = dbl_map; dbl.unmapMemory = dbl_unmap;
    dbl.gc6BlockerRefCntInc = dbl_gc6_inc; dbl.gc6BlockerRefCntDec = dbl_gc6_dec;
    nvgd_fb_test_set_kapi(&dbl);

    vid.hRmHandle = 1; vid.size = 3840ull * 2160 * 4; vid.isVidmem = NV_TRUE;
    sys.hRmHandle = 2; sys.size = 4096; sys.isVidmem = NV_FALSE;
    CHECK(nvg_display_mem_bar1(NULL, &vid, &phys, &len) == NV_FALSE && nvg_display_mem_bar1(&dev, NULL, &phys, &len) ==
          NV_FALSE && nvg_display_mem_bar1(&dev, &vid, NULL, &len) == NV_FALSE, "BAR1 NULL arguments refused");
    CHECK(nvg_display_mem_bar1(&dev, &sys, &phys, &len) == NV_FALSE && map_calls == 0, "sysmem has no BAR1 range");
    dev.coherentGpuMemory = NV_TRUE;
    CHECK(nvg_display_mem_bar1(&dev, &vid, &phys, &len) == NV_FALSE && map_calls == 0,
          "coherent GPU: non-contiguous vidmem refused, as nvidia-drm");
    dev.coherentGpuMemory = NV_FALSE;

    CHECK(nvg_display_mem_bar1(&dev, &vid, &phys, &len) == NV_TRUE && phys == 0x11000000ull && len == vid.size,
          "vidmem: USER mapping address and the allocation size");
    CHECK(map_calls == 1 && gc6_inc == 1, "one mapping, GC6 blocker held");
    CHECK(nvg_display_mem_bar1(&dev, &vid, &phys2, &len) == NV_TRUE && phys2 == phys && map_calls == 1 && gc6_inc == 1,
          "a second call shares the mapping");
    nvgd_get_stats(&st);
    CHECK(st.bar1_live == 1, "stats: one live BAR1 mapping");
    nvg_display_mem_bar1_put(&dev, &vid);
    CHECK(unmap_calls == 0 && gc6_dec == 0, "first put keeps the mapping");
    nvg_display_mem_bar1_put(&dev, &vid);
    CHECK(unmap_calls == 1 && last_unmapped == (void *)(NvUPtr)phys && gc6_dec == 1, "last put unmaps, GC6 released");
    nvgd_get_stats(&st);
    CHECK(st.bar1_live == 0, "stats: none live");

    CHECK(nvg_display_mem_bar1(&dev, &vid, &phys, &len) == NV_TRUE, "map again");
    vid.hRmHandle = 3;   /* the same NvKmsKapiMemory freed and reallocated: not matched */
    CHECK(nvg_display_mem_bar1(&dev, &vid, &phys2, &len) == NV_TRUE && phys2 != phys && map_calls == 3,
          "a reused NvKmsKapiMemory gets its own mapping");
    nvg_display_mem_bar1_put(&dev, &vid);
    vid.hRmHandle = 1;
    nvg_display_mem_bar1_put(&dev, &vid);
    CHECK(unmap_calls == 3 && gc6_dec == 3, "both released");

    map_fail = 1;
    CHECK(nvg_display_mem_bar1(&dev, &vid, &phys, &len) == NV_FALSE && gc6_inc == 3, "RM refusal: nothing held");
    map_fail = 0; gc6_fail = 1;
    CHECK(nvg_display_mem_bar1(&dev, &vid, &phys, &len) == NV_FALSE && unmap_calls == 4,
          "GC6 blocker refused: the mapping is undone");
    gc6_fail = 0;
    nvgd_get_stats(&st);
    CHECK(st.bar1_live == 0, "stats: none live after refusals");

    for (i = 0, ok = 0; i < 17; i++) {
        many[i].hRmHandle = 0x10 + i; many[i].size = 4096; many[i].isVidmem = NV_TRUE;
        ok += nvg_display_mem_bar1(&dev, &many[i], &phys, &len) == NV_TRUE;
    }
    CHECK(ok == 17, "17 live mappings: the table grows (T15, no fixed cap of 16)");
    for (i = 0; i < 17; i++)
        nvg_display_mem_bar1_put(&dev, &many[i]);
    log_reset();
    nvg_display_mem_bar1_put(&dev, &many[16]);  /* already put */
    CHECK(strstr(nvxnu_host_log, "put without a mapping") != NULL, "put of an unknown memory is logged");

    CHECK(nvg_display_mem_bar1(&dev, &vid, &phys, &len) == NV_TRUE, "map, then stop without put");
    log_reset();
    nvgd_fb_fini();
    CHECK(strstr(nvxnu_host_log, "mapping never put") != NULL, "a missing put is reported at stop");
    CHECK(nvg_display_mem_bar1(&dev, &vid, &phys, &len) == NV_FALSE, "BAR1 refused after the module stops");
}

/* D-D14 console client (nvgd_console.c): the order of its KAPI calls and its states. The four KAPI calls are
 * replaced by these doubles; nothing here stands for the RM, the GPU or NVKMS's console restore. */
static char con_calls[64];
static int con_n, con_alloc_fail_gpu, con_grab_fail_gpu, con_frees;
static struct NvKmsKapiDevice con_devs[4];
static int con_ndev;
static void con_mark(char c) { if (con_n < 63) con_calls[con_n++] = c; }
static struct NvKmsKapiDevice *dbl_alloc(const struct NvKmsKapiAllocateDeviceParams *p)
{
    con_mark('a');
    if ((int)p->gpuId == con_alloc_fail_gpu || p->eventCallback == NULL || con_ndev == 4)
        return NULL;
    con_devs[con_ndev].gpuId = p->gpuId;
    return &con_devs[con_ndev++];
}
static void dbl_free(struct NvKmsKapiDevice *d) { (void)d; con_mark('f'); con_frees++; }
static NvBool dbl_grab(struct NvKmsKapiDevice *d) { con_mark('g'); return (int)d->gpuId != con_grab_fail_gpu; }
static void dbl_release(struct NvKmsKapiDevice *d) { (void)d; con_mark('r'); }
/* report queries: one connector, two displays, the first connected with a preferred 2560x1440 at index 1 */
static NvBool dbl_res(struct NvKmsKapiDevice *d, struct NvKmsKapiDeviceResourcesInfo *ri)
{
    (void)d; con_mark('i');
    ri->numHeads = 4; ri->numConnectors = 1; ri->connectorHandles[0] = 0x11;
    ri->vtFbBaseAddress = 0x840000000ull; ri->vtFbSize = 1920ull * 1080 * 4;
    return NV_TRUE;
}
static NvBool dbl_conn(struct NvKmsKapiDevice *d, NvKmsKapiConnector h, struct NvKmsKapiConnectorInfo *ci)
{ (void)d; ci->handle = h; ci->physicalIndex = 2; return NV_TRUE; }
static NvBool dbl_dpys(struct NvKmsKapiDevice *d, NvU32 *n, NvKmsKapiDisplay *h)
{ (void)d; if (*n < 2) return NV_FALSE; *n = 2; h[0] = 0x21; h[1] = 0x22; return NV_TRUE; }
static NvBool dbl_sdi(struct NvKmsKapiDevice *d, NvKmsKapiDisplay h, struct NvKmsKapiStaticDisplayInfo *si)
{ (void)d; si->handle = h; si->connectorHandle = 0x11; si->headMask = 0xf; return NV_TRUE; }
static NvBool dbl_ddi(struct NvKmsKapiDevice *d, struct NvKmsKapiDynamicDisplayParams *p)
{ (void)d; p->connected = p->handle == 0x21; p->edid.bufferSize = p->connected ? 256 : 0; return NV_TRUE; }
static int dbl_mode(struct NvKmsKapiDevice *d, NvKmsKapiDisplay h, NvU32 i, struct NvKmsKapiDisplayMode *m,
                    NvBool *valid, NvBool *pref)
{
    (void)d; (void)h;
    if (i > 2) return 0;
    m->timings.hVisible = i == 1 ? 2560 : 1920; m->timings.vVisible = i == 1 ? 1440 : 1080;
    m->timings.refreshRate = 59951; *valid = NV_TRUE; *pref = i == 1;
    return i < 2;
}

static void test_console(void)
{
    struct NvKmsKapiFunctionsTable dbl;

    CHECK(nvgd_console_start(0x100) == NVGD_CONSOLE_OFF, "console off before the module starts");
    CHECK(nvgd_console_init() == 0, "console client starts");
    memset(&dbl, 0, sizeof(dbl));
    dbl.allocateDevice = dbl_alloc; dbl.freeDevice = dbl_free;
    dbl.grabOwnership = dbl_grab; dbl.releaseOwnership = dbl_release;
    dbl.getDeviceResourcesInfo = dbl_res; dbl.getConnectorInfo = dbl_conn; dbl.getDisplays = dbl_dpys;
    dbl.getStaticDisplayInfo = dbl_sdi; dbl.getDynamicDisplayInfo = dbl_ddi; dbl.getDisplayMode = dbl_mode;
    nvgd_console_test_set_kapi(&dbl);
    log_reset();
    con_alloc_fail_gpu = 0x200; con_grab_fail_gpu = 0x300;

    CHECK(nvgd_console_start(0x100) == NVGD_CONSOLE_PENDING, "GPU 0x100: queued");
    nvgd_console_test_flush();
    CHECK(nvgd_console_state(0x100) == NVGD_CONSOLE_RESTORED && con_n == 4 && memcmp(con_calls, "agri", 4) == 0,
          "allocateDevice, grabOwnership, releaseOwnership, then the read-only report, on the console thread");
    CHECK(strstr(nvxnu_host_log, "vtFb base 0x840000000 size 8294400") != NULL &&
          strstr(nvxnu_host_log, "connector 0x11 physical 2") != NULL &&
          strstr(nvxnu_host_log, "display 0x21 connector 0x11 heads 0xf connected 1 edid 256 B") != NULL &&
          strstr(nvxnu_host_log, "display 0x22 connector 0x11 heads 0xf connected 0 edid 0 B") != NULL &&
          strstr(nvxnu_host_log, "display 0x21 preferred mode 2560x1440 @ 59951 mHz (index 1)") != NULL,
          "report: console surface, connectors, displays, EDID and preferred mode");
    CHECK(nvgd_console_start(0x100) == NVGD_CONSOLE_RESTORED && con_n == 4, "a second nub start does nothing");
    CHECK(nvgd_console_start(0x200) == NVGD_CONSOLE_PENDING, "GPU 0x200: queued");
    nvgd_console_test_flush();
    CHECK(nvgd_console_state(0x200) == NVGD_CONSOLE_FAILED && con_n == 5, "allocateDevice failure: no grab");
    log_reset();
    CHECK(nvgd_console_start(0x300) == NVGD_CONSOLE_PENDING, "GPU 0x300: queued");
    nvgd_console_test_flush();
    CHECK(nvgd_console_state(0x300) == NVGD_CONSOLE_FAILED && con_n == 8 &&
          con_calls[6] == 'g' && con_calls[7] == 'f',
          "grabOwnership failure: no release, allocated device freed");
    CHECK(strstr(nvxnu_host_log, "grabOwnership failed") != NULL, "the failing step is logged");
    CHECK(nvgd_console_state(0x999) == NVGD_CONSOLE_OFF, "unknown GPU: off");
    nvgd_console_fini();
    CHECK(con_frees == 2, "stop frees the two devices it allocated");
    CHECK(nvgd_console_start(0x100) == NVGD_CONSOLE_OFF, "console off after the module stops");
}

/* D-D15: the log ring behind the nub's nvg-log property */
static char ringbuf[40000];
static void test_log_ring(void)
{
    char small[16];
    int i;

    CHECK(nvgd_log_copy(ringbuf, sizeof(ringbuf)) == 0 && ringbuf[0] == 0, "ring empty before init");
    nvgd_log_init();
    nvkms_log(NVKMS_LOG_LEVEL_ERROR, "GPU:0: ", "first line");
    CHECK(nvgd_log_copy(ringbuf, sizeof(ringbuf)) > 0 &&
          strcmp(ringbuf, "nvidia-modeset: ERROR: GPU:0: first line\n") == 0, "a logged line is in the ring, as printed");
    for (i = 0; i < 2000; i++)
        nvkms_log(NVKMS_LOG_LEVEL_INFO, "", "filler line to wrap the ring");
    nvkms_log(NVKMS_LOG_LEVEL_INFO, "", "last line");
    CHECK(nvgd_log_copy(ringbuf, sizeof(ringbuf)) == 32768 && strstr(ringbuf, "first line") == NULL &&
          strstr(ringbuf, "last line\n") != NULL && ringbuf[32768] == 0, "full ring keeps the newest 32 KiB");
    CHECK(nvgd_log_copy(small, sizeof(small)) == 15 && strcmp(small, "set: last line\n") == 0,
          "a short buffer gets the newest bytes");
    nvgd_log_fini();
    CHECK(nvgd_log_copy(small, sizeof(small)) == 0, "ring gone after fini");
}

int main(void)
{
    test_queue();
    test_timers();
    test_module_start();
    test_bar1();
    test_console();
    test_log_ring();
    printf("NVGD host: %d passed, %d failed\n", pass, fail);
    return fail != 0;
}
