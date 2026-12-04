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
NV_STATUS NV_API_CALL rm_validate_ioctls(nvidia_stack_t *sp, NvU32 cmd, NvU32 size)
{
    (void)sp;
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
        void *at = NULL;
        int live;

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
        R_CHECK(m != NULL && m->count == 1 && m->ranges[0].phys == pte[0] + 0x1000 && m->ranges[0].size == 0x3000 &&
                m->cache == NVXNU_CACHE_WB && m->read_only == 1, "contiguous pages: one range, read-only");
        nv_free_pages(&g->nv, 4, NV_TRUE, NV_MEMORY_CACHED, at);  /* the RM frees while the process still maps it */
        R_CHECK(nvxnu_host_mem_live == live + 1, "kept while mapped");
        nvxnu_rmt_map_put(m);
        R_CHECK(nvxnu_host_mem_live == live, "freed with the mapping");
        nvxnu_file_of(c1)->file_mapping_list = NULL;
        os_free_mem(node);
    }

    /* closes: the RM cleans the connection; the last GPU close stops it; attached GPUs are put back */
    rtrace[0] = '\0';
    nvxnu_rmt_close(d1);
    R_CHECK(strcmp(rtrace, "cleanup ") == 0 && g->usage_count == 1, "GPU connection closed");
    nvxnu_rmt_close(c2);
    R_CHECK(g->usage_count == 0 && ext_clients == 0 && !(g->nv.flags & NV_FLAG_INITIALIZED),
            "control close puts the attached GPU, which stops");
    nvxnu_rmt_close(c1);
    R_CHECK(ctl->usage_count == 0 && !(ctl->nv.flags & NV_FLAG_INITIALIZED), "last control close");
    R_CHECK(nvxnu_rmt_ioctl(NULL, rm_known, buf, rm_known_size) == -NVXNU_EINVAL, "no connection");
}
