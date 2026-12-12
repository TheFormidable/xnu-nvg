/* SPDX-License-Identifier: Apache-2.0
 *
 * K1 ladder: the first physical checks of NVGRM, our own kernel (kernel/docs/K1-primer-arranque.md). Runs as the
 * logged-in user (never root) in the K1 boot only, over the xnvg-v1 RMT adapter (native/rmt_xnvg.c) and its allowlist,
 * with NVIDIA's own 620.70.06 structures. Nothing is simulated: every value printed is what the RM answered.
 *
 *   k1ladder RUN_DIR [--upto L1|L2|L3|L4|L5] [--hold SECONDS]
 *
 *   L1 RM    control connection (no GPU start): RMT caps, CHECK_VERSION_STR, CARD_INFO, root client,
 *            NV0000 GPU_GET_PROBED_IDS
 *   L2 GSP   GPU connection: its first open initialises the GPU (rm_init_adapter, GSP boot, firmware from disk);
 *            REGISTER_FD, device and subdevice, GPU name, GSP features and firmware version, attached ids
 *   L3 RMT   client index, event wait (must time out with nothing pending), caps again after the GPU start
 *   L4 VRAM  FB info (VRAM, BAR1, free heap); 64 MiB of video memory, mapped through BAR1 (MAP_MEMORY + RMT map),
 *            written with a pattern and read back by the CPU, unmapped and freed
 *   L5 DMA   64 KiB of system memory: allocated by the RM (NV01_MEMORY_SYSTEM, its pages DMA-mapped for the GPU by
 *            our layer), mapped to the CPU, written and read back, freed. A copy by the GPU itself is the runtime's
 *            DMA probe over the same adapter (k1-run.sh step 6), not this program.
 *
 * Every step writes "BEGIN <step>" to RUN_DIR/ladder.log and fsyncs it before it runs, and "END <step> rc" after, so
 * a hang or a panic leaves the last step on disk. With xnvgcrumb=1 the kernel keeps its own last step in NVRAM. */
#include <errno.h>
#include <fcntl.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#include "nvtypes.h"
#include "nvos.h"
#include "nvlimits.h"
#include "nvmisc.h"
#include "class/cl0080.h"
#include "class/cl2080.h"
#include "class/cl003e.h"
#include "class/cl0040.h"
#include "ctrl/ctrl0000/ctrl0000gpu.h"
#include "ctrl/ctrl2080/ctrl2080gpu.h"
#include "ctrl/ctrl2080/ctrl2080gsp.h"
#include "ctrl/ctrl2080/ctrl2080fb.h"
#include "nv-ioctl.h"
#include "nv_escape.h"
#include "nv-unix-nvos-params-wrappers.h"
#include "rmt_abi.h"

#define NV01_ROOT_CLIENT_CLASS 0x41u
#define VRAM_BYTES (16ull << 20)  /* BAR1 of a card without Resizable BAR is 64 MiB in all (RTX 5050, K1 fifth boot) */
#define SYSMEM_BYTES (64ull << 10)

static int journal = -1;
static FILE *out;
static const struct rmt_adapter *A;
static struct rmt_legacy_ctx F;

static double now_s(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (double)ts.tv_sec + ts.tv_nsec / 1e9;
}
static void logf_(const char *fmt, ...) {
    char line[1024];
    va_list ap;
    va_start(ap, fmt);
    int n = vsnprintf(line, sizeof line, fmt, ap);
    va_end(ap);
    if (n < 0) return;
    if ((size_t)n >= sizeof line) n = sizeof line - 1;
    fputs(line, out);
    fflush(out);
    if (journal >= 0) { (void)!write(journal, line, (size_t)n); fsync(journal); }
}
#define LOG(...) logf_(__VA_ARGS__)
static void begin(const char *step) { LOG("BEGIN %s t=%.3f\n", step, now_s()); }
static int end(const char *step, int rc) { LOG("END %s rc=%d status=0x%x t=%.3f\n", step, rc, F.status, now_s()); return rc; }

/* One RM escape through the adapter: transport errno, then the RM's own status from the structure. */
static int esc(uintptr_t c, uint32_t e, void *arg, size_t size) {
    F.status = 0;
    return A->rm(&F, c, e, arg, size);
}
static uint32_t h_next = 0xcaf00001u;
static int rm_alloc(uintptr_t c, NvHandle client, NvHandle parent, NvHandle *obj, NvU32 cls, void *params, NvU32 size) {
    NVOS64_PARAMETERS p;
    memset(&p, 0, sizeof p);
    p.hRoot = client;
    p.hObjectParent = parent;
    p.hObjectNew = *obj ? *obj : (cls == NV01_ROOT_CLIENT_CLASS ? 0 : h_next++);
    p.hClass = cls;
    p.pAllocParms = NV_PTR_TO_NvP64(params);
    p.paramsSize = size;
    int rc = esc(c, NV_ESC_RM_ALLOC, &p, sizeof p);
    if (rc) return rc;
    if (p.status) { LOG("  alloc class 0x%x: RM status 0x%x\n", cls, p.status); return -(int)p.status; }
    *obj = p.hObjectNew;
    return 0;
}
static int rm_free(uintptr_t c, NvHandle client, NvHandle parent, NvHandle obj) {
    NVOS00_PARAMETERS p = { .hRoot = client, .hObjectParent = parent, .hObjectOld = obj };
    int rc = esc(c, NV_ESC_RM_FREE, &p, sizeof p);
    return rc ? rc : (p.status ? -(int)p.status : 0);
}
static int rm_ctrl(uintptr_t c, NvHandle client, NvHandle obj, NvU32 cmd, void *params, NvU32 size) {
    NVOS54_PARAMETERS p;
    memset(&p, 0, sizeof p);
    p.hClient = client;
    p.hObject = obj;
    p.cmd = cmd;
    p.params = NV_PTR_TO_NvP64(params);
    p.paramsSize = size;
    int rc = esc(c, NV_ESC_RM_CONTROL, &p, sizeof p);
    if (rc) return rc;
    if (p.status) { LOG("  control 0x%x: RM status 0x%x\n", cmd, p.status); return -(int)p.status; }
    return 0;
}

/* CPU mapping of an RM memory object, Linux's order: MAP_MEMORY on the control connection naming the connection
 * that will be mapped (its index is the fd), then the RMT map on that connection. */
struct cpu_map { uintptr_t conn; NvP64 linear; uint64_t addr, bytes; };
static int map_cpu(uintptr_t ctl, uintptr_t target, NvHandle client, NvHandle dev, NvHandle mem, uint64_t bytes,
                   struct cpu_map *m) {
    uint32_t index = 0;
    int rc = A->client_index(&F, target, &index);
    if (rc) return rc;
    nv_ioctl_nvos33_parameters_with_fd p;
    memset(&p, 0, sizeof p);
    p.params.hClient = client;
    p.params.hDevice = dev;
    p.params.hMemory = mem;
    p.params.length = bytes;
    p.fd = (int)index;
    if ((rc = esc(ctl, NV_ESC_RM_MAP_MEMORY, &p, sizeof p))) return rc;
    if (p.params.status) { LOG("  MAP_MEMORY: RM status 0x%x\n", p.params.status); return -(int)p.params.status; }
    m->conn = target;
    m->linear = p.params.pLinearAddress;
    m->bytes = bytes;
    rc = A->map(&F, target, 0, bytes, RMT_MAP_PAGE_ROUNDED, &m->addr);
    if (rc) {
        NVOS34_PARAMETERS u = { .hClient = client, .hDevice = dev, .hMemory = mem, .pLinearAddress = m->linear };
        (void)esc(ctl, NV_ESC_RM_UNMAP_MEMORY, &u, sizeof u);
    }
    return rc;
}
static int unmap_cpu(uintptr_t ctl, NvHandle client, NvHandle dev, NvHandle mem, struct cpu_map *m) {
    int rc = A->unmap(&F, m->conn, 0, m->addr, m->bytes);
    NVOS34_PARAMETERS u = { .hClient = client, .hDevice = dev, .hMemory = mem, .pLinearAddress = m->linear };
    int rc2 = esc(ctl, NV_ESC_RM_UNMAP_MEMORY, &u, sizeof u);
    if (!rc2 && u.status) rc2 = -(int)u.status;
    return rc ? rc : rc2;
}
static uint8_t pattern(uint64_t i, uint32_t seed) { return (uint8_t)((i * 131u) ^ (i >> 9) ^ seed); }
static int roundtrip(volatile uint8_t *p, uint64_t bytes, uint32_t seed, uint64_t *bad_at) {
    for (uint64_t i = 0; i < bytes; i++) p[i] = pattern(i, seed);
    __sync_synchronize();
    for (uint64_t i = 0; i < bytes; i++)
        if (p[i] != pattern(i, seed)) { *bad_at = i; return 1; }
    return 0;
}

static int level_of(const char *s) {
    if (!s) return 5;
    if (s[0] == 'L' && s[1] >= '1' && s[1] <= '5' && !s[2]) return s[1] - '0';
    return -1;
}

#ifdef __APPLE__
int main(int argc, char **argv) {
    const char *dir = NULL;
    int upto = 5, hold = 0;
    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "--upto") && i + 1 < argc) upto = level_of(argv[++i]);
        else if (!strcmp(argv[i], "--hold") && i + 1 < argc) hold = atoi(argv[++i]);
        else if (!dir) dir = argv[i];
        else upto = -1;
    }
    if (!dir || upto < 1 || hold < 0) { fprintf(stderr, "usage: k1ladder RUN_DIR [--upto L1..L5] [--hold SECONDS]\n"); return 2; }
    if (geteuid() == 0) { fprintf(stderr, "k1ladder: not as root\n"); return 2; }
    char path[1024];
    snprintf(path, sizeof path, "%s/ladder.log", dir);
    journal = open(path, O_WRONLY | O_CREAT | O_EXCL, 0644);
    if (journal < 0) { fprintf(stderr, "k1ladder: %s: %s (use a new RUN_DIR)\n", path, strerror(errno)); return 2; }
    out = stdout;
    A = &rmt_xnvg_v1;
    LOG("K1 ladder upto L%d pid %d\n", upto, (int)getpid());
    if (!rmt_xnvg_present()) { LOG("STOP: no XnuNvgRM service: this is not the K1 boot, or NVGRM did not claim the GPU\n"); return 3; }

    int rc, failed = 0;
    uintptr_t ctl = 0, gpu = 0;
    NvHandle client = 0, dev = 0, sub = 0;

    /* ---------------------------------------------------------------- L1 RM */
    begin("L1.open-control");
    rc = A->open(&F, 0, &ctl);
    if (end("L1.open-control", rc)) return 4;
    begin("L1.caps");
    uint64_t raw[3] = { 0 };
    rc = rmt_xnvg_caps_raw(&F, ctl, raw);
    LOG("  RMT %llu.%llu bits 0x%llx\n", (unsigned long long)raw[0], (unsigned long long)raw[1], (unsigned long long)raw[2]);
    failed |= end("L1.caps", rc || raw[0] != 1) != 0;
    begin("L1.version");
    nv_ioctl_rm_api_version_t v;
    memset(&v, 0, sizeof v);
    v.cmd = NV_RM_API_VERSION_CMD_QUERY;
    rc = esc(ctl, NV_ESC_CHECK_VERSION_STR, &v, sizeof v);
    LOG("  RM version \"%.64s\" reply %u\n", v.versionString, v.reply);
    failed |= end("L1.version", rc || strncmp(v.versionString, "620.70.06", 9)) != 0;
    begin("L1.card-info");
    nv_ioctl_card_info_t cards[NV_MAX_DEVICES];
    memset(cards, 0, sizeof cards);
    rc = esc(ctl, NV_ESC_CARD_INFO, cards, sizeof cards[0]);
    LOG("  card valid %u %04x:%04x at %x:%02x:%02x.%x gpu_id 0x%x minor %u BAR0 0x%llx/%llu MiB BAR1 0x%llx/%llu MiB irq %u\n",
        cards[0].valid, cards[0].pci_info.vendor_id, cards[0].pci_info.device_id, cards[0].pci_info.domain,
        cards[0].pci_info.bus, cards[0].pci_info.slot, cards[0].pci_info.function, cards[0].gpu_id, cards[0].minor_number,
        (unsigned long long)cards[0].reg_address, (unsigned long long)(cards[0].reg_size >> 20),
        (unsigned long long)cards[0].fb_address, (unsigned long long)(cards[0].fb_size >> 20), cards[0].interrupt_line);
    failed |= end("L1.card-info", rc || !cards[0].valid || cards[0].pci_info.vendor_id != 0x10de) != 0;
    begin("L1.root-client");
    rc = rm_alloc(ctl, 0, 0, &client, NV01_ROOT_CLIENT_CLASS, NULL, 0);
    LOG("  client 0x%x\n", client);
    if (end("L1.root-client", rc)) return 5;
    begin("L1.probed-ids");
    NV0000_CTRL_GPU_GET_PROBED_IDS_PARAMS probed;
    memset(&probed, 0, sizeof probed);
    rc = rm_ctrl(ctl, client, client, NV0000_CTRL_CMD_GPU_GET_PROBED_IDS, &probed, sizeof probed);
    LOG("  probed 0x%x 0x%x excluded 0x%x\n", probed.gpuIds[0], probed.gpuIds[1], probed.excludedGpuIds[0]);
    failed |= end("L1.probed-ids", rc || probed.gpuIds[0] == NV0000_CTRL_GPU_INVALID_ID) != 0;
    if (upto < 2) goto done;

    /* ---------------------------------------------------------------- L2 GSP */
    begin("L2.open-gpu (rm_init_adapter: GSP boot, firmware from disk)");
    rc = A->open(&F, 1, &gpu);
    if (end("L2.open-gpu", rc)) { failed = 1; goto done; }
    begin("L2.register-fd");
    uint32_t ctl_index = 0;
    rc = A->client_index(&F, ctl, &ctl_index);
    nv_ioctl_register_fd_t reg = { .ctl_fd = (int)ctl_index };
    if (!rc) rc = esc(gpu, NV_ESC_REGISTER_FD, &reg, sizeof reg);
    failed |= end("L2.register-fd", rc) != 0;
    begin("L2.device");
    NV0080_ALLOC_PARAMETERS dp;
    memset(&dp, 0, sizeof dp);
    dp.deviceId = 0;
    rc = rm_alloc(ctl, client, client, &dev, NV01_DEVICE_0, &dp, sizeof dp);
    NV2080_ALLOC_PARAMETERS sp = { .subDeviceId = 0 };
    if (!rc) rc = rm_alloc(ctl, client, dev, &sub, NV20_SUBDEVICE_0, &sp, sizeof sp);
    LOG("  device 0x%x subdevice 0x%x\n", dev, sub);
    if (end("L2.device", rc)) { failed = 1; goto done; }
    begin("L2.name");
    NV2080_CTRL_GPU_GET_NAME_STRING_PARAMS name;
    memset(&name, 0, sizeof name);
    rc = rm_ctrl(ctl, client, sub, NV2080_CTRL_CMD_GPU_GET_NAME_STRING, &name, sizeof name);
    LOG("  name \"%.64s\"\n", (const char *)name.gpuNameString.ascii);
    failed |= end("L2.name", rc) != 0;
    begin("L2.gsp");
    NV2080_CTRL_GSP_GET_FEATURES_PARAMS gsp;
    memset(&gsp, 0, sizeof gsp);
    rc = rm_ctrl(ctl, client, sub, NV2080_CTRL_CMD_GSP_GET_FEATURES, &gsp, sizeof gsp);
    LOG("  GSP valid %u default %u features 0x%x firmware \"%.64s\"\n", gsp.bValid, gsp.bDefaultGspRmGpu, gsp.gspFeatures,
        (const char *)gsp.firmwareVersion);
    failed |= end("L2.gsp", rc || !gsp.bValid) != 0;
    begin("L2.attached-ids");
    NV0000_CTRL_GPU_GET_ATTACHED_IDS_PARAMS att;
    memset(&att, 0, sizeof att);
    rc = rm_ctrl(ctl, client, client, NV0000_CTRL_CMD_GPU_GET_ATTACHED_IDS, &att, sizeof att);
    LOG("  attached 0x%x 0x%x\n", att.gpuIds[0], att.gpuIds[1]);
    failed |= end("L2.attached-ids", rc || att.gpuIds[0] == NV0000_CTRL_GPU_INVALID_ID) != 0;
    if (upto < 3) goto done;

    /* ---------------------------------------------------------------- L3 RMT */
    begin("L3.index-and-events");
    uint32_t gpu_index = 0, count = 0;
    rc = A->client_index(&F, gpu, &gpu_index);
    LOG("  indices control %u gpu %u\n", ctl_index, gpu_index);
    if (!rc && gpu_index == ctl_index) rc = EINVAL;
    int ew = rc ? rc : A->event_wait(&F, gpu, 0, 20000, &count, NULL);
    LOG("  event wait 20 ms: rc %d count %u (0 expected: nothing pending)\n", ew, count);
    failed |= end("L3.index-and-events", rc || ew || count != 0) != 0;
    begin("L3.caps-after-start");
    rc = rmt_xnvg_caps_raw(&F, gpu, raw);
    failed |= end("L3.caps-after-start", rc || raw[0] != 1) != 0;
    if (upto < 4) goto done;

    /* ---------------------------------------------------------------- L4 VRAM */
    begin("L4.fb-info");
    NV2080_CTRL_FB_GET_INFO_V2_PARAMS fb;
    memset(&fb, 0, sizeof fb);
    const NvU32 idx[] = { NV2080_CTRL_FB_INFO_INDEX_RAM_SIZE, NV2080_CTRL_FB_INFO_INDEX_TOTAL_RAM_SIZE,
                          NV2080_CTRL_FB_INFO_INDEX_BAR1_SIZE, NV2080_CTRL_FB_INFO_INDEX_HEAP_FREE };
    fb.fbInfoListSize = 4;
    for (int i = 0; i < 4; i++) fb.fbInfoList[i].index = idx[i];
    rc = rm_ctrl(ctl, client, sub, NV2080_CTRL_CMD_FB_GET_INFO_V2, &fb, sizeof fb);
    LOG("  VRAM %u MiB total %u MiB BAR1 %u MiB heap free %u MiB (RM reports KiB)\n", fb.fbInfoList[0].data >> 10,
        fb.fbInfoList[1].data >> 10, fb.fbInfoList[2].data >> 10, fb.fbInfoList[3].data >> 10);
    failed |= end("L4.fb-info", rc || fb.fbInfoList[0].data == 0) != 0;
    begin("L4.vram-alloc");
    NV_MEMORY_ALLOCATION_PARAMS ma;
    memset(&ma, 0, sizeof ma);
    ma.owner = 0x4b31;  /* "K1" */
    ma.type = NVOS32_TYPE_IMAGE;
    ma.attr = DRF_DEF(OS32, _ATTR, _LOCATION, _VIDMEM) | DRF_DEF(OS32, _ATTR, _PHYSICALITY, _CONTIGUOUS) |
              DRF_DEF(OS32, _ATTR, _PAGE_SIZE, _4KB) | DRF_DEF(OS32, _ATTR, _COHERENCY, _WRITE_COMBINE);
    ma.size = VRAM_BYTES;
    NvHandle vram = 0;
    rc = rm_alloc(ctl, client, dev, &vram, NV01_MEMORY_LOCAL_USER, &ma, sizeof ma);
    LOG("  vram 0x%x size %llu offset 0x%llx\n", vram, (unsigned long long)ma.size, (unsigned long long)ma.offset);
    if (end("L4.vram-alloc", rc)) { failed = 1; goto done; }
    begin("L4.bar1-map-and-roundtrip");
    struct cpu_map m = { 0 };
    uint64_t bad = 0;
    double t0 = now_s();
    rc = map_cpu(ctl, gpu, client, dev, vram, VRAM_BYTES, &m);
    if (!rc) {
        int r = roundtrip((volatile uint8_t *)(uintptr_t)m.addr, VRAM_BYTES, 0xa5, &bad);
        double dt = now_s() - t0;
        LOG("  64 MiB through BAR1: %s%s%llu, %.1f MB/s write+read\n", r ? "MISMATCH at " : "verified",
            r ? "" : " ", r ? (unsigned long long)bad : (unsigned long long)VRAM_BYTES, (2.0 * VRAM_BYTES / 1e6) / dt);
        int u = unmap_cpu(ctl, client, dev, vram, &m);
        rc = r ? EIO : u;
    }
    failed |= end("L4.bar1-map-and-roundtrip", rc) != 0;
    begin("L4.vram-free");
    failed |= end("L4.vram-free", rm_free(ctl, client, dev, vram)) != 0;
    if (upto < 5) goto done;

    /* ---------------------------------------------------------------- L5 DMA (system memory the GPU can reach) */
    begin("L5.sysmem-alloc");
    memset(&ma, 0, sizeof ma);
    ma.owner = 0x4b31;
    ma.type = NVOS32_TYPE_IMAGE;
    ma.attr = DRF_DEF(OS32, _ATTR, _LOCATION, _PCI) | DRF_DEF(OS32, _ATTR, _PAGE_SIZE, _4KB) |
              DRF_DEF(OS32, _ATTR, _COHERENCY, _UNCACHED);
    ma.size = SYSMEM_BYTES;
    NvHandle sys = 0;
    rc = rm_alloc(ctl, client, dev, &sys, NV01_MEMORY_SYSTEM, &ma, sizeof ma);
    LOG("  sysmem 0x%x size %llu\n", sys, (unsigned long long)ma.size);
    if (end("L5.sysmem-alloc", rc)) { failed = 1; goto done; }
    begin("L5.sysmem-map-and-roundtrip");
    memset(&m, 0, sizeof m);
    rc = map_cpu(ctl, ctl, client, dev, sys, SYSMEM_BYTES, &m);
    if (!rc) {
        int r = roundtrip((volatile uint8_t *)(uintptr_t)m.addr, SYSMEM_BYTES, 0x3c, &bad);
        LOG("  64 KiB system memory: %s\n", r ? "MISMATCH" : "verified");
        int u = unmap_cpu(ctl, client, dev, sys, &m);
        rc = r ? EIO : u;
    }
    failed |= end("L5.sysmem-map-and-roundtrip", rc) != 0;
    begin("L5.sysmem-free");
    failed |= end("L5.sysmem-free", rm_free(ctl, client, dev, sys)) != 0;

done:
    if (hold) { LOG("holding the GPU open for %d s (inspect with ioreg/log over SSH)\n", hold); sleep((unsigned)hold); }
    begin("close");
    if (client) (void)rm_free(ctl, client, client, client);  /* frees device, subdevice and the rest */
    if (gpu) (void)A->close(&F, gpu);                       /* the last close stops the GPU (xnvg=1) */
    if (ctl) (void)A->close(&F, ctl);
    end("close", 0);
    LOG("K1 LADDER %s (upto L%d)\n", failed ? "FAIL" : "PASS", upto);
    close(journal);
    return failed ? 1 : 0;
}
#else
int main(void) { fprintf(stderr, "k1ladder runs on the Mac only\n"); return 2; }
#endif
