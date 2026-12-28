/*
 * NVGDisplay D-D14: the firmware console back on screen through NVKMS's own console restore, with no display client
 * (NVGFramebuffer cannot be injected from the stick; it lives in the auxiliary collection).
 *
 * On Linux the console comes back when nvidia-drm, a KAPI client, allocates the device and later releases modeset
 * ownership: NVKMS's ReleaseModesetOwnership calls RestoreConsole, which modesets every connected display to the
 * framebuffer console surface the RM reserved from the boot framebuffer (nv_get_screen_info), and with
 * enableConsoleHotplugHandling (set by KAPI's allocateDevice) NVKMS restores it again on every hotplug while nobody
 * owns the device. This file is that client and nothing more: allocateDevice, grabOwnership, releaseOwnership, keep
 * the device. No mode is chosen and no surface is made here; the display engine work is NVKMS's
 * (nvkms-console-restore.c), unmodified. A later owner (NVGFramebuffer) grabs and releases ownership as usual.
 *
 * allocateDevice opens the GPU (the RM brings it up, GSP included, on the first open), so it runs on a thread of its
 * own, never in IOService::start or kmod start. Boot-arg nvgd_console=0 turns it off.
 *
 * SPDX-License-Identifier: GPL-3.0-only
 */
#include "nvidia-modeset-os-interface.h"
#include "nvkms-kapi.h"
#include "nvUnixVersion.h"
#include "nvxnu_kpi.h"
#include "nvgd_glue.h"
#include "nvgd_q.h"
#include "nvgd_console.h"

#define NVGD_CONSOLE_MAX 4

struct nvgd_console {
    NvU32                   gpu_id;
    NvBool                  used;
    struct NvKmsKapiDevice *device;
    nvgd_q_item_t           item;
    int                     state;   /* NVGD_CONSOLE_* */
};

static struct {
    NvBool                          started;
    nvgd_q_t                        q;       /* its own thread: allocateDevice opens and may bring up the GPU */
    void                           *lock;    /* nvxnu_kpi spin lock over slot[] */
    struct NvKmsKapiFunctionsTable  kapi;
    struct nvgd_console             slot[NVGD_CONSOLE_MAX];
} con;

static void con_log(int level, NvU32 gpu_id, const char *what)
{
    char msg[160];

    nvkms_snprintf(msg, sizeof(msg), "console (GPU 0x%08x): %s", gpu_id, what);
    nvkms_log(level, "", msg);
}

static NvBool console_enabled(void)
{
    char buf[16];

    if (!nvxnu_kpi_boot_arg("nvgd_console", buf, sizeof(buf)))
        return NV_TRUE;
    return !(buf[0] == '0' && buf[1] == 0);
}

static void console_event(const struct NvKmsKapiEvent *event)
{
    (void)event;   /* NVKMS handles console hotplugs itself while nobody owns the device */
}

/* D-D16: after the restore, what NVKMS knows, read only (queries need no ownership): whether the RM gave NVKMS a
 * console surface (vtFb, from nv_get_screen_info: without it RestoreConsole has nothing to show and falls back to
 * the RM's own restore), the connectors, which displays are connected, their EDID size and preferred mode. NVKMS's
 * own console-restore messages are DEBUG-build only, so this is what the nvg-log ring can show of it. */
#define NVGD_DIAG_DPYS 16
static void console_report(struct nvgd_console *c, struct NvKmsKapiDevice *dev)
{
    struct NvKmsKapiDeviceResourcesInfo *ri;
    struct NvKmsKapiDynamicDisplayParams *dp;
    struct NvKmsKapiStaticDisplayInfo si;
    struct NvKmsKapiConnectorInfo ci;
    struct NvKmsKapiDisplayMode mode;
    NvKmsKapiDisplay dpys[NVGD_DIAG_DPYS];
    NvU32 n = NVGD_DIAG_DPYS, i, m;
    NvBool valid, preferred;
    char msg[200];
    int more;

    ri = nvkms_alloc(sizeof(*ri), NV_TRUE);
    dp = nvkms_alloc(sizeof(*dp), NV_TRUE);
    if (ri == NULL || dp == NULL)
        goto out;
    if (!con.kapi.getDeviceResourcesInfo(dev, ri)) {
        con_log(NVKMS_LOG_LEVEL_WARN, c->gpu_id, "report: getDeviceResourcesInfo failed");
        goto out;
    }
    nvkms_snprintf(msg, sizeof(msg), "report: heads %u connectors %u vtFb base 0x%llx size %llu%s",
                   ri->numHeads, ri->numConnectors, (unsigned long long)ri->vtFbBaseAddress,
                   (unsigned long long)ri->vtFbSize,
                   ri->vtFbSize == 0 ? " (no console surface: the RM reserved none)" : "");
    con_log(ri->vtFbSize == 0 ? NVKMS_LOG_LEVEL_WARN : NVKMS_LOG_LEVEL_INFO, c->gpu_id, msg);
    for (i = 0; i < ri->numConnectors && i < NVKMS_KAPI_MAX_CONNECTORS; i++) {
        nvkms_memset(&ci, 0, sizeof(ci));
        if (!con.kapi.getConnectorInfo(dev, ri->connectorHandles[i], &ci))
            continue;
        nvkms_snprintf(msg, sizeof(msg), "report: connector 0x%x physical %u type %u signal %u",
                       ci.handle, ci.physicalIndex, (unsigned)ci.type, (unsigned)ci.signalFormat);
        con_log(NVKMS_LOG_LEVEL_INFO, c->gpu_id, msg);
    }
    if (!con.kapi.getDisplays(dev, &n, dpys)) {
        con_log(NVKMS_LOG_LEVEL_WARN, c->gpu_id, "report: getDisplays failed");
        goto out;
    }
    for (i = 0; i < n && i < NVGD_DIAG_DPYS; i++) {
        nvkms_memset(&si, 0, sizeof(si));
        nvkms_memset(dp, 0, sizeof(*dp));
        dp->handle = dpys[i];
        if (!con.kapi.getStaticDisplayInfo(dev, dpys[i], &si) || !con.kapi.getDynamicDisplayInfo(dev, dp))
            continue;
        nvkms_snprintf(msg, sizeof(msg), "report: display 0x%x connector 0x%x heads 0x%x connected %u edid %u B",
                       dpys[i], si.connectorHandle, si.headMask, dp->connected, (unsigned)dp->edid.bufferSize);
        con_log(NVKMS_LOG_LEVEL_INFO, c->gpu_id, msg);
        if (!dp->connected)
            continue;
        for (m = 0; m < 256; m++) {
            nvkms_memset(&mode, 0, sizeof(mode));
            valid = preferred = NV_FALSE;
            more = con.kapi.getDisplayMode(dev, dpys[i], m, &mode, &valid, &preferred);
            if (more < 0)
                break;
            if (valid && preferred) {
                nvkms_snprintf(msg, sizeof(msg), "report: display 0x%x preferred mode %ux%u @ %u mHz (index %u)",
                               dpys[i], mode.timings.hVisible, mode.timings.vVisible, mode.timings.refreshRate, m);
                con_log(NVKMS_LOG_LEVEL_INFO, c->gpu_id, msg);
                break;
            }
            if (more == 0)
                break;
        }
    }
out:
    if (ri != NULL)
        nvkms_free(ri, sizeof(*ri));
    if (dp != NULL)
        nvkms_free(dp, sizeof(*dp));
}

static void console_work(void *arg)
{
    struct nvgd_console *c = arg;
    struct NvKmsKapiAllocateDeviceParams p;
    struct NvKmsKapiDevice *dev;

    nvkms_memset(&p, 0, sizeof(p));
    p.gpuId = c->gpu_id;
    p.privateData = c;
    p.eventCallback = console_event;
    con_log(NVKMS_LOG_LEVEL_INFO, c->gpu_id, "opening the device (the RM brings the GPU up)");
    dev = con.kapi.allocateDevice(&p);
    if (dev == NULL) {
        __atomic_store_n(&c->state, NVGD_CONSOLE_FAILED, __ATOMIC_RELEASE);
        con_log(NVKMS_LOG_LEVEL_ERROR, c->gpu_id, "allocateDevice failed (GPU open, RM objects or NVKMS device)");
        return;
    }
    if (!con.kapi.grabOwnership(dev)) {
        con.kapi.freeDevice(dev);
        __atomic_store_n(&c->state, NVGD_CONSOLE_FAILED, __ATOMIC_RELEASE);
        con_log(NVKMS_LOG_LEVEL_ERROR, c->gpu_id, "grabOwnership failed (another owner?)");
        return;
    }
    /* NVKMS ReleaseModesetOwnership -> RestoreConsole -> nvEvoRestoreConsole */
    con.kapi.releaseOwnership(dev);
    c->device = dev;
    __atomic_store_n(&c->state, NVGD_CONSOLE_RESTORED, __ATOMIC_RELEASE);
    con_log(NVKMS_LOG_LEVEL_INFO, c->gpu_id, "ownership released: NVKMS ran its console restore");
    console_report(c, dev);
}

int nvgd_console_init(void)
{
    nvkms_memset(&con, 0, sizeof(con));
    con.kapi.versionString = NV_VERSION_STRING;
    if (!nvKmsKapiGetFunctionsTable(&con.kapi))
        return -1;
    con.lock = nvxnu_kpi_spin_alloc();
    if (con.lock == NULL)
        return -1;
    if (nvgd_q_init(&con.q) != 0) {
        nvxnu_kpi_spin_free(con.lock);
        con.lock = NULL;
        return -1;
    }
    con.started = NV_TRUE;
    return 0;
}

/* After every nub has stopped: the queue drains first, then every device is freed (FreeDevice ends ownership-less,
 * as on nvidia-drm's unload). */
void nvgd_console_fini(void)
{
    NvU32 i;

    if (!con.started)
        return;
    nvgd_q_stop(&con.q);
    for (i = 0; i < NVGD_CONSOLE_MAX; i++)
        if (con.slot[i].used && con.slot[i].device != NULL)
            con.kapi.freeDevice(con.slot[i].device);
    nvxnu_kpi_spin_free(con.lock);
    nvkms_memset(&con, 0, sizeof(con));
}

int nvgd_console_start(unsigned int gpu_id)
{
    struct nvgd_console *c = NULL;
    NvU32 i;

    if (!con.started)
        return NVGD_CONSOLE_OFF;
    if (!console_enabled()) {
        con_log(NVKMS_LOG_LEVEL_INFO, gpu_id, "off (nvgd_console=0)");
        return NVGD_CONSOLE_OFF;
    }
    nvxnu_kpi_spin_lock(con.lock);
    for (i = 0; i < NVGD_CONSOLE_MAX; i++)
        if (con.slot[i].used && con.slot[i].gpu_id == gpu_id) {
            nvxnu_kpi_spin_unlock(con.lock);
            return __atomic_load_n(&con.slot[i].state, __ATOMIC_ACQUIRE);
        }
    for (i = 0; i < NVGD_CONSOLE_MAX && c == NULL; i++)
        if (!con.slot[i].used) {
            c = &con.slot[i];
            c->used = NV_TRUE;
            c->gpu_id = gpu_id;
            __atomic_store_n(&c->state, NVGD_CONSOLE_PENDING, __ATOMIC_RELEASE);
        }
    nvxnu_kpi_spin_unlock(con.lock);
    if (c == NULL)
        return NVGD_CONSOLE_FAILED;
    nvgd_q_item_init(&c->item, console_work, c);
    nvgd_q_schedule(&con.q, &c->item);
    return NVGD_CONSOLE_PENDING;
}

int nvgd_console_state(unsigned int gpu_id)
{
    NvU32 i;
    int s = NVGD_CONSOLE_OFF;

    if (!con.started)
        return s;
    nvxnu_kpi_spin_lock(con.lock);
    for (i = 0; i < NVGD_CONSOLE_MAX; i++)
        if (con.slot[i].used && con.slot[i].gpu_id == gpu_id)
            s = __atomic_load_n(&con.slot[i].state, __ATOMIC_ACQUIRE);
    nvxnu_kpi_spin_unlock(con.lock);
    return s;
}

#if defined(NVGD_HOST_TEST)
/* Host harness only: replace the four KAPI calls this client makes, and wait for the console thread. */
void nvgd_console_test_set_kapi(const struct NvKmsKapiFunctionsTable *t)
{
    con.kapi.allocateDevice = t->allocateDevice;
    con.kapi.getDeviceResourcesInfo = t->getDeviceResourcesInfo;
    con.kapi.getConnectorInfo = t->getConnectorInfo;
    con.kapi.getDisplays = t->getDisplays;
    con.kapi.getStaticDisplayInfo = t->getStaticDisplayInfo;
    con.kapi.getDynamicDisplayInfo = t->getDynamicDisplayInfo;
    con.kapi.getDisplayMode = t->getDisplayMode;
    con.kapi.freeDevice = t->freeDevice;
    con.kapi.grabOwnership = t->grabOwnership;
    con.kapi.releaseOwnership = t->releaseOwnership;
}

void nvgd_console_test_flush(void)
{
    nvgd_q_flush(&con.q);
}
#endif
