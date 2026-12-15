/*
 * XNU layer for NVIDIA's RM (K0e): printing, debug level, assertions and the stub marker.
 *
 * Linux's rules (kernel-open/nvidia/os-interface.c), observed and rewritten:
 *  - nv_printf prints when debuglevel >= ((cur_debuglevel >> 4) & 3); cur_debuglevel starts at 0xffffffff, so by
 *    default only warnings and errors are printed, and the registry key ResmanDebugLevel can change it;
 *  - the RM's messages carry their own "NVRM: " prefix, and the RM prints its Xid lines itself through nv_printf,
 *    so the "NVRM: Xid" lines the guard watches look the same as on Linux;
 *  - nv_log_error only feeds a Linux tracepoint and an optional callback, neither of which exists here.
 *
 * One formatting buffer, guarded by a spin lock with interrupts disabled, as Linux does with nv_error_string.
 *
 * K-UVM §10: every message nvxnu_kpi_log prints (the RM's, and ukc's printk for nvidia-uvm) is also kept in a ring of
 * NVXNU_LOG_RING bytes that the GPU service publishes as its xnvg-log property, so a K1 boot can be read back with
 * ioreg even when the unified log does not show the kernel's lines (as in the U4 boot).
 */
#include "os-interface.h"
#include "nv.h"
#include "nvxnu_internal.h"
#include "nvxnu_glue.h"
#include "nvxnu_lograte.h"

NV_STATUS NV_API_CALL rm_read_registry_dword(nvidia_stack_t *, nv_state_t *, const char *, NvU32 *);

#define NVXNU_LOG_BUFFER 1024

static NvU32 cur_debuglevel = 0xffffffff;
static char  log_buffer[NVXNU_LOG_BUFFER];
static void *log_lock;
static struct nvxnu_lograte lograte;   /* under log_lock: pacing of IOLog and the Xid totals (nvxnu_lograte.h) */

static struct {
    void         *lock;   /* NULL before nvxnu_log_init: the single-threaded load path */
    unsigned int  start, len;
    char          buf[NVXNU_LOG_RING];
} ring;

static int log_lock_take(void)
{
    int prev = nvxnu_kpi_set_interrupts(0);

    if (log_lock == NULL) {
        /* Before nvxnu_log_init: single-threaded load path. */
        return prev;
    }
    nvxnu_kpi_spin_lock(log_lock);
    return prev;
}

static void log_lock_drop(int prev)
{
    if (log_lock != NULL)
        nvxnu_kpi_spin_unlock(log_lock);
    nvxnu_kpi_set_interrupts(prev);
}

int nvxnu_log_init(void)
{
    if (log_lock == NULL)
        log_lock = nvxnu_kpi_spin_alloc();
    if (ring.lock == NULL)
        ring.lock = nvxnu_kpi_spin_alloc();
    return log_lock != NULL && ring.lock != NULL ? 0 : -1;
}

/* Any context: interrupts off around the lock, since a message from an interrupt may land on a CPU that holds it. */
void nvxnu_log_ring_put(const char *text)
{
    unsigned int n = 0, i;
    int prev;

    if (text == NULL)
        return;
    while (text[n] != '\0')
        n++;
    if (n == 0)
        return;
    if (n > NVXNU_LOG_RING) {
        text += n - NVXNU_LOG_RING;
        n = NVXNU_LOG_RING;
    }
    prev = nvxnu_kpi_set_interrupts(0);
    if (ring.lock != NULL)
        nvxnu_kpi_spin_lock(ring.lock);
    for (i = 0; i < n; i++) {
        if (ring.len == NVXNU_LOG_RING) {   /* full: the oldest byte goes */
            ring.start = (ring.start + 1) % NVXNU_LOG_RING;
            ring.len--;
        }
        ring.buf[(ring.start + ring.len) % NVXNU_LOG_RING] = text[i];
        ring.len++;
    }
    if (ring.lock != NULL)
        nvxnu_kpi_spin_unlock(ring.lock);
    nvxnu_kpi_set_interrupts(prev);
}

/* The ring's text, oldest first, NUL-terminated; when it does not fit, the newest size - 1 bytes. Returns the length. */
unsigned int nvxnu_log_ring_copy(char *buf, unsigned int size)
{
    unsigned int n, skip, i;
    int prev;

    if (buf == NULL || size == 0)
        return 0;
    prev = nvxnu_kpi_set_interrupts(0);
    if (ring.lock != NULL)
        nvxnu_kpi_spin_lock(ring.lock);
    n = ring.len < size - 1 ? ring.len : size - 1;
    skip = ring.len - n;
    for (i = 0; i < n; i++)
        buf[i] = ring.buf[(ring.start + skip + i) % NVXNU_LOG_RING];
    buf[n] = '\0';
    if (ring.lock != NULL)
        nvxnu_kpi_spin_unlock(ring.lock);
    nvxnu_kpi_set_interrupts(prev);
    return n;
}

int nvxnu_vlogf(const char *prefix, const char *fmt, __builtin_va_list ap)
{
    int n = 0, used = 0;
    int prev = log_lock_take();

    if (prefix != NULL) {
        while (prefix[used] != '\0' && used < NVXNU_LOG_BUFFER - 1) {
            log_buffer[used] = prefix[used];
            used++;
        }
        log_buffer[used] = '\0';
    }
    n = nvxnu_kpi_vsnprintf(log_buffer + used, NVXNU_LOG_BUFFER - used, fmt, ap);
    unsigned int dropped = 0;
    if (nvxnu_lograte_admit(&lograte, log_buffer, nvxnu_kpi_uptime_ns(), &dropped)) {
        if (dropped) {
            char note[96];
            os_snprintf(note, sizeof note, "NVRM-xnu: %u log lines not printed (more than %u a second; all are in xnvg-log)\n",
                               dropped, NVXNU_LOG_PER_S);
            nvxnu_kpi_log(note);
        }
        nvxnu_kpi_log(log_buffer);
    } else {
        nvxnu_log_ring_put(log_buffer);   /* not printed, still kept for ioreg */
    }
    log_lock_drop(prev);
    return n;
}

void nvxnu_logf(const char *fmt, ...)
{
    __builtin_va_list ap;

    __builtin_va_start(ap, fmt);
    nvxnu_vlogf(NULL, fmt, ap);
    __builtin_va_end(ap);
}

void nvxnu_stub_hit(const char *fn)
{
    nvxnu_logf("NVRM-xnu: STUB %s\n", fn);
}

int NV_API_CALL nv_printf(NvU32 debuglevel, const char *printf_format, ...)
{
    __builtin_va_list ap;
    int n = 0;

    if (debuglevel < ((cur_debuglevel >> 4) & 0x3))
        return 0;
    if (printf_format[0] == '\0')
        return 0;
    __builtin_va_start(ap, printf_format);
    n = nvxnu_vlogf(NULL, printf_format, ap);
    __builtin_va_end(ap);
    return n;
}

void NV_API_CALL out_string(const char *str)
{
    nvxnu_logf("%s", str);
}

NvS32 NV_API_CALL os_snprintf(char *buf, NvU32 size, const char *fmt, ...)
{
    __builtin_va_list ap;
    int n;

    __builtin_va_start(ap, fmt);
    n = nvxnu_kpi_vsnprintf(buf, size, fmt, ap);
    __builtin_va_end(ap);
    return n;
}

/* Linux prefixes "<driver> <PCI address>: " like dev_printk; 0 when there is no device, as on Linux. */
int NV_API_CALL nv_dev_vprintf(struct nv_state_t *nv, NV_LOG_LEVEL level, const char *printf_format, va_list arglist)
{
    char prefix[48];
    __builtin_va_list copy;
    int n;

    (void)level;
    if (nv == NULL)
        return 0;
    os_snprintf(prefix, sizeof(prefix), "nvidia %04x:%02x:%02x.%x: ", nv->pci_info.domain, nv->pci_info.bus,
                nv->pci_info.slot, nv->pci_info.function);
    __builtin_va_copy(copy, arglist);
    n = nvxnu_vlogf(prefix, printf_format, copy);
    __builtin_va_end(copy);
    return n;
}

NV_STATUS NV_API_CALL nv_log_error(nv_state_t *nv, NvU32 error_number, const char *format, va_list ap)
{
    (void)nv; (void)error_number; (void)format; (void)ap;
    return NV_OK;
}

void NV_API_CALL os_dbg_init(void)
{
    NvU32 level;

    if (rm_read_registry_dword(NULL, NULL, "ResmanDebugLevel", &level) == NV_OK && level != (NvU32)~0)
        cur_debuglevel = level;
}

void NV_API_CALL os_dbg_set_level(NvU32 new_debuglevel)
{
    nv_printf(NV_DBG_SETUP, "NVRM: Changing debuglevel from 0x%x to 0x%x\n", cur_debuglevel, new_debuglevel);
    cur_debuglevel = new_debuglevel;
}

/* Linux only breaks into a kernel debugger when one is built in and NVreg_EnableDbgBreakpoint is set; a release
 * macOS kernel has no attached debugger, so this does nothing, as on a default Linux system. */
void NV_API_CALL os_dbg_breakpoint(void)
{
}

void NV_API_CALL os_dump_stack(void)
{
    nvxnu_kpi_backtrace("NVRM-xnu: os_dump_stack");
}

void NV_API_CALL os_bug_check(NvU32 bugCode, const char *bugCodeStr)
{
    (void)bugCode;
    nvxnu_kpi_panic(bugCodeStr);
}

/* Linux implements both as empty functions (os-interface.c). */
void NV_API_CALL os_add_record_for_crashLog(void *pbuffer, NvU32 size)
{
    (void)pbuffer; (void)size;
}

void NV_API_CALL os_delete_record_for_crashLog(void *pbuffer)
{
    (void)pbuffer;
}

/* Xid totals for the GPU service's xnvg-xid property (audit 15-dic R3) */
void nvxnu_log_xid(unsigned long long *total, unsigned int *last, unsigned long long *last_ns, unsigned long long *dropped)
{
    int prev = log_lock_take();
    *total = lograte.xid_total; *last = lograte.xid_last; *last_ns = lograte.xid_last_ns; *dropped = lograte.dropped_total;
    log_lock_drop(prev);
}
