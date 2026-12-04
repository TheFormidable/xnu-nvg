/* SPDX-License-Identifier: Apache-2.0
 *
 * RMT adapter fable-v0 (design 04, migration 08 M1): the RMT operations over the fork's NVRM.kext, as one function
 * table (struct rmt_adapter in include/rmt_abi.h). vfd (native/nvrm_backend.c) reaches the kext only through this
 * file, except for SURF_VRAM/SURF_DIRTY (RMT R9, outside the RM allowlist). test_rmt_fable.c is the conformance run.
 *
 * NVRM user client (IOService "NVRM"):
 *   open type 0 control, type 1 device       selector 1  RM escape: scalar in = escape number, struct in/out = argument
 *   selector 2  client index (one scalar out) selector 6  event wait: in {seen, sleep us <= 100 ms},
 *   selector 7  capability word                            out bits 0-31 count, bits 32-39 reason
 *   selector 8  forget a mapping token        clientMemoryForType(token): map RM memory into the process
 *
 * Rules: no escape outside rmt_ioctls[] (exact size, or a whole number of elements for card info) reaches the kernel;
 * errors are positive Linux errno; nothing runs as root; no operation is emulated when the kernel lacks it. */
#include "../include/rmt_abi.h"
#include <errno.h>
#include <string.h>

/* The escape and size check is pure data and is the same on every host. */
const struct rmt_ioctl *rmt_fable_escape_entry(uint32_t escape, size_t size) {
    for (size_t i = 0; i < rmt_ioctl_count; i++) {
        const struct rmt_ioctl *e = &rmt_ioctls[i];
        if (e->escape != escape) continue;
        if (e->kind & RMT_IOCTL_VARIABLE) {
            if (size && size % e->size == 0 && size / e->size <= 128) return e;
        } else if (size == e->size) {
            return e;
        }
    }
    return NULL;
}

#ifdef __APPLE__
#include <IOKit/IOKitLib.h>
#include <mach/mach.h>
#include <stdio.h>
#include <unistd.h>

#define FABLE_SEL_ESCAPE 1u
#define FABLE_SEL_INDEX 2u
#define FABLE_SEL_EVENT_WAIT 6u
#define FABLE_SEL_CAPS 7u
#define FABLE_SEL_FORGET 8u
#define FABLE_CAP_TOKEN_MAP 0x1u
#define FABLE_CAP_EVENT_REASON 0x2u
#define FABLE_EVENT_WAIT_MAX_US 100000u
#define FABLE_ESC_CHECK_VERSION 210u
#define FABLE_ESC_CARD_INFO 200u
#define FABLE_VERSION_QUERY 50u

static int note(void *ctx, kern_return_t kr, int rc) {
    if (ctx) ((struct rmt_fable_ctx *)ctx)->status = (uint32_t)kr;
    return rc;
}

static int fable_open(void *ctx, int device, uintptr_t *conn) {
    if (!conn || (device != 0 && device != 1)) return EINVAL;
    if (geteuid() == 0) return EACCES;
    io_iterator_t it = IO_OBJECT_NULL;
    kern_return_t kr = IOServiceGetMatchingServices(kIOMainPortDefault, IOServiceMatching("NVRM"), &it);
    if (kr != KERN_SUCCESS) return note(ctx, kr, ENODEV);
    io_service_t svc = IOIteratorNext(it), extra = IOIteratorNext(it);
    IOObjectRelease(it);
    if (extra) IOObjectRelease(extra);
    if (!svc || extra) { if (svc) IOObjectRelease(svc); return ENODEV; }   /* exactly one NVRM service */
    io_connect_t c = IO_OBJECT_NULL;
    kr = IOServiceOpen(svc, mach_task_self(), (uint32_t)device, &c);
    IOObjectRelease(svc);
    if (kr != KERN_SUCCESS || c == IO_OBJECT_NULL) return note(ctx, kr, EACCES);
    *conn = (uintptr_t)c;
    return 0;
}

static int fable_close(void *ctx, uintptr_t conn) {
    if (!conn) return EINVAL;
    kern_return_t kr = IOServiceClose((io_connect_t)conn);
    return kr == KERN_SUCCESS ? 0 : note(ctx, kr, EIO);
}

static int fable_rm(void *ctx, uintptr_t conn, uint32_t escape, void *arg, size_t size) {
    if (!conn || !arg) return EINVAL;
    if (!rmt_fable_escape_entry(escape, size)) return EPERM;     /* never reaches the kernel */
    const uint64_t command = escape;
    size_t length = size;
    kern_return_t kr = IOConnectCallMethod((io_connect_t)conn, FABLE_SEL_ESCAPE, &command, 1, arg, size, NULL, NULL,
                                           arg, &length);
    if (kr != KERN_SUCCESS || length != size) return note(ctx, kr, EIO);
    return 0;
}

static int fable_client_index(void *ctx, uintptr_t conn, uint32_t *out) {
    uint64_t value = 0;
    uint32_t count = 1;
    if (!out) return EINVAL;
    kern_return_t kr = IOConnectCallScalarMethod((io_connect_t)conn, FABLE_SEL_INDEX, NULL, 0, &value, &count);
    if (kr != KERN_SUCCESS || count != 1 || value > INT32_MAX) return note(ctx, kr, EIO);
    *out = (uint32_t)value;
    return 0;
}

int rmt_fable_caps_word(void *ctx, uintptr_t conn, uint64_t *word) {
    uint32_t count = 1;
    if (!conn || !word) return EINVAL;
    kern_return_t kr = IOConnectCallScalarMethod((io_connect_t)conn, FABLE_SEL_CAPS, NULL, 0, word, &count);
    return kr == KERN_SUCCESS && count == 1 ? 0 : note(ctx, kr, EIO);
}

/* R2: transport version and bits from selector 7; RM version and the GPU from escapes that are on the allowlist. */
static int fable_caps(void *ctx, uintptr_t conn, struct rmt_caps *out) {
    if (!out) return EINVAL;
    memset(out, 0, sizeof *out);
    uint64_t word = 0;
    int rc = rmt_fable_caps_word(ctx, conn, &word);
    if (rc) return rc;
    out->version_major = RMT_VERSION_MAJOR;
    out->version_minor = RMT_VERSION_MINOR;
    if (word & FABLE_CAP_TOKEN_MAP) out->bits |= RMT_CAP_TOKEN_MAP;
    if (word & FABLE_CAP_EVENT_REASON) out->bits |= RMT_CAP_EVENT_REASON;
    struct { uint32_t cmd, reply; char version[64]; } v = { FABLE_VERSION_QUERY, 0, { 0 } };
    if ((rc = fable_rm(ctx, conn, FABLE_ESC_CHECK_VERSION, &v, sizeof v))) return rc;
    memcpy(out->rm_version, v.version, sizeof out->rm_version - 1);
    /* Card info as the Linux ABI lays it out (72 bytes per card; PCI vendor/device at offsets 12/14). One card, the
     * size nvrm_backend.c already uses with this kext; asking for more is a separate check on the Mac. */
    uint8_t card[72];
    memset(card, 0, sizeof card);
    if ((rc = fable_rm(ctx, conn, FABLE_ESC_CARD_INFO, card, sizeof card))) return rc;
    if (card[0]) {
        out->gpu_count = 1;
        out->pci_vendor = (uint32_t)card[12] | (uint32_t)card[13] << 8;
        out->pci_device = (uint32_t)card[14] | (uint32_t)card[15] << 8;
    }
    return 0;
}

/* Undo a mapping: unmap, then tell the kext to forget the token (only once the unmap succeeded). */
static int fable_unmap_token(void *ctx, uintptr_t conn, uint32_t token, uint64_t address) {
    int rc = 0;
    if (address) {
        kern_return_t kr = IOConnectUnmapMemory64((io_connect_t)conn, token, mach_task_self(), address);
        if (kr != KERN_SUCCESS) rc = note(ctx, kr, EIO);
    }
    if (rc) return rc;                    /* the token stays known while its mapping may still be live */
    uint64_t t = token;
    kern_return_t kr = IOConnectCallScalarMethod((io_connect_t)conn, FABLE_SEL_FORGET, &t, 1, NULL, NULL);
    return kr == KERN_SUCCESS ? 0 : note(ctx, kr, EIO);
}

static int fable_map(void *ctx, uintptr_t conn, uint32_t token, uint64_t length, uint32_t flags, uint64_t *address) {
    uint64_t word = 0;
    if (!conn || !address || !length || (flags & ~RMT_MAP_FLAGS) || length > UINT64_MAX - 4095u) return EINVAL;
    int rc = rmt_fable_caps_word(ctx, conn, &word);
    if (rc) return rc;
    if (!(word & FABLE_CAP_TOKEN_MAP)) return EOPNOTSUPP;
    mach_vm_address_t addr = 0;
    mach_vm_size_t len = 0;
    IOOptionBits options = kIOMapAnywhere | ((flags & RMT_MAP_READ_ONLY) ? kIOMapReadOnly : 0);
    kern_return_t kr = IOConnectMapMemory64((io_connect_t)conn, token, mach_task_self(), &addr, &len, options);
    if (kr != KERN_SUCCESS) return note(ctx, kr, EIO);
    const uint64_t rounded = (length + 4095u) & ~UINT64_C(4095);
    const int size_ok = len == length || ((flags & RMT_MAP_PAGE_ROUNDED) && len == rounded);
    if (!addr || !size_ok || addr > UINTPTR_MAX - rounded) {   /* never hand out a mapping of another size */
        /* IOKit succeeded and the size was wrong: status stays 0 unless undoing the mapping fails too. */
        if (!fable_unmap_token(ctx, conn, token, addr) && ctx) ((struct rmt_fable_ctx *)ctx)->status = 0;
        return EIO;
    }
    *address = addr;
    return 0;
}

static int fable_unmap(void *ctx, uintptr_t conn, uint32_t token, uint64_t address, uint64_t length) {
    (void)length;
    if (!conn || !address) return EINVAL;
    return fable_unmap_token(ctx, conn, token, address);
}

static int fable_event_wait(void *ctx, uintptr_t conn, uint32_t seen, uint32_t timeout_us, uint32_t *count, uint32_t *reason) {
    if (!count || timeout_us > FABLE_EVENT_WAIT_MAX_US) return EINVAL;
    uint64_t in[2] = { seen, timeout_us }, value = 0;
    uint32_t n = 1;
    kern_return_t kr = IOConnectCallScalarMethod((io_connect_t)conn, FABLE_SEL_EVENT_WAIT, in, 2, &value, &n);
    if (kr != KERN_SUCCESS || n != 1) return note(ctx, kr, EIO);
    *count = (uint32_t)value;
    if (reason) *reason = (uint32_t)((value >> 32) & 0xffu);   /* 0 on a kext without RMT_CAP_EVENT_REASON */
    return 0;
}

/* R8-R11 stay NULL: fable-v0 offers them only on the NVK path today (design 04 §3). */
const struct rmt_adapter rmt_fable_v0 = {
    .name = "fable-v0",
    .open = fable_open,
    .close = fable_close,
    .caps = fable_caps,
    .rm = fable_rm,
    .client_index = fable_client_index,
    .map = fable_map,
    .unmap = fable_unmap,
    .event_wait = fable_event_wait,
};
#endif
