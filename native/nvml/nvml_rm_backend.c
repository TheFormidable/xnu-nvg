/* SPDX-License-Identifier: GPL-3.0-only
 *
 * Stage 149: the NVML backend over the guest RM ABI. It reads each GPU's facts from the real RM through
 * nvg_guest_open/nvg_guest_ioctl_abi, i.e. exactly the path, validations and ownership rules (vfd.c) libcuda's cuInit
 * goes through, in the order libcuda uses on the RTX 5050 (tools/cuinit/runs/s148-abi5h/probe.log):
 *   open /dev/nvidiactl; NV_ESC_CARD_INFO; RM_ALLOC NV01_ROOT_CLIENT;
 *   NV0000 GPU_GET_PROBED_IDS (0x214), GPU_ATTACH_IDS (0x215);
 *   open /dev/nvidiaN, NV_ESC_REGISTER_FD; NV0000 GPU_GET_ID_INFO_V2 (0x205);
 *   RM_ALLOC NV01_DEVICE_0 (self-shared, VAMODE_MULTIPLE_VASPACES: RM makes no VA space) and NV20_SUBDEVICE_0;
 *   NV2080 MC_GET_ARCH_INFO (0x20801701) and GPU_GET_GID_INFO (0x2080014a, ASCII);
 *   RM_FREE subdevice, device, client; close both files.
 * Everything RM allocated for NVML is freed before nvmlInit returns: NVML keeps facts, not RM objects. Nothing is read
 * from anywhere but RM; a failed step is an error, never a filled-in value. */
#include "nvg_nvml.h"
#include "../rm_card.h"
#include "../rm_hierarchy.h"
#include "../rm_register.h"
#include "../rm_root.h"
#include <stdio.h>
#include <string.h>

#define LINUX_O_RDWR 2
#define LINUX_O_CLOEXEC 0x80000
#define CARDS 32u
/* Our object handles inside our own client ('nv' 0x6e76). */
#define H_DEVICE 0x6e760001u
#define H_SUBDEVICE 0x6e760002u

struct rm { struct nvg_nvml_host h; };
static struct rm the_rm;

static int fail(const char *step, int rc, unsigned status, int e) {
    fprintf(stderr, "NVG_NVML_RM step=%s rc=%d status=0x%x errno=%d\n", step, rc, status, e);
    return NVG_NVML_ERROR_UNKNOWN;
}
static int control(const struct nvg_nvml_host *h, int fd, uint32_t client, uint32_t object, uint32_t cmd, void *p, uint32_t size, unsigned *status) {
    struct nvg_rm_control q = { .client = client, .object = object, .cmd = cmd, .params = (uintptr_t)p, .size = size };
    int rc = h->ioctl(fd, (unsigned long)NVG_IOCTL_RM_CONTROL, &q);
    *status = q.status;
    return rc ? -1 : (q.status ? 1 : 0);
}
static int alloc64(const struct nvg_nvml_host *h, int fd, uint32_t root, uint32_t parent, uint32_t object, uint32_t cls, void *p, struct nvg_rm_alloc64 *out) {
    struct nvg_rm_alloc64 a = { .root = root, .parent = parent, .object = object, .cls = cls, .params = (uintptr_t)p };
    int rc = h->ioctl(fd, (unsigned long)NVG_IOCTL_RM_ALLOC64, &a);
    *out = a;
    return rc ? -1 : (a.status ? 1 : 0);
}
static void rm_free(const struct nvg_nvml_host *h, int fd, uint32_t root, uint32_t parent, uint32_t object) {
    struct nvg_rm_free f = { .root = root, .parent = parent, .object = object };
    if (h->ioctl(fd, (unsigned long)NVG_IOCTL_RM_FREE, &f) || f.status)
        fprintf(stderr, "NVG_NVML_RM free object=0x%x status=0x%x errno=%d\n", object, f.status, *h->errno_location());
}

/* One card: every step on its own control file and client. */
struct memory_now { uint64_t total, free_bytes; int status; };
#define FB_TOTAL_RAM_SIZE 8u   /* NV2080_CTRL_FB_INFO_INDEX_TOTAL_RAM_SIZE, KB */
#define FB_HEAP_FREE 0x16u     /* NV2080_CTRL_FB_INFO_INDEX_HEAP_FREE, KB */
struct build_version { char driver[256], version[256], branch[256], title[256]; uint32_t changelist, official; };
_Static_assert(sizeof(struct build_version) == 1032, "NV0000_CTRL_SYSTEM_GET_BUILD_VERSION_V2_PARAMS");
struct bus_pci_info { uint32_t device_id, subsystem_id, revision_id, ext_device_id; };
/* f: the card's facts (nvmlInit). mem: only its memory now (nvmlDeviceGetMemoryInfo); then f is scratch. */
static int read_card(const struct nvg_nvml_host *h, const struct nvg_rm_card *card, struct nvg_nvml_device_facts *f, struct memory_now *mem) {
    memset(f, 0, sizeof *f);
    f->size = sizeof *f; f->gpu_id = card->gpu_id;
    f->pci_vendor = card->pci.vendor_id; f->pci_device = card->pci.device_id; f->pci_domain = card->pci.domain;
    f->pci_bus = card->pci.bus; f->pci_slot = card->pci.slot; f->pci_function = card->pci.function;
    f->arch_status = f->uuid_status = f->name_status = f->pci_status = f->compute_status = f->driver_status = NVG_NVML_ERROR_UNKNOWN;
    int ret = NVG_NVML_ERROR_UNKNOWN, dev = -1, r; unsigned st = 0;
    uint32_t client = 0; int have_device = 0, have_subdevice = 0;
    int ctl = h->open("/dev/nvidiactl", LINUX_O_RDWR | LINUX_O_CLOEXEC, 0);
    if (ctl < 0) return NVG_NVML_ERROR_DRIVER_NOT_LOADED;
    struct nvg_rm_card cards[CARDS];
    memset(cards, 0, sizeof cards);
    if (h->ioctl(ctl, (unsigned long)NVG_CARD_REQUEST(CARDS), cards)) { ret = fail("card_info", -1, 0, *h->errno_location()); goto out; }
    struct nvg_rm_alloc64 a;
    if ((r = alloc64(h, ctl, 0, 0, 0, NVG_ROOT_CLIENT, NULL, &a))) { ret = fail("client", r, a.status, *h->errno_location()); goto out; }
    client = a.object;
    struct nvg_gpu_probed_ids probed; memset(&probed, 0, sizeof probed);
    if ((r = control(h, ctl, client, client, NVG_GPU_PROBED_IDS, &probed, sizeof probed, &st))) { ret = fail("probed_ids", r, st, *h->errno_location()); goto out; }
    int listed = 0;
    for (unsigned k = 0; k < NVG_GPU_IDS_MAX && probed.ids[k] != NVG_GPU_INVALID_ID; k++) if (probed.ids[k] == card->gpu_id) listed = 1;
    if (!listed) { ret = fail("probed_ids_missing_gpu", 0, 0, 0); goto out; }
    struct nvg_gpu_attach_ids attach;
    for (unsigned k = 0; k < NVG_GPU_IDS_MAX; k++) attach.ids[k] = NVG_GPU_INVALID_ID;
    attach.ids[0] = card->gpu_id; attach.failed_id = NVG_GPU_INVALID_ID;
    if ((r = control(h, ctl, client, client, NVG_GPU_ATTACH_IDS, &attach, sizeof attach, &st))) { ret = fail("attach_ids", r, st, *h->errno_location()); goto out; }
    char node[32]; snprintf(node, sizeof node, "/dev/nvidia%u", card->minor_number);
    if ((dev = h->open(node, LINUX_O_RDWR | LINUX_O_CLOEXEC, 0)) < 0) { ret = fail("device_open", -1, 0, *h->errno_location()); goto out; }
    struct nvg_rm_register reg = { .ctl_fd = ctl };
    if (h->ioctl(dev, (unsigned long)NVG_IOCTL_REGISTER_FD, &reg)) { ret = fail("register_fd", -1, 0, *h->errno_location()); goto out; }
    struct nvg_gpu_info info; memset(&info, 0, sizeof info); info.gpu_id = card->gpu_id;
    if ((r = control(h, ctl, client, client, NVG_GPU_ID_INFO, &info, sizeof info, &st))) { ret = fail("id_info", r, st, *h->errno_location()); goto out; }
    struct nvg_device_params dp; memset(&dp, 0, sizeof dp);
    dp.device = info.device; dp.share = client; dp.va_mode = NVG_DEVICE_VAMODE_MULTIPLE;
    if ((r = alloc64(h, ctl, client, client, H_DEVICE, NVG_RM_DEVICE, &dp, &a))) { ret = fail("device", r, a.status, *h->errno_location()); goto out; }
    have_device = 1;
    struct nvg_subdevice_params sp = { .subdevice = info.subdevice };
    if ((r = alloc64(h, ctl, client, H_DEVICE, H_SUBDEVICE, NVG_RM_SUBDEVICE, &sp, &a))) { ret = fail("subdevice", r, a.status, *h->errno_location()); goto out; }
    have_subdevice = 1;
    if (mem) {
        struct nvg_fb_info fb; memset(&fb, 0, sizeof fb); fb.count = 2; fb.entries[0].index = FB_TOTAL_RAM_SIZE; fb.entries[1].index = FB_HEAP_FREE;
        r = control(h, ctl, client, H_SUBDEVICE, NVG_FB_INFO_V2, &fb, sizeof fb, &st);
        if (!r) { mem->total = (uint64_t)fb.entries[0].data << 10; mem->free_bytes = (uint64_t)fb.entries[1].data << 10; mem->status = NVG_NVML_SUCCESS; }
        else fail("fb_info", r, st, *h->errno_location());
        ret = NVG_NVML_SUCCESS; goto out;
    }
    struct nvg_gpu_name gn; memset(&gn, 0, sizeof gn);
    r = control(h, ctl, client, H_SUBDEVICE, NVG_GPU_NAME, &gn, sizeof gn, &st);
    if (!r && memchr(gn.name, 0, sizeof gn.name)) { f->name_status = NVG_NVML_SUCCESS; memcpy(f->name, gn.name, sizeof f->name); }
    else fail("gpu_name", r, st, *h->errno_location());
    struct bus_pci_info bp; memset(&bp, 0, sizeof bp);
    r = control(h, ctl, client, H_SUBDEVICE, 0x20801801u, &bp, sizeof bp, &st);
    if (!r) { f->pci_status = NVG_NVML_SUCCESS; f->pci_device_id = bp.device_id; f->pci_subsystem_id = bp.subsystem_id; }
    else fail("bus_pci_info", r, st, *h->errno_location());
    uint32_t rules = 0;
    r = control(h, ctl, client, H_SUBDEVICE, 0x20800131u, &rules, sizeof rules, &st);
    if (!r && rules <= 3) { f->compute_status = NVG_NVML_SUCCESS; f->compute_mode = rules; }
    else fail("compute_mode_rules", r, st, *h->errno_location());
    static struct build_version bv; memset(&bv, 0, sizeof bv);
    r = control(h, ctl, client, client, 0x13eu, &bv, sizeof bv, &st);
    if (!r && memchr(bv.driver, 0, sizeof f->driver) && bv.driver[0]) { f->driver_status = NVG_NVML_SUCCESS; memcpy(f->driver, bv.driver, strlen(bv.driver) + 1); }
    else fail("build_version", r, st, *h->errno_location());
    struct nvg_arch_info arch; memset(&arch, 0, sizeof arch);
    r = control(h, ctl, client, H_SUBDEVICE, NVG_ARCH_INFO, &arch, sizeof arch, &st);
    if (!r) { f->arch_status = NVG_NVML_SUCCESS; f->rm_arch = arch.architecture; f->rm_impl = arch.implementation; f->rm_revision = arch.revision; }
    else fail("arch_info", r, st, *h->errno_location());
    struct nvg_gid_info gid; memset(&gid, 0, sizeof gid); gid.flags = NVG_GID_FLAGS_ASCII;
    r = control(h, ctl, client, H_SUBDEVICE, NVG_GPU_GID_INFO, &gid, sizeof gid, &st);
    if (!r && memchr(gid.data, 0, sizeof gid.data) && strlen((const char *)gid.data) < sizeof f->uuid && !strncmp((const char *)gid.data, "GPU-", 4)) {
        f->uuid_status = NVG_NVML_SUCCESS; memcpy(f->uuid, gid.data, strlen((const char *)gid.data) + 1);
    } else fail("gid_info", r, st, *h->errno_location());
    ret = NVG_NVML_SUCCESS;
out:
    if (have_subdevice) rm_free(h, ctl, client, H_DEVICE, H_SUBDEVICE);
    if (have_device) rm_free(h, ctl, client, client, H_DEVICE);
    if (client) rm_free(h, ctl, client, client, client);
    if (dev >= 0) h->close(dev);
    h->close(ctl);
    return ret;
}

static int enumerate(void *ctx, struct nvg_nvml_device_facts *out, unsigned cap, unsigned *count) {
    const struct nvg_nvml_host *h = &((struct rm *)ctx)->h;
    *count = 0;
    int ctl = h->open("/dev/nvidiactl", LINUX_O_RDWR | LINUX_O_CLOEXEC, 0);
    if (ctl < 0) { fprintf(stderr, "NVG_NVML_RM /dev/nvidiactl errno=%d\n", *h->errno_location()); return NVG_NVML_ERROR_DRIVER_NOT_LOADED; }
    struct nvg_rm_card cards[CARDS];
    memset(cards, 0, sizeof cards);
    int rc = h->ioctl(ctl, (unsigned long)NVG_CARD_REQUEST(CARDS), cards), e = *h->errno_location();
    h->close(ctl);
    if (rc) return fail("card_info", -1, 0, e);
    unsigned n = 0;
    for (unsigned k = 0; k < CARDS; k++) {
        if (cards[k].valid != 1) continue;
        if (n == cap) return NVG_NVML_ERROR_INSUFFICIENT_SIZE;
        int r = read_card(h, &cards[k], &out[n], NULL);
        if (r) return r;
        n++;
    }
    *count = n;
    return NVG_NVML_SUCCESS;
}

static int memory(void *ctx, uint32_t gpu_id, uint64_t *total, uint64_t *free_bytes) {
    const struct nvg_nvml_host *h = &((struct rm *)ctx)->h;
    int ctl = h->open("/dev/nvidiactl", LINUX_O_RDWR | LINUX_O_CLOEXEC, 0);
    if (ctl < 0) return NVG_NVML_ERROR_DRIVER_NOT_LOADED;
    struct nvg_rm_card cards[CARDS];
    memset(cards, 0, sizeof cards);
    int rc = h->ioctl(ctl, (unsigned long)NVG_CARD_REQUEST(CARDS), cards), e = *h->errno_location();
    h->close(ctl);
    if (rc) return fail("card_info", -1, 0, e);
    for (unsigned k = 0; k < CARDS; k++) {
        if (cards[k].valid != 1 || cards[k].gpu_id != gpu_id) continue;
        struct nvg_nvml_device_facts scratch; struct memory_now m = { 0, 0, NVG_NVML_ERROR_UNKNOWN };
        int r = read_card(h, &cards[k], &scratch, &m);
        if (r) return r;
        if (m.status) return m.status;
        *total = m.total; *free_bytes = m.free_bytes;
        return NVG_NVML_SUCCESS;
    }
    return NVG_NVML_ERROR_GPU_IS_LOST;
}

int nvg_nvml_rm_backend(const struct nvg_nvml_host *host, struct nvg_nvml_backend *out) {
    if (!host || !out || host->abi != NVG_NVML_HOST_ABI || !host->open || !host->ioctl || !host->close || !host->errno_location) return 22;
    the_rm.h = *host;
    *out = (struct nvg_nvml_backend){ .abi = NVG_NVML_BACKEND_ABI, .name = "rm-guest-abi", .ctx = &the_rm, .enumerate = enumerate, .memory = memory };
    return 0;
}
