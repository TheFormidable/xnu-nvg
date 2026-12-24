/*
 * D-K14 for K0f's third slice: RMT connections (src/nvxnu_rmt.c) against nvidia_open/close/ioctl in kernel-open
 * (observed, not copied). The rm_* functions here are test-only recorders, as in test_device.c: they note the call
 * and return what the test asks; nothing simulates a GPU or the RM.
 */
#include "os-interface.h"
#include "nv.h"
#include "nv-ioctl.h"
#include "nv-ioctl-numbers.h"
#include "nv-ioctl-numa.h"
#include "nvxnu_internal.h"
#include "nvxnu_state.h"
#include "nvxnu_glue.h"
#include "nv_escape.h"
#include "nvos.h"
#include "nvg_rm_ptrs.h"
#include "nvUnixVersion.h"
#include <stdio.h>
#include <string.h>

extern int nvxnu_host_superuser, nvxnu_host_mem_live;

static char rtrace[1024];
static NvU32 rm_known = 0x2a;          /* the one escape the RM's table "knows" in these tests */
static NvU32 rm_known_size = 16;
static NvS32 ioctl_seen_fd = -1;
static int ext_clients;
static NV_STATUS version_answer = NV_OK;

static void rrec(const char *n)
{
    if (strlen(rtrace) + strlen(n) + 2 < sizeof(rtrace)) {
        strcat(rtrace, n);
        strcat(rtrace, " ");
    }
}

void NV_API_CALL rm_cleanup_file_private(nvidia_stack_t *sp, nv_state_t *nv, nv_file_private_t *f)
{ (void)sp; (void)nv; (void)f; rrec("cleanup"); }
static NvU32 next_client = 0xc1d00001;
static NV_STATUS alloc_answer = NV_OK;

NV_STATUS NV_API_CALL rm_validate_ioctls(nvidia_stack_t *sp, NvU32 cmd, NvU32 size)
{
    (void)sp;
    /* the RM's own table knows these with their exact sizes (escape.c) */
    if (cmd == NV_ESC_RM_ALLOC)
        return (size == sizeof(NVOS21_PARAMETERS) || size == sizeof(NVOS64_PARAMETERS)) ? NV_OK : NV_ERR_INVALID_ARGUMENT;
    if (cmd == NV_ESC_RM_FREE)
        return size == sizeof(NVOS00_PARAMETERS) ? NV_OK : NV_ERR_INVALID_ARGUMENT;
    if (cmd != rm_known)
        return NV_ERR_INVALID_COMMAND;
    return size == rm_known_size ? NV_OK : NV_ERR_INVALID_ARGUMENT;
}
NV_STATUS NV_API_CALL rm_ioctl(nvidia_stack_t *sp, nv_state_t *nv, nv_file_private_t *nvfp, NvU32 cmd, void *arg, NvU32 size)
{
    void *op;
    nv_file_private_t *found;
    (void)sp; (void)nv; (void)arg; (void)size;
    rrec("rm_ioctl");
    /* the RM resolves its own connection by index, as Linux's fd */
    found = nv_get_file_private(nvxnu_file_of(nvfp)->id, &op);
    ioctl_seen_fd = (found == nvfp) ? nvxnu_file_of(nvfp)->id : -2;
    if (found != NULL)
        nv_put_file_private(op);
    if (cmd == NV_ESC_RM_ALLOC) {  /* records the answer escape.c writes back: a new client names itself */
        NVOS21_PARAMETERS *p = arg;
        NvBool root = p->hClass == NV01_ROOT || p->hClass == NV01_ROOT_NON_PRIV || p->hClass == NV01_ROOT_CLIENT;

        if (alloc_answer == NV_OK && root)
            p->hObjectNew = next_client++;
        if (size == sizeof(NVOS64_PARAMETERS))
            ((NVOS64_PARAMETERS *)arg)->status = alloc_answer;
        else
            p->status = alloc_answer;
        return NV_OK;  /* the escape ran; its status is in the parameters */
    }
    if (cmd == NV_ESC_RM_FREE) {
        ((NVOS00_PARAMETERS *)arg)->status = NV_OK;
        return NV_OK;
    }
    return cmd == rm_known ? NV_OK : NV_ERR_INVALID_ARGUMENT;
}
NV_STATUS NV_API_CALL rm_perform_version_check(nvidia_stack_t *sp, void *arg, NvU32 size)
{ (void)sp; (void)arg; (void)size; rrec("version"); return version_answer; }
NV_STATUS NV_API_CALL rm_get_gpu_numa_info(nvidia_stack_t *sp, nv_state_t *nv, nv_ioctl_numa_info_t *p)
{ (void)sp; (void)nv; (void)p; rrec("numa_info"); return NV_OK; }
NV_STATUS NV_API_CALL rm_gpu_numa_offline(nvidia_stack_t *sp, nv_state_t *nv) { (void)sp; (void)nv; rrec("numa_off"); return NV_OK; }
NV_STATUS NV_API_CALL rm_gpu_numa_online(nvidia_stack_t *sp, nv_state_t *nv) { (void)sp; (void)nv; rrec("numa_on"); return NV_OK; }
NV_STATUS NV_API_CALL rm_set_external_kernel_client_count(nvidia_stack_t *sp, nv_state_t *nv, NvBool inc)
{ (void)sp; (void)nv; ext_clients += inc ? 1 : -1; return NV_OK; }
NvBool NV_API_CALL rm_get_device_remove_flag(nvidia_stack_t *sp, NvU32 gpu_id) { (void)sp; (void)gpu_id; return NV_FALSE; }

int nvxnu_test_ext_clients(void);
int nvxnu_test_ext_clients(void) { return ext_clients; }

static struct { int conn; void *task; unsigned int n; unsigned int c0; } closed[4];
static int nclosed;
static void hook(void *ctx, const struct nvg_rm_conn_closed *ev)
{
    if (ctx == (void *)&nclosed && nclosed < 4) {
        closed[nclosed].conn = ev->conn;
        closed[nclosed].task = ev->task;
        closed[nclosed].n = ev->nclients;
        closed[nclosed].c0 = ev->nclients ? ev->clients[0] : 0;
        nclosed++;
    }
}
static void hook2(void *ctx, const struct nvg_rm_conn_closed *ev) { (void)ctx; (void)ev; }

#define R_CHECK(cond, what) do { if (cond) (*pass)++; else { (*fail)++; printf("FAIL %s:%d %s\n", __FILE__, __LINE__, what); } } while (0)

/* device: a GPU the caller probed (FORCE_OFF init-on-probe, so the first open starts it) */
void nvxnu_test_rmt(int *pass, int *fail, void *device)
{
    nvxnu_gpu_t *g = device, *ctl = nvxnu_ctl_gpu();
    void *c1, *c2, *d1;
    int err = 0;
    NvU8 buf[64];
    nv_ioctl_card_info_t ci[2];
    nv_ioctl_wait_open_complete_t woc;
    nv_ioctl_sys_params_t sp;
    nv_ioctl_numa_info_t ni;
    nv_ioctl_set_numa_status_t ns;
    nv_ioctl_export_to_dma_buf_fd_t *ex;
    NvU32 ids[2];
    static NvU32 regs[0x200];

    g->nv.gpu_id = 0x100;

    /* control connections: the first sets INITIALIZED|CONTROL, the last clears INITIALIZED */
    c1 = nvxnu_rmt_open(NULL, &err);
    c2 = nvxnu_rmt_open(NULL, &err);
    R_CHECK(c1 != NULL && c2 != NULL && err == 0, "two control connections");
    R_CHECK((ctl->nv.flags & (NV_FLAG_INITIALIZED | NV_FLAG_CONTROL)) == (NV_FLAG_INITIALIZED | NV_FLAG_CONTROL) &&
            ctl->usage_count == 2, "control device marked");
    R_CHECK(nvxnu_rmt_index(c1) > 0 && nvxnu_rmt_index(c2) > 0 && nvxnu_rmt_index(c1) != nvxnu_rmt_index(c2),
            "distinct connection indexes");

    /* validation: the RM table first, then the OS escapes with exact sizes; unknown escapes are refused */
    rtrace[0] = '\0';
    R_CHECK(nvxnu_rmt_ioctl(c1, rm_known, buf, rm_known_size) == 0, "RM escape reaches rm_ioctl");
    R_CHECK(strcmp(rtrace, "rm_ioctl ") == 0 && ioctl_seen_fd == nvxnu_rmt_index(c1), "the RM finds its connection");
    R_CHECK(nvxnu_rmt_ioctl(c1, rm_known, buf, 8) == -NVXNU_EINVAL, "RM escape with the wrong size");
    R_CHECK(nvxnu_rmt_ioctl(c1, 0x99, buf, 4) == -NVXNU_EINVAL, "unknown escape");
    R_CHECK(nvxnu_rmt_ioctl(c1, NV_ESC_IOCTL_XFER_CMD, buf, sizeof(nv_ioctl_xfer_t)) == -NVXNU_EINVAL,
            "XFER is not followed");
    R_CHECK(nvxnu_rmt_ioctl(c1, rm_known, buf, NVXNU_RMT_MAX_ARG + 1) == -NVXNU_EINVAL, "over the size limit");
    memset(&woc, 0x55, sizeof(woc));
    R_CHECK(nvxnu_rmt_ioctl(c1, NV_ESC_WAIT_OPEN_COMPLETE, &woc, sizeof(woc)) == 0 && woc.rc == 0 &&
            woc.adapterStatus == NV_OK, "opens are complete");

    /* control-only escapes */
    R_CHECK(nvxnu_rmt_ioctl(c1, NV_ESC_CHECK_VERSION_STR, buf, sizeof(nv_ioctl_rm_api_version_t)) == 0,
            "version check");
    version_answer = NV_ERR_GENERIC;
    R_CHECK(nvxnu_rmt_ioctl(c1, NV_ESC_CHECK_VERSION_STR, buf, sizeof(nv_ioctl_rm_api_version_t)) == -NVXNU_EINVAL,
            "version mismatch");
    version_answer = NV_OK;
    R_CHECK(nvxnu_rmt_ioctl(c1, NV_ESC_CARD_INFO, ci, sizeof(ci)) == 0 && ci[0].valid && !ci[1].valid &&
            ci[0].gpu_id == 0x100 && ci[0].pci_info.device_id == 0x2d83 && ci[0].fb_size == (8ull << 30),
            "card info lists the GPU");
    R_CHECK(nvxnu_rmt_ioctl(c1, NV_ESC_CARD_INFO, ci, sizeof(ci) + 1) == -NVXNU_EINVAL, "card info: element size");
    sp.memblock_size = 1u << 27;
    R_CHECK(nvxnu_rmt_ioctl(c1, NV_ESC_SYS_PARAMS, &sp, sizeof(sp)) == 0, "sys params set once");
    sp.memblock_size = 1u << 28;
    R_CHECK(nvxnu_rmt_ioctl(c1, NV_ESC_SYS_PARAMS, &sp, sizeof(sp)) == -NVXNU_EBUSY, "then fixed");

    /* attach: opens the GPU (its first open starts it) and counts an external client until close */
    ids[0] = 0x100; ids[1] = 0;
    R_CHECK(nvxnu_rmt_ioctl(c2, NV_ESC_ATTACH_GPUS_TO_FD, ids, sizeof(ids)) == 0 && g->usage_count == 1 &&
            ext_clients == 1 && (g->nv.flags & NV_FLAG_INITIALIZED), "attach opens the GPU");
    R_CHECK(nvxnu_rmt_ioctl(c2, NV_ESC_ATTACH_GPUS_TO_FD, ids, sizeof(ids)) == -NVXNU_EINVAL, "attach only once");
    ids[0] = 0x777;
    R_CHECK(nvxnu_rmt_ioctl(c1, NV_ESC_ATTACH_GPUS_TO_FD, ids, sizeof(ids)) == -NVXNU_EINVAL, "unknown GPU id");

    /* a GPU connection: device-only escapes */
    d1 = nvxnu_rmt_open(g, &err);
    R_CHECK(d1 != NULL && g->usage_count == 2, "GPU connection opens the device");
    R_CHECK(nvxnu_rmt_ioctl(d1, NV_ESC_CARD_INFO, ci, sizeof(ci)) == -NVXNU_EINVAL, "card info is control-only");
    R_CHECK(nvxnu_rmt_ioctl(c1, NV_ESC_NUMA_INFO, &ni, sizeof(ni)) == -NVXNU_EINVAL, "NUMA info is device-only");
    g->nv.regs->map = NULL;
    R_CHECK(nvxnu_rmt_ioctl(d1, NV_ESC_QUERY_DEVICE_INTR, buf, sizeof(nv_ioctl_query_device_intr_t)) == -NVXNU_EINVAL,
            "no register mapping yet");
    regs[NV_RM_DEVICE_INTR_ADDRESS >> 2] = 0xabcd;
    g->nv.regs->map = regs;
    {
        nv_ioctl_query_device_intr_t qi;
        R_CHECK(nvxnu_rmt_ioctl(d1, NV_ESC_QUERY_DEVICE_INTR, &qi, sizeof(qi)) == 0 && qi.intrStatus == 0xabcd &&
                qi.status == NV_OK, "interrupt register read");
    }
    g->nv.regs->map = NULL;
    memset(&ni, 0x55, sizeof(ni));
    R_CHECK(nvxnu_rmt_ioctl(d1, NV_ESC_NUMA_INFO, &ni, sizeof(ni)) == 0 && ni.status == NV_IOCTL_NUMA_STATUS_DISABLED &&
            ni.use_auto_online == NV_FALSE && ni.memblock_size == (1u << 27), "NUMA disabled");
    ns.status = NV_IOCTL_NUMA_STATUS_ONLINE;
    nvxnu_host_superuser = 0;
    R_CHECK(nvxnu_rmt_ioctl(d1, NV_ESC_SET_NUMA_STATUS, &ns, sizeof(ns)) == -NVXNU_EACCES, "NUMA status needs root");
    nvxnu_host_superuser = 1;
    R_CHECK(nvxnu_rmt_ioctl(d1, NV_ESC_SET_NUMA_STATUS, &ns, sizeof(ns)) == -NVXNU_EINVAL, "no NUMA node to bring online");
    ns.status = NV_IOCTL_NUMA_STATUS_OFFLINE_IN_PROGRESS;
    R_CHECK(nvxnu_rmt_ioctl(d1, NV_ESC_SET_NUMA_STATUS, &ns, sizeof(ns)) == -NVXNU_EBUSY, "offline needs a sole user");
    ns.status = NV_IOCTL_NUMA_STATUS_DISABLED;
    R_CHECK(nvxnu_rmt_ioctl(d1, NV_ESC_SET_NUMA_STATUS, &ns, sizeof(ns)) == 0, "already disabled");
    nvxnu_host_superuser = 0;
    if (os_alloc_mem((void **)&ex, sizeof(*ex)) == NV_OK) {
        memset(ex, 0, sizeof(*ex));
        R_CHECK(nvxnu_rmt_ioctl(d1, NV_ESC_EXPORT_TO_DMABUF_FD, ex, sizeof(*ex)) == 0 &&
                ex->status == NV_ERR_NOT_SUPPORTED, "no dma-buf export");
        os_free_mem(ex);
    }

    /* R5: the latest mapping context the RM put on the connection (nvidia_mmap_helper) */
    {
        nv_alloc_mapping_list_node_t *node;
        MemoryRange r[2];
        struct nvxnu_map *m;
        NvU64 pte[4];
        void *at = NULL, *piece;
        NvU64 piece_off = 0;
        int live, piece_cache = 0;

        m = nvxnu_rmt_map_get(d1, 0x2000, &err);
        R_CHECK(m == NULL && err == -NVXNU_EINVAL, "no mapping context: refused");
        os_alloc_mem((void **)&node, sizeof(*node));
        memset(node, 0, sizeof(*node));
        r[0].start = 0x4000000000ull; r[0].size = 0x1000;
        r[1].start = 0x4000100000ull; r[1].size = 0x2000;
        node->context.memArea.pRanges = r;
        node->context.memArea.numRanges = 2;
        node->context.prot = NV_PROTECT_READ_WRITE;
        node->context.caching = NV_MEMORY_WRITECOMBINED;
        nvxnu_file_of(d1)->file_mapping_list = node;  /* what the RM's map escape leaves */
        m = nvxnu_rmt_map_get(d1, 0x2000, &err);
        R_CHECK(m == NULL && err == -NVXNU_ENXIO, "BAR mapping: the size must match");
        m = nvxnu_rmt_map_get(d1, 0x1800, &err);
        R_CHECK(m == NULL && err == -NVXNU_EINVAL, "page-rounded lengths only");
        m = nvxnu_rmt_map_get(d1, 0x3000, &err);
        R_CHECK(m != NULL && m->count == 2 && m->ranges[1].phys == 0x4000100000ull && m->ranges[1].size == 0x2000 &&
                m->cache == NVXNU_CACHE_WC && m->read_only == 0 && g->all_mappings_revoked == NV_FALSE,
                "BAR ranges, write-combined, writable");
        nvxnu_rmt_map_put(m);
        g->safe_to_mmap = NV_FALSE;
        m = nvxnu_rmt_map_get(d1, 0x3000, &err);
        R_CHECK(m == NULL && err == -NVXNU_EAGAIN, "not while mappings are unsafe");
        g->safe_to_mmap = NV_TRUE;
        nvxnu_file_of(d1)->file_mapping_list = NULL;
        os_free_mem(node);

        /* control connection: an allocation's pages, held until the process unmaps them */
        live = nvxnu_host_mem_live;
        R_CHECK(nv_alloc_pages(&g->nv, 4, 4096, NV_TRUE, NV_MEMORY_CACHED, NV_FALSE, NV_FALSE, -1, pte, &at) == NV_OK,
                "an allocation to map");
        os_alloc_mem((void **)&node, sizeof(*node));
        memset(node, 0, sizeof(*node));
        node->context.alloc = at;
        node->context.page_index = 1;
        node->context.prot = NV_PROTECT_READABLE;
        nvxnu_file_of(c1)->file_mapping_list = node;
        m = nvxnu_rmt_map_get(c1, 0x4000, &err);
        R_CHECK(m == NULL && err == -NVXNU_ERANGE, "past the allocation's end");
        m = nvxnu_rmt_map_get(c1, 0x3000, &err);
        piece = nvxnu_alloc_memory(at, 1, 3, &piece_off, &piece_cache);
        R_CHECK(piece != NULL && piece_off == 0x1000 && piece_cache == NVXNU_CACHE_WB &&
                nvxnu_alloc_memory(at, 1, 4, &piece_off, &piece_cache) == NULL, "the allocation's one piece, in range only");
        R_CHECK(m != NULL && m->mem == piece && m->mem_offset == 0x1000 && m->count == 0 &&
                m->ranges == NULL && m->cache == NVXNU_CACHE_WB && m->read_only == 1,
                "one piece: its own memory from page 1, no ranges, read-only");
        R_CHECK(nvxnu_rmt_map_ranges(m, 0x3000) == 0 && m->mem == NULL && m->count == 1 &&
                m->ranges[0].phys == pte[0] + 0x1000 && m->ranges[0].size == 0x3000 && m->cache == NVXNU_CACHE_WB,
                "fallback: contiguous pages as one range");
        R_CHECK(nvxnu_rmt_map_ranges(m, 0x3000) == -NVXNU_EINVAL, "fallback only once, from the memory");
        nv_free_pages(&g->nv, 4, NV_TRUE, NV_MEMORY_CACHED, at);  /* the RM frees while the process still maps it */
        R_CHECK(nvxnu_host_mem_live == live + 1, "kept while mapped");
        nvxnu_rmt_map_put(m);
        R_CHECK(nvxnu_host_mem_live == live, "freed with the mapping");

        /* 4 KiB pages in one discontiguous run (Vulkan host-visible memory): one piece, any size, write-combined */
        {
            NvU64 many[8];
            R_CHECK(nv_alloc_pages(&g->nv, 8, 4096, NV_FALSE, NV_MEMORY_WRITECOMBINED, NV_FALSE, NV_FALSE, -1, many, &at) ==
                        NV_OK, "a discontiguous allocation");
            node->context.alloc = at;
            node->context.page_index = 0;
            node->context.prot = NV_PROTECT_READ_WRITE;
            m = nvxnu_rmt_map_get(c1, 0x8000, &err);
            piece = nvxnu_alloc_memory(at, 0, 8, &piece_off, &piece_cache);
            R_CHECK(m != NULL && piece != NULL && m->mem == piece && m->mem_offset == 0 &&
                    m->cache == NVXNU_CACHE_WC && m->read_only == 0, "discontiguous 4 KiB pages: its own memory");
            nvxnu_rmt_map_put(m);
            m = nvxnu_rmt_map_get(c1, 0x9000, &err);
            R_CHECK(m == NULL && err == -NVXNU_ERANGE, "discontiguous: past the end");
            nv_free_pages(&g->nv, 8, NV_FALSE, NV_MEMORY_WRITECOMBINED, at);
        }

        /* 64 KiB pages, each its own piece: ranges, as before */
        {
            NvU64 big[32];
            R_CHECK(nv_alloc_pages(&g->nv, 32, 65536, NV_FALSE, NV_MEMORY_CACHED, NV_FALSE, NV_FALSE, -1, big, &at) == NV_OK,
                    "an allocation of two 64 KiB pages");
            node->context.alloc = at;
            node->context.page_index = 0;
            m = nvxnu_rmt_map_get(c1, 0x20000, &err);
            R_CHECK(m != NULL && m->mem == NULL && m->count >= 1 && m->count <= 2 && m->ranges[0].phys == big[0] &&
                    nvxnu_alloc_memory(at, 0, 32, &piece_off, &piece_cache) == NULL, "several pieces: physical ranges");
            R_CHECK(nvxnu_rmt_map_ranges(m, 0x20000) == -NVXNU_EINVAL, "no fallback without a memory");
            nvxnu_rmt_map_put(m);
            nv_free_pages(&g->nv, 32, NV_FALSE, NV_MEMORY_CACHED, at);
        }
        R_CHECK(nvxnu_host_mem_live == live, "every piece freed");
        nvxnu_file_of(c1)->file_mapping_list = NULL;
        os_free_mem(node);
    }

    /* NVGAccelerator's table (nvg_rm_ptrs.h): ownership of RM clients and connections, and the close hook */
    {
        struct nvg_rm_ptrs t;
        NVOS21_PARAMETERS a21;
        NVOS64_PARAMETERS a64;
        NVOS00_PARAMETERS fr;
        void *task = NULL;
        unsigned int pid = 0, i;
        int conn = 0;
        NvU32 first, second;

        memset(&t, 0, sizeof(t));
        t.abi = 2; t.size = sizeof(t);
        R_CHECK(nvxnu_rmt_ptrs_fill(&t) == -NVXNU_EINVAL, "table: another ABI is refused");
        t.abi = NVG_RM_PTRS_ABI; t.size = __builtin_offsetof(struct nvg_rm_ptrs, pm_enter) - 8;
        R_CHECK(nvxnu_rmt_ptrs_fill(&t) == -NVXNU_ERANGE, "table: too small is refused");
        t.size = __builtin_offsetof(struct nvg_rm_ptrs, pm_enter);
        R_CHECK(nvxnu_rmt_ptrs_fill(&t) == 0 && t.size == __builtin_offsetof(struct nvg_rm_ptrs, pm_enter) &&
                t.pm_enter == NULL && t.set_close_hook != NULL, "table: ABI 1's first size, nothing past it");
        t.size = sizeof(t);
        R_CHECK(nvxnu_rmt_ptrs_fill(&t) == 0 && t.abi == NVG_RM_PTRS_ABI && t.size == sizeof(t) &&
                t.version != NULL && strcmp(t.version, NV_VERSION_STRING) == 0 && t.get_rm_ops != NULL &&
                t.client_owner != NULL && t.conn_owner != NULL && t.set_close_hook != NULL && t.pm_leave != NULL &&
                t.pm_epoch != NULL, "table filled");
        R_CHECK(t.pm_enter(0) == 1, "sleep gate open");
        t.pm_leave();

        nvxnu_rmt_set_owner(c1, (void *)0x1111);
        nvxnu_rmt_set_owner(c2, (void *)0x2222);
        R_CHECK(t.conn_owner(nvxnu_rmt_index(c1), &task, &pid) == 0 && task == (void *)0x1111 &&
                pid == nvxnu_file_of(c1)->pid, "connection owner");
        R_CHECK(t.conn_owner(0x7ffffff0, &task, &pid) == -NVXNU_ENOENT, "unknown connection");

        memset(&a21, 0, sizeof(a21));
        a21.hClass = NV01_ROOT;
        first = next_client;
        R_CHECK(nvxnu_rmt_ioctl(c1, NV_ESC_RM_ALLOC, &a21, sizeof(a21)) == 0 && a21.hObjectNew == first, "root alloc");
        memset(&a64, 0, sizeof(a64));
        a64.hClass = NV01_ROOT_CLIENT;
        second = next_client;
        R_CHECK(nvxnu_rmt_ioctl(c1, NV_ESC_RM_ALLOC, &a64, sizeof(a64)) == 0 && a64.hObjectNew == second,
                "root alloc (NVOS64)");
        task = NULL;
        R_CHECK(t.client_owner(first, &conn, &task, &pid) == 0 && conn == nvxnu_rmt_index(c1) &&
                task == (void *)0x1111, "client owner");
        R_CHECK(t.client_owner(second, &conn, &task, &pid) == 0 && conn == nvxnu_rmt_index(c1), "NVOS64 client owner");
        memset(&a21, 0, sizeof(a21));
        a21.hRoot = first; a21.hObjectParent = first; a21.hObjectNew = 0xbeef0001; a21.hClass = 0x80;
        R_CHECK(nvxnu_rmt_ioctl(c1, NV_ESC_RM_ALLOC, &a21, sizeof(a21)) == 0 &&
                t.client_owner(0xbeef0001, &conn, &task, &pid) == -NVXNU_ENOENT, "a device object is no client");
        memset(&a21, 0, sizeof(a21));
        a21.hClass = NV01_ROOT;
        alloc_answer = NV_ERR_INSUFFICIENT_RESOURCES;
        a21.hObjectNew = 0xdead0001;
        R_CHECK(nvxnu_rmt_ioctl(c1, NV_ESC_RM_ALLOC, &a21, sizeof(a21)) == 0 &&
                t.client_owner(0xdead0001, &conn, &task, &pid) == -NVXNU_ENOENT, "a failed alloc is not tracked");
        alloc_answer = NV_OK;
        memset(&fr, 0, sizeof(fr));
        fr.hRoot = second; fr.hObjectParent = second; fr.hObjectOld = 0xbeef0001;
        R_CHECK(nvxnu_rmt_ioctl(c1, NV_ESC_RM_FREE, &fr, sizeof(fr)) == 0 &&
                t.client_owner(second, &conn, &task, &pid) == 0, "freeing an object keeps its client");
        fr.hObjectOld = second;
        R_CHECK(nvxnu_rmt_ioctl(c1, NV_ESC_RM_FREE, &fr, sizeof(fr)) == 0 &&
                t.client_owner(second, &conn, &task, &pid) == -NVXNU_ENOENT, "freeing the client forgets it");

        for (i = 0; i <= NVG_RM_MAX_TRACKED_CLIENTS; i++) {
            memset(&a21, 0, sizeof(a21));
            a21.hClass = NV01_ROOT_NON_PRIV;
            (void)nvxnu_rmt_ioctl(c2, NV_ESC_RM_ALLOC, &a21, sizeof(a21));
        }
        R_CHECK(t.client_owner(a21.hObjectNew, &conn, &task, &pid) == -NVXNU_E2BIG &&
                t.client_owner(first, &conn, &task, &pid) == 0, "past the table: -E2BIG, not a wrong 'not found'");

        R_CHECK(t.set_close_hook(hook, &nclosed) == 0 && t.set_close_hook(hook2, NULL) == -NVXNU_EBUSY,
                "one close hook");
        /* closes: the RM cleans the connection; the last GPU close stops it; attached GPUs are put back */
        nclosed = 0;
        rtrace[0] = '\0';
        nvxnu_rmt_close(d1);
        R_CHECK(nclosed == 1 && closed[0].conn > 0 && closed[0].n == 0, "hook on a GPU connection's close");
        R_CHECK(strcmp(rtrace, "cleanup ") == 0 && g->usage_count == 1, "GPU connection closed");
        nvxnu_rmt_close(c2);
        R_CHECK(nclosed == 2 && closed[1].task == (void *)0x2222 && closed[1].n == NVG_RM_MAX_TRACKED_CLIENTS,
                "hook names the task and its clients");
        R_CHECK(g->usage_count == 0 && ext_clients == 0 && !(g->nv.flags & NV_FLAG_INITIALIZED),
                "control close puts the attached GPU, which stops");
        i = (unsigned int)nvxnu_rmt_index(c1);
        nvxnu_rmt_close(c1);
        R_CHECK(nclosed == 3 && closed[2].conn == (int)i && closed[2].task == (void *)0x1111 && closed[2].n == 1 &&
                closed[2].c0 == first, "hook before the RM cleans the connection's clients");
        R_CHECK(t.set_close_hook(NULL, NULL) == 0 && t.set_close_hook(hook2, NULL) == 0 &&
                t.set_close_hook(NULL, NULL) == 0, "hook cleared, then another may be set");
        R_CHECK(t.client_owner(first, &conn, &task, &pid) == -NVXNU_ENOENT, "a closed connection owns nothing");
        R_CHECK(ctl->usage_count == 0 && !(ctl->nv.flags & NV_FLAG_INITIALIZED), "last control close");
        R_CHECK(nvxnu_rmt_ioctl(NULL, rm_known, buf, rm_known_size) == -NVXNU_EINVAL, "no connection");
    }
}
