/* SPDX-License-Identifier: Apache-2.0
 *
 * K-UVM U4: the first physical checks of nvidia-uvm inside NVGRM (kernel/docs/K-UVM-nvgrm.md §9), in a K1 boot whose
 * XnuNvgRM was built with kernel/k1/build_kext.sh --uvm. Runs as the logged-in user (never root). It speaks the
 * XnuNvgUVM contract (§6, as native/uvm_fd.c does) with NVIDIA's own 620.70.06 ioctl structures. Nothing is simulated:
 * every value printed is what nvidia-uvm answered.
 *
 *   uvmprobe RUN_DIR [--upto U1|U2|U3|U4|U5]
 *
 *   U1 service   XnuNvgRM present, its "xnvg-uvm" property, the XnuNvgUVM service and its XnuNvgUVMABI
 *   U2 open      open a connection (uvm_open), SET_FD with a descriptor this process really holds
 *   U3 init      UVM_INITIALIZE (flags 0): the va_space of this process
 *   U4 pageable  UVM_PAGEABLE_MEM_ACCESS: expected false on macOS (no HMM, no ATS)
 *   U5 register  the GPU's UUID from the RM (RMT, NV0000 GET_UUID_FROM_GPU_ID, opening the GPU connection), then
 *                UVM_REGISTER_GPU with rmCtrlFd -1 and UVM_UNREGISTER_GPU. Registration makes nvidia-uvm open the GPU
 *                through nvidia_dev_get_uuid, take its PCI device and DMA window, create its channels and map their
 *                pushbuffer and semaphores in video memory through BAR1. Only with --upto U5 (default U4).
 *
 * Every step writes "BEGIN <step>" to RUN_DIR/uvmprobe.log and fsyncs it before it runs, and "END <step> rc" after,
 * so a hang or a panic leaves the last step on disk. */
#ifdef __APPLE__
#include <IOKit/IOKitLib.h>
#include <CoreFoundation/CoreFoundation.h>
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
#include "nvstatus.h"
#include "nvos.h"
#include "nvmisc.h"
#include "ctrl/ctrl0000/ctrl0000gpu.h"
#include "nv-ioctl.h"
#include "nv_escape.h"
#include "nv-unix-nvos-params-wrappers.h"
#include "rmt_abi.h"
#include "uvm_ioctl.h"
#include "uvm_linux_ioctl.h"

#define NV01_ROOT_CLIENT_CLASS 0x41u
#define SELECTOR_SET_FD 0xFFFF0001u   /* kernel/xnu/include/nvxnu_uvm.h, native/uvm_fd.c */

static int journal = -1;
static const struct rmt_adapter *A;
static struct rmt_fable_ctx F;
static io_connect_t uvm_conn;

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
    fputs(line, stdout);
    fflush(stdout);
    if (journal >= 0) { (void)!write(journal, line, (size_t)n); fsync(journal); }
}
#define LOG(...) logf_(__VA_ARGS__)
static void begin(const char *step) { LOG("BEGIN %s t=%.3f\n", step, now_s()); }
static int end(const char *step, int rc) { LOG("END %s rc=%d t=%.3f\n", step, rc, now_s()); return rc; }

/* One nvidia-uvm ioctl through the user client: the transport's kern_return_t, then uvm_unlocked_ioctl's return
 * value (0 or a negative Linux errno) in *ret. The structure's rmStatus is the RM/UVM status. */
static kern_return_t uvm_ioctl(unsigned int cmd, void *params, long long *ret) {
    uint64_t in = (uint64_t)(uintptr_t)params, out = 0;
    uint32_t n = 1;
    kern_return_t kr = IOConnectCallScalarMethod(uvm_conn, cmd, &in, 1, &out, &n);
    *ret = (long long)out;
    return kr;
}

static void print_prop(io_service_t s, const char *key) {
    CFStringRef k = CFStringCreateWithCString(NULL, key, kCFStringEncodingUTF8);
    CFTypeRef v = IORegistryEntryCreateCFProperty(s, k, NULL, 0);
    char buf[256] = "(none)";
    if (v != NULL && CFGetTypeID(v) == CFStringGetTypeID())
        CFStringGetCString((CFStringRef)v, buf, sizeof buf, kCFStringEncodingUTF8);
    else if (v != NULL && CFGetTypeID(v) == CFNumberGetTypeID()) {
        long long x = 0;
        CFNumberGetValue((CFNumberRef)v, kCFNumberLongLongType, &x);
        snprintf(buf, sizeof buf, "%lld", x);
    }
    LOG("  %s = %s\n", key, buf);
    if (v) CFRelease(v);
    CFRelease(k);
}

/* RM escapes for U5, as kernel/k1/k1ladder.c makes them */
static int esc(uintptr_t c, uint32_t e, void *arg, size_t size) { F.status = 0; return A->rm(&F, c, e, arg, size); }
static int rm_alloc_root(uintptr_t c, NvHandle *client) {
    NVOS64_PARAMETERS p;
    memset(&p, 0, sizeof p);
    p.hClass = NV01_ROOT_CLIENT_CLASS;
    int rc = esc(c, NV_ESC_RM_ALLOC, &p, sizeof p);
    if (rc) return rc;
    if (p.status) { LOG("  root client: RM status 0x%x\n", p.status); return -(int)p.status; }
    *client = p.hObjectNew;
    return 0;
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

static int level_of(const char *s) { return (s[0] == 'U' && s[1] >= '1' && s[1] <= '5' && !s[2]) ? s[1] - '0' : -1; }

int main(int argc, char **argv) {
    const char *dir = NULL;
    int upto = 4;
    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "--upto") && i + 1 < argc) upto = level_of(argv[++i]);
        else if (!dir) dir = argv[i];
        else upto = -1;
    }
    if (!dir || upto < 1) { fprintf(stderr, "usage: uvmprobe RUN_DIR [--upto U1..U5]\n"); return 2; }
    if (geteuid() == 0) { fprintf(stderr, "uvmprobe: not as root\n"); return 2; }
    char path[1024];
    snprintf(path, sizeof path, "%s/uvmprobe.log", dir);
    journal = open(path, O_WRONLY | O_CREAT | O_EXCL, 0644);
    if (journal < 0) { fprintf(stderr, "uvmprobe: %s: %s (use a new RUN_DIR)\n", path, strerror(errno)); return 2; }
    LOG("K-UVM U4 probe upto U%d pid %d\n", upto, (int)getpid());
    int failed = 0, rc;
    long long ret = 0;
    kern_return_t kr;

    /* ---------------------------------------------------------------- U1 service */
    begin("U1.service");
    io_service_t rm = IOServiceGetMatchingService(kIOMainPortDefault, IOServiceMatching("XnuNvgRM"));
    if (rm == IO_OBJECT_NULL) { LOG("STOP: no XnuNvgRM: not a K1 boot, or NVGRM did not claim the GPU\n"); end("U1.service", 3); return 3; }
    print_prop(rm, "xnvg-uvm");   /* "ready" when uvm_init ran; "absent" means the kext was built without --uvm */
    IOObjectRelease(rm);
    io_service_t svc = IOServiceGetMatchingService(kIOMainPortDefault, IOServiceMatching("XnuNvgUVM"));
    if (svc == IO_OBJECT_NULL) { LOG("STOP: no XnuNvgUVM service (see xnvg-uvm above)\n"); end("U1.service", 4); return 4; }
    print_prop(svc, "XnuNvgUVMABI");
    end("U1.service", 0);
    if (upto < 2) goto done;

    /* ---------------------------------------------------------------- U2 open */
    begin("U2.open (uvm_open)");
    kr = IOServiceOpen(svc, mach_task_self(), 0, &uvm_conn);
    IOObjectRelease(svc);
    LOG("  IOServiceOpen 0x%x\n", kr);
    if (end("U2.open", kr != KERN_SUCCESS)) return 5;
    begin("U2.set-fd");
    int fd = open("/dev/null", O_RDONLY);   /* a descriptor this process really holds, as the guest's /dev/nvidia-uvm */
    uint64_t in = (uint64_t)fd;
    kr = IOConnectCallScalarMethod(uvm_conn, SELECTOR_SET_FD, &in, 1, NULL, NULL);
    LOG("  SET_FD %d: 0x%x\n", fd, kr);
    failed |= end("U2.set-fd", fd < 0 || kr != KERN_SUCCESS) != 0;
    kr = IOConnectCallScalarMethod(uvm_conn, SELECTOR_SET_FD, &in, 1, NULL, NULL);
    LOG("  second SET_FD: 0x%x (kIOReturnBusy 0x%x expected)\n", kr, kIOReturnBusy);
    failed |= kr != (kern_return_t)kIOReturnBusy;
    if (upto < 3) goto done;

    /* ---------------------------------------------------------------- U3 init */
    begin("U3.initialize");
    UVM_INITIALIZE_PARAMS ip;
    memset(&ip, 0, sizeof ip);
    kr = uvm_ioctl(UVM_INITIALIZE, &ip, &ret);
    LOG("  UVM_INITIALIZE: transport 0x%x ret %lld rmStatus 0x%x\n", kr, ret, ip.rmStatus);
    if (end("U3.initialize", kr != KERN_SUCCESS || ret != 0 || ip.rmStatus != NV_OK)) { failed = 1; goto done; }
    if (upto < 4) goto done;

    /* ---------------------------------------------------------------- U4 pageable */
    begin("U4.pageable-mem-access");
    UVM_PAGEABLE_MEM_ACCESS_PARAMS pp;
    memset(&pp, 0, sizeof pp);
    kr = uvm_ioctl(UVM_PAGEABLE_MEM_ACCESS, &pp, &ret);
    LOG("  UVM_PAGEABLE_MEM_ACCESS: transport 0x%x ret %lld rmStatus 0x%x pageableMemAccess %u\n", kr, ret, pp.rmStatus,
        pp.pageableMemAccess);
    failed |= end("U4.pageable-mem-access", kr != KERN_SUCCESS || ret != 0 || pp.rmStatus != NV_OK) != 0;
    if (upto < 5) goto done;

    /* ---------------------------------------------------------------- U5 register */
    begin("U5.uuid (RMT: root client, GPU connection, GET_UUID_FROM_GPU_ID)");
    A = &rmt_xnvg_v1;
    uintptr_t ctl = 0, gpu = 0;
    NvHandle client = 0;
    NV0000_CTRL_GPU_GET_PROBED_IDS_PARAMS probed;
    NV0000_CTRL_GPU_GET_UUID_FROM_GPU_ID_PARAMS up;
    memset(&probed, 0, sizeof probed);
    memset(&up, 0, sizeof up);
    rc = A->open(&F, 0, &ctl);
    if (!rc) rc = rm_alloc_root(ctl, &client);
    if (!rc) rc = rm_ctrl(ctl, client, client, NV0000_CTRL_CMD_GPU_GET_PROBED_IDS, &probed, sizeof probed);
    if (!rc) rc = A->open(&F, 1, &gpu);   /* the GPU's first open initialises it, as k1ladder L2 */
    if (!rc) {
        up.gpuId = probed.gpuIds[0];
        up.flags = DRF_DEF(0000_CTRL_CMD, _GPU_GET_UUID_FROM_GPU_ID_FLAGS, _FORMAT, _BINARY);
        rc = rm_ctrl(ctl, client, client, NV0000_CTRL_CMD_GPU_GET_UUID_FROM_GPU_ID, &up, sizeof up);
    }
    LOG("  gpu_id 0x%x uuid GPU-", probed.gpuIds[0]);
    for (int i = 0; i < 16; i++) LOG("%02x%s", up.gpuUuid[i], (i == 3 || i == 5 || i == 7 || i == 9) ? "-" : "");
    LOG("\n");
    if (end("U5.uuid", rc)) { failed = 1; goto done; }
    begin("U5.register-gpu (nvidia_dev_get_uuid, channels, BAR1)");
    UVM_REGISTER_GPU_PARAMS rp;
    memset(&rp, 0, sizeof rp);
    memcpy(rp.gpu_uuid.uuid, up.gpuUuid, sizeof rp.gpu_uuid.uuid);
    rp.rmCtrlFd = -1;
    kr = uvm_ioctl(UVM_REGISTER_GPU, &rp, &ret);
    LOG("  UVM_REGISTER_GPU: transport 0x%x ret %lld rmStatus 0x%x numaEnabled %u\n", kr, ret, rp.rmStatus, rp.numaEnabled);
    if (end("U5.register-gpu", kr != KERN_SUCCESS || ret != 0 || rp.rmStatus != NV_OK)) { failed = 1; goto done; }
    begin("U5.unregister-gpu");
    UVM_UNREGISTER_GPU_PARAMS urp;
    memset(&urp, 0, sizeof urp);
    memcpy(urp.gpu_uuid.uuid, up.gpuUuid, sizeof urp.gpu_uuid.uuid);
    kr = uvm_ioctl(UVM_UNREGISTER_GPU, &urp, &ret);
    LOG("  UVM_UNREGISTER_GPU: transport 0x%x ret %lld rmStatus 0x%x\n", kr, ret, urp.rmStatus);
    failed |= end("U5.unregister-gpu", kr != KERN_SUCCESS || ret != 0 || urp.rmStatus != NV_OK) != 0;
    if (gpu) A->close(&F, gpu);
    if (ctl) A->close(&F, ctl);

done:
    if (uvm_conn) IOServiceClose(uvm_conn);   /* uvm_release: the va_space goes with the last reference */
    LOG("K-UVM U4 probe %s\n", failed ? "FAIL" : "PASS");
    return failed ? 1 : 0;
}
#else
#include <stdio.h>
int main(void) { fprintf(stderr, "uvmprobe runs on the Mac only\n"); return 2; }
#endif
