#include <stdlib.h>
/*
 * D-K14: run the NVIDIA side of the XNU layer on the host and compare each return code with what Linux's
 * kernel-open returns for the same call in the same context (thread, interrupts disabled, inside rm_isr).
 * Only return codes and observable effects are checked; nothing simulates a GPU or the RM.
 */
#include "os-interface.h"
#include "nv.h"
#include "nvxnu_internal.h"
#include "nvg_rm_ptrs.h"
#include "nvxnu_state.h"
#include "nvxnu_glue.h"
#include "events/gpu/gpu_event_defs.h"
#include "nv-caps.h"
#include <pthread.h>
#include <unistd.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

extern char nvxnu_host_log[];
extern size_t nvxnu_host_log_len;
extern int nvxnu_host_superuser;
extern unsigned int nvxnu_host_euid;
extern const char *nvxnu_host_registry_dwords;
extern unsigned char nvxnu_host_pci_cfg[4096];
extern unsigned char nvxnu_host_bridge_cfg[4096];
extern unsigned long long nvxnu_host_used_base[4], nvxnu_host_used_size[4];
extern int nvxnu_host_pci_present, nvxnu_host_notebook;
extern unsigned char nvxnu_host_pci_cfg_audio[4096];
extern int nvxnu_host_pci_audio_present;
extern unsigned long long nvxnu_host_console_phys;
extern unsigned long long nvxnu_host_range_phys[6], nvxnu_host_range_size[6];
extern int nvxnu_host_console_mode, nvxnu_host_console_silenced, nvxnu_host_rmcons;
extern const char *nvxnu_host_fw_dir;
extern int nvxnu_host_files_live;
extern char nvxnu_host_last_crumb[96];
extern int nvxnu_host_mem_live, nvxnu_host_maps_live, nvxnu_host_wired_live, nvxnu_host_dma_live;
extern int nvxnu_host_mem_last_contig, nvxnu_host_mem_last_cache, nvxnu_host_mem_fail_after;
extern int nvxnu_host_mem_phys_calls;
extern unsigned long long nvxnu_host_mem_run_pages;
extern unsigned long long nvxnu_host_mem_last_mask, nvxnu_host_mem_last_align, nvxnu_host_dma_offset;
NvBool NV_API_CALL rm_disable_iomap_wc(void) { return NV_FALSE; }  /* test-only: the RM's answer (osapi.c) */

/* Test-only: the registry read os_dbg_init makes. The real one is the RM's (osapi.c). */
int nvxnu_test_enable_msi;  /* test_device.c: the EnableMSI key the device start reads */
NV_STATUS NV_API_CALL rm_read_registry_dword(nvidia_stack_t *sp, nv_state_t *nv, const char *k, NvU32 *d)
{
    (void)sp; (void)nv;
    if (nvxnu_test_enable_msi && strcmp(k, "EnableMSI") == 0) {
        *d = 1;
        return NV_OK;
    }
    return NV_ERR_OBJECT_NOT_FOUND;
}
void nvxnu_test_device(int *pass, int *fail);  /* test_device.c: module and device life (K0f) */

/* Test-only recorders for the RM registry entry points os_registry_init calls (the real ones are in osapi.c). */
static const char *parsed_option_string;
static unsigned int dwords_written;
void NV_API_CALL rm_parse_option_string(nvidia_stack_t *sp, const char *s) { (void)sp; parsed_option_string = s; }
NV_STATUS NV_API_CALL rm_write_registry_dword(nvidia_stack_t *sp, nv_state_t *nv, const char *k, NvU32 v)
{
    (void)sp; (void)nv; (void)k; (void)v;
    dwords_written++;
    return NV_OK;
}
NV_STATUS NV_API_CALL rm_write_registry_string(nvidia_stack_t *sp, nv_state_t *nv, const char *k, const char *v, NvU32 n)
{
    (void)sp; (void)nv; (void)k; (void)v; (void)n;
    return NV_OK;
}

/* Test-only recorders for the RM timer entry points (the real ones are in osapi.c). */
static volatile int nano_calls, rc_calls, cb_could_sleep = -1;
NV_STATUS NV_API_CALL rm_run_nano_timer_callback(nvidia_stack_t *sp, nv_state_t *nv, void *ev)
{
    (void)sp; (void)nv; (void)ev;
    cb_could_sleep = os_semaphore_may_sleep();
    nano_calls++;
    return NV_OK;
}
NV_STATUS NV_API_CALL rm_run_rc_callback(nvidia_stack_t *sp, nv_state_t *nv)
{
    (void)sp; (void)nv;
    rc_calls++;
    return NV_OK;
}

/* Test-only recorder for the RM work item entry point (the real one is in osapi.c). The data is a work_rec. */
typedef struct { int seq; NvBool flush_seen; NV_STATUS self_flush; NvU64 thread; NvBool self_flush_try; } work_rec;
static volatile int work_seq;
static struct os_work_queue *self_flush_queue;
void NV_API_CALL rm_execute_work_item(nvidia_stack_t *sp, void *data)
{
    work_rec *r = data;
    (void)sp;
    nvxnu_kpi_sleep_ms(1);
    r->seq = ++work_seq;
    r->flush_seen = os_is_queue_flush_ongoing(self_flush_queue);
    (void)os_get_current_thread(&r->thread);
    if (r->self_flush_try)
        r->self_flush = os_flush_work_queue(self_flush_queue, NV_FALSE);
}

static int pass, fail;
#define CHECK(cond, what) do { if (cond) pass++; else { fail++; printf("FAIL %s:%d %s\n", __FILE__, __LINE__, what); } } while (0)
#define EXPECT(expr, code) CHECK((expr) == (code), #expr " == " #code)

static void log_reset(void) { nvxnu_host_log_len = 0; nvxnu_host_log[0] = 0; }

static void cfg_put32(unsigned int off, NvU32 v)
{
    unsigned int i;
    for (i = 0; i < 4; i++) nvxnu_host_pci_cfg[off + i] = (unsigned char)(v >> (8 * i));
}

/* An extended capability chain: AER at 0x100 -> NVIDIA DVSEC (id dvsec_id, length len) at 0x140 holding pdi. */
static void cfg_chain(NvU16 dvsec_id, NvU32 len, NvU64 pdi)
{
    memset(nvxnu_host_pci_cfg + 0x100, 0, 0xf00);
    cfg_put32(0x100, 0x0001u | (1u << 16) | (0x140u << 20));
    cfg_put32(0x140, 0x0023u | (1u << 16) | (0u << 20));
    cfg_put32(0x144, 0x10deu | (1u << 16) | (len << 20));
    cfg_put32(0x148, dvsec_id);
    cfg_put32(0x14c, (NvU32)pdi);
    cfg_put32(0x150, (NvU32)(pdi >> 32));
}

static void *sema_holder;
static void *up_later(void *arg) { (void)arg; nvxnu_kpi_sleep_ms(20); os_release_semaphore(sema_holder); return NULL; }
static os_wait_queue *wq;
static void *wake_later(void *arg) { (void)arg; nvxnu_kpi_sleep_ms(20); os_wake_up(wq); return NULL; }

struct cancel_wait { nvxnu_file_t *f; int r; };
static void *cancel_waiter(void *arg)
{
    struct cancel_wait *cw = arg;

    cw->r = nvxnu_file_wait_event(cw->f, 30000000000ull);
    return NULL;
}

int main(void)
{
    void *p = NULL, *q = NULL, *m, *s, *rw, *sl;
    char *end;
    char buf[8];
    NvU64 t0, irq;
    pthread_t th;

    CHECK(nvxnu_layer_init() == 0, "layer init");

    /* os_alloc_mem: os-interface.c */
    EXPECT(os_alloc_mem(NULL, 16), NV_ERR_INVALID_ARGUMENT);
    EXPECT(os_alloc_mem(&p, ~0ull), NV_ERR_INVALID_ARGUMENT);
    CHECK(p == NULL, "out pointer cleared on failure");
    EXPECT(os_alloc_mem(&p, 100), NV_OK);
    memset(p, 0xab, 100);
    nvxnu_kpi_set_interrupts(0);                       /* atomic: Linux uses kmalloc(GFP_ATOMIC) */
    EXPECT(os_alloc_mem(&q, 1000), NV_OK);
    EXPECT(os_alloc_mem(&m, 200000), NV_ERR_NO_MEMORY); /* beyond the atomic pool: fails, never blocks */
    os_free_mem(p);                                    /* heap block freed in atomic context: deferred */
    os_free_mem(q);
    nvxnu_kpi_set_interrupts(1);
    {
        struct nvxnu_counters c;
        nvxnu_get_counters(&c);
        CHECK(c.atomic_allocs == 1 && c.atomic_too_big == 1 && c.deferred_frees == 1, "atomic counters");
        CHECK(c.pool_in_use_bytes == 0, "pool returned");
    }
    EXPECT(os_alloc_mem(&p, 1 << 20), NV_OK);          /* thread context drains the deferred free */
    os_free_mem(p);
    {   /* a burst in atomic context empties the 8 KiB class; the next thread-context call adds an arena to it */
        void *blk[40];
        int n = 0, k;
        struct nvxnu_counters c;
        nvxnu_kpi_set_interrupts(0);
        while (n < 40 && os_alloc_mem(&blk[n], 6000) == NV_OK) n++;
        nvxnu_kpi_set_interrupts(1);
        CHECK(n == 16, "the 8 KiB class holds 16 blocks at load");
        EXPECT(os_alloc_mem(&p, 64), NV_OK);           /* thread context: grows the low class */
        os_free_mem(p);
        nvxnu_get_counters(&c);
        CHECK(c.pool_grows == 1, "one arena grown");
        nvxnu_kpi_set_interrupts(0);
        while (n < 40 && os_alloc_mem(&blk[n], 6000) == NV_OK) n++;
        nvxnu_kpi_set_interrupts(1);
        CHECK(n == 32, "the grown arena serves atomic context");
        for (k = 0; k < n; k++) os_free_mem(blk[k]);
        EXPECT(os_alloc_mem(&p, 64), NV_OK);           /* full again: nothing more grows */
        os_free_mem(p);
        nvxnu_get_counters(&c);
        CHECK(c.pool_grows == 1 && c.pool_in_use_bytes == 0, "no growth while the class is full");
    }

    /* mutex: os_acquire_mutex refuses in atomic, cond_acquire refuses in atomic and retries when held */
    EXPECT(os_alloc_mutex(&m), NV_OK);
    EXPECT(os_acquire_mutex(m), NV_OK);
    EXPECT(os_cond_acquire_mutex(m), NV_ERR_TIMEOUT_RETRY);
    os_release_mutex(m);
    nvxnu_kpi_set_interrupts(0);
    EXPECT(os_acquire_mutex(m), NV_ERR_INVALID_REQUEST);
    EXPECT(os_cond_acquire_mutex(m), NV_ERR_INVALID_REQUEST);
    nvxnu_kpi_set_interrupts(1);
    nvxnu_kpi_isr_enter();
    EXPECT(os_acquire_mutex(m), NV_ERR_INVALID_REQUEST);
    CHECK(os_semaphore_may_sleep() == NV_FALSE, "may_sleep false inside rm_isr");
    nvxnu_kpi_isr_exit();
    CHECK(os_semaphore_may_sleep() == NV_TRUE, "may_sleep true in thread");
    os_free_mutex(m);

    /* semaphore: cond_acquire works in atomic (down_trylock), down blocks until up */
    s = os_alloc_semaphore(0);
    CHECK(s != NULL, "semaphore");
    nvxnu_kpi_set_interrupts(0);
    EXPECT(os_cond_acquire_semaphore(s), NV_ERR_TIMEOUT_RETRY);
    EXPECT(os_acquire_semaphore(s), NV_ERR_INVALID_REQUEST);
    EXPECT(os_release_semaphore(s), NV_OK);
    EXPECT(os_cond_acquire_semaphore(s), NV_OK);
    nvxnu_kpi_set_interrupts(1);
    sema_holder = s;
    t0 = nvxnu_kpi_uptime_ns();
    pthread_create(&th, NULL, up_later, NULL);
    EXPECT(os_acquire_semaphore(s), NV_OK);
    CHECK(nvxnu_kpi_uptime_ns() - t0 >= 15000000ull, "down waited for up");
    pthread_join(th, NULL);
    os_free_semaphore(s);

    /* rwlock */
    rw = os_alloc_rwlock();
    CHECK(rw != NULL, "rwlock");
    EXPECT(os_acquire_rwlock_write(rw), NV_OK);
    EXPECT(os_cond_acquire_rwlock_read(rw), NV_ERR_TIMEOUT_RETRY);
    os_release_rwlock_write(rw);
    EXPECT(os_cond_acquire_rwlock_read(rw), NV_OK);
    EXPECT(os_cond_acquire_rwlock_write(rw), NV_ERR_TIMEOUT_RETRY);
    os_release_rwlock_read(rw);
    nvxnu_kpi_set_interrupts(0);
    EXPECT(os_acquire_rwlock_read(rw), NV_ERR_INVALID_REQUEST);
    EXPECT(os_acquire_rwlock_write(rw), NV_ERR_INVALID_REQUEST);
    nvxnu_kpi_set_interrupts(1);
    os_free_rwlock(rw);

    /* spinlock: returns EFLAGS.IF of the caller, disables interrupts, release restores them */
    EXPECT(os_alloc_spinlock(&sl), NV_OK);
    irq = os_acquire_spinlock(sl);
    CHECK(irq == 0x200 && !nvxnu_kpi_interrupts_enabled(), "spinlock saves IF and disables interrupts");
    CHECK(os_semaphore_may_sleep() == NV_FALSE, "no sleeping under a spin lock");
    os_release_spinlock(sl, irq);
    CHECK(nvxnu_kpi_interrupts_enabled(), "spinlock release restores interrupts");
    nvxnu_kpi_set_interrupts(0);
    irq = os_acquire_spinlock(sl);
    CHECK(irq == 0, "IF clear when taken with interrupts off");
    os_release_spinlock(sl, irq);
    CHECK(!nvxnu_kpi_interrupts_enabled(), "stays off");
    nvxnu_kpi_set_interrupts(1);
    os_free_spinlock(sl);

    /* wait queue = completion + complete_all: a wake before the wait is not lost */
    EXPECT(os_alloc_wait_queue(&wq), NV_OK);
    pthread_create(&th, NULL, wake_later, NULL);
    os_wait_uninterruptible(wq);
    pthread_join(th, NULL);
    os_wait_uninterruptible(wq);                       /* already completed: returns at once */
    os_free_wait_queue(wq);

    /* delays: nv-time.h limits inside the ISR */
    nvxnu_kpi_isr_enter();
    EXPECT(os_delay_us(NV_MAX_ISR_DELAY_US + 1), NV_ERR_GENERIC);
    EXPECT(os_delay(NV_MAX_ISR_DELAY_MS + 1), NV_ERR_GENERIC);
    EXPECT(os_delay_us(10), NV_OK);
    nvxnu_kpi_isr_exit();
    t0 = nvxnu_kpi_uptime_ns();
    EXPECT(os_delay(2), NV_OK);
    CHECK(nvxnu_kpi_uptime_ns() - t0 >= 2000000ull, "os_delay never returns early");
    nvxnu_kpi_set_interrupts(0);
    t0 = nvxnu_kpi_uptime_ns();
    EXPECT(os_delay(1), NV_OK);                        /* busy-waits in atomic, as mdelay */
    CHECK(nvxnu_kpi_uptime_ns() - t0 >= 1000000ull, "atomic os_delay busy-waits");
    nvxnu_kpi_set_interrupts(1);

    /* os_strtoul = simple_strtoul */
    CHECK(os_strtoul("0x1f", &end, 0) == 31 && *end == 0, "strtoul 0x1f base 0");
    CHECK(os_strtoul("017", &end, 0) == 15, "strtoul octal");
    CHECK(os_strtoul("19", &end, 0) == 19, "strtoul decimal");
    CHECK(os_strtoul("0x", &end, 0) == 0 && *end == 'x', "strtoul 0x without digits is octal 0");
    CHECK(os_strtoul("0xff", &end, 16) == 255, "strtoul base 16 with prefix");
    CHECK(os_strtoul("ff", &end, 16) == 255, "strtoul base 16");
    CHECK(os_strtoul("12z", &end, 10) == 12 && *end == 'z', "strtoul stops at non-digit");
    CHECK(os_strtoul(" 5", &end, 10) == 0 && *end == ' ', "strtoul skips no whitespace");

    /* strings and formatting */
    CHECK(os_string_compare("abc", "abd") < 0 && os_string_compare("b", "a") > 0 && os_string_compare("x", "x") == 0,
          "strcmp sign");
    CHECK(os_string_length("hello") == 5, "strlen");
    CHECK(os_snprintf(buf, sizeof(buf), "%s", "0123456789") == 10 && strcmp(buf, "0123456") == 0,
          "snprintf truncates and returns the full length");
    CHECK(os_mem_cmp((const NvU8 *)"ab", (const NvU8 *)"ac", 2) < 0, "memcmp");

    /* nv_printf: default level prints warnings and errors only */
    log_reset();
    nv_printf(NV_DBG_INFO, "NVRM: info\n");
    nv_printf(NV_DBG_ERRORS, "NVRM: error %d\n", 7);
    CHECK(strcmp(nvxnu_host_log, "NVRM: error 7\n") == 0, "nv_printf filters by level");

    /* K-UVM §10: the log ring behind the service's xnvg-log (nvxnu_kpi_log feeds it on XNU) */
    {
        static char big[NVXNU_LOG_RING + 1], line[64];
        unsigned int i, n;

        CHECK(nvxnu_log_ring_copy(buf, sizeof(buf)) == 0 && buf[0] == '\0', "log ring starts empty");
        nvxnu_log_ring_put("NVRM: one\n");
        nvxnu_log_ring_put("");
        nvxnu_log_ring_put(NULL);
        nvxnu_log_ring_put("<6>nvidia-uvm: two\n");
        n = nvxnu_log_ring_copy(big, sizeof(big));
        CHECK(n == 29 && strcmp(big, "NVRM: one\n<6>nvidia-uvm: two\n") == 0, "log ring keeps lines in order");
        CHECK(nvxnu_log_ring_copy(buf, 5) == 4 && strcmp(buf, "wo\n") != 0 && strcmp(buf, "two\n") == 0,
              "a short copy gives the newest bytes");
        for (i = 0; i < 4000; i++) {   /* 4000 lines of 22 bytes: past 64 KiB, the oldest go */
            snprintf(line, sizeof(line), "line %08u padding\n", i);
            nvxnu_log_ring_put(line);
        }
        n = nvxnu_log_ring_copy(big, sizeof(big));
        CHECK(n == NVXNU_LOG_RING && strstr(big, "NVRM: one") == NULL, "a full ring drops the oldest bytes");
        CHECK(strcmp(big + n - 22, "line 00003999 padding\n") == 0, "a full ring keeps the newest line");
        CHECK(nvxnu_log_ring_copy(NULL, 10) == 0 && nvxnu_log_ring_copy(buf, 0) == 0, "log ring copy argument checks");
    }

    /* administrator, random */
    nvxnu_host_superuser = 1;
    CHECK(os_is_administrator() == NV_TRUE, "admin");
    nvxnu_host_superuser = 0;
    CHECK(os_is_administrator() == NV_FALSE, "not admin");
    EXPECT(os_get_random_bytes((NvU8 *)buf, sizeof(buf)), NV_OK);

    /* process, rights, user memory: os-interface.c */
    {
        NvU32 v = 0;
        void *pi;
        char name[8];
        CHECK(os_get_current_process() == (NvU32)getpid(), "current pid");
        CHECK(os_get_current_process_flags() == OS_CURRENT_PROCESS_FLAG_NONE, "flags of a user thread");
        os_get_current_process_name(name, sizeof(name));
        CHECK(strcmp(name, "test_co") == 0, "process name truncated and terminated");
        nvxnu_host_euid = 0;
        EXPECT(os_get_euid(&v), NV_OK);
        CHECK(v == 0, "euid");
        pi = os_get_pid_info();
        EXPECT(os_find_ns_pid(pi, &v), NV_OK);
        CHECK(v == (NvU32)getpid(), "pid from pid_info");
        EXPECT(os_find_ns_pid(NULL, &v), NV_ERR_INVALID_ARGUMENT);
        EXPECT(os_find_ns_pid(pi, NULL), NV_ERR_INVALID_ARGUMENT);
        os_put_pid_info(pi);
        CHECK(os_is_init_ns() == NV_TRUE, "single PID namespace");
        nvxnu_host_superuser = 0;
        CHECK(os_check_access(RS_ACCESS_PERFMON) == NV_FALSE, "perfmon needs root");
        nvxnu_host_superuser = 1;
        CHECK(os_check_access(RS_ACCESS_NICE) == NV_TRUE, "nice as root");
        nvxnu_host_superuser = 0;
        EXPECT(os_memcpy_from_user(&v, NULL, 4), NV_ERR_INVALID_ADDRESS);
        EXPECT(os_memcpy_to_user(NULL, &v, 4), NV_ERR_INVALID_ADDRESS);
        v = 7;
        EXPECT(os_memcpy_to_user(name, &v, 4), NV_OK);
        nvxnu_kpi_set_interrupts(0);
        EXPECT(os_flush_user_cache(), NV_ERR_NOT_SUPPORTED);
        nvxnu_kpi_set_interrupts(1);
        EXPECT(os_allocate_temporary_file(&pi, 4096), NV_ERR_OPERATING_SYSTEM);  /* no power management */
        EXPECT(os_read_file(NULL, NULL, 0, 0), NV_ERR_INVALID_ARGUMENT);
        {   /* with power management: the RM's save file over sleep, in pageable chunks of 4 MiB */
            extern int nvxnu_host_pm;
            const NvU64 big = (9ull << 20) + 123;  /* three chunks, the last one partly */
            NvU8 *w = malloc(big), *r = malloc(big);
            void *f = NULL;
            NvU64 i;

            nvxnu_host_pm = 1;
            EXPECT(os_allocate_temporary_file(&f, big), NV_OK);
            for (i = 0; i < big; i++)
                w[i] = (NvU8)(i * 7 + (i >> 20));
            EXPECT(os_write_file(f, w, 1000, (4ull << 20) - 500), NV_OK);  /* across a chunk boundary */
            EXPECT(os_read_file(f, r, 1000, (4ull << 20) - 500), NV_OK);
            CHECK(memcmp(r, w, 1000) == 0, "temporary file: a write across chunks reads back");
            EXPECT(os_read_file(f, r, 64, 0), NV_OK);
            CHECK(r[0] == 0 && r[63] == 0, "temporary file: an unwritten range reads as zeros");
            EXPECT(os_write_file(f, w, big, 0), NV_OK);
            memset(r, 0xee, big);
            EXPECT(os_read_file(f, r, big, 0), NV_OK);
            CHECK(memcmp(r, w, big) == 0, "temporary file: the whole file reads back");
            EXPECT(os_write_file(f, w, 2, big - 1), NV_ERR_INVALID_ARGUMENT);
            EXPECT(os_read_file(f, r, 1, big), NV_ERR_INVALID_ARGUMENT);
            os_close_file(f);
            nvxnu_host_pm = 0;
            free(w);
            free(r);
        }
    }

    /* registry: the boot-arg reaches the RM's option parser, and every nv_parms entry is written */
    nvxnu_host_registry_dwords = "RmMsg=1;EnableMSI=1";
    EXPECT(os_registry_init(), NV_OK);
    CHECK(parsed_option_string != NULL && strcmp(parsed_option_string, "RmMsg=1;EnableMSI=1") == 0,
          "RegistryDwords boot-arg forwarded");
    CHECK(dwords_written > 10, "nv_parms written");

    /* per-GPU state, timers: nv.c, nv-nano-timer.c */
    {
        static nvxnu_gpu_t gpu;
        nv_nano_timer_t *nt = NULL;
        nvxnu_file_t *f;
        nv_file_private_t *fp;
        void *osp = NULL;
        nv_event_t ev, got;
        NvU32 pending = 9;
        nv_gpu_op_event_t op;

        EXPECT(nvxnu_gpu_init(&gpu, NULL, 0), NV_OK);
        CHECK(nv_get_dev_minor(&gpu.nv) == 0, "minor");
        nv_create_nano_timer(&gpu.nv, (void *)0x1, &nt);
        CHECK(nt != NULL, "nano timer");
        nv_start_nano_timer(&gpu.nv, nt, 1000000);
        nvxnu_kpi_sleep_ms(30);
        CHECK(nano_calls == 1, "nano timer fired once");
        CHECK(cb_could_sleep == NV_FALSE, "timer callback runs as atomic, like Linux softirq");
        nv_start_nano_timer(&gpu.nv, nt, 500000000ull);
        nv_cancel_nano_timer(&gpu.nv, nt);
        nvxnu_kpi_sleep_ms(10);
        CHECK(nano_calls == 1, "cancelled shot does not fire");
        nv_destroy_nano_timer(&gpu.nv, nt);

        EXPECT(nv_start_rc_timer(&gpu.nv), 0);
        EXPECT(nv_start_rc_timer(&gpu.nv), -1);
        nvxnu_kpi_sleep_ms(1100);
        CHECK(rc_calls >= 1, "rc timer fired after a second");
        EXPECT(nv_stop_rc_timer(&gpu.nv), 0);
        EXPECT(nv_stop_rc_timer(&gpu.nv), -1);

        /* connections and events */
        f = nvxnu_file_open(&gpu, 7);
        CHECK(f != NULL, "open connection");
        fp = nv_get_file_private(7, &osp);
        CHECK(fp == &f->nvfp && osp == f, "lookup by connection index");
        CHECK(nv_get_file_private(8, &osp) == NULL, "unknown index");
        nv_put_file_private(f);
        EXPECT(nv_get_event(&f->nvfp, &got, &pending), NV_ERR_GENERIC);
        CHECK(nvxnu_file_wait_event(f, 5000000) == 2, "wait times out with no event");
        memset(&ev, 0, sizeof(ev));
        ev.nvfp = &f->nvfp;
        ev.hParent = 0x11;
        nvxnu_kpi_set_interrupts(0);                   /* nv_post_event may come from atomic context */
        nv_post_event(&ev, 0x22, 3, 4, 5, NV_TRUE);
        nv_post_event(&ev, 0x23, 3, 4, 5, NV_TRUE);
        nvxnu_kpi_set_interrupts(1);
        CHECK(nvxnu_file_wait_event(f, 5000000) == 0, "wait sees a queued event");
        EXPECT(nv_get_event(&f->nvfp, &got, &pending), NV_OK);
        CHECK(got.hObject == 0x22 && got.hParent == 0x11 && got.info16 == 5 && pending == 1, "first event, one pending");
        EXPECT(nv_get_event(&f->nvfp, &got, &pending), NV_OK);
        CHECK(got.hObject == 0x23 && pending == 0, "second event, none pending");
        nv_post_event(&ev, 0x24, 0, 0, 0, NV_FALSE);
        EXPECT(nv_get_event(&f->nvfp, &got, &pending), NV_ERR_GENERIC);  /* dataless: nothing to read */
        CHECK(nvxnu_file_wait_event(f, 5000000) == 0, "dataless event wakes the waiter");
        {   /* the RMT close wakes a thread blocked in an event wait at once (K1 boot, 2026-12-04) */
            pthread_t th;
            struct cancel_wait cw = { .f = f, .r = -1 };
            struct timespec a, b;

            clock_gettime(CLOCK_MONOTONIC, &a);
            pthread_create(&th, NULL, cancel_waiter, &cw);
            usleep(50000);
            nvxnu_file_cancel_waits(f);
            pthread_join(th, NULL);
            clock_gettime(CLOCK_MONOTONIC, &b);
            CHECK(cw.r == 1, "a blocked wait returns interrupted when the connection closes");
            CHECK(b.tv_sec - a.tv_sec < 5, "and long before its 30 s timeout");
            CHECK(nvxnu_file_wait_event(f, 30000000000ull) == 1, "later waits return at once");
            nv_post_event(&ev, 0x25, 1, 2, 3, NV_TRUE);
            CHECK(nvxnu_file_wait_event(f, 30000000000ull) == 0, "a queued event is still delivered");
            EXPECT(nv_get_event(&f->nvfp, &got, &pending), NV_OK);
            CHECK(got.hObject == 0x25, "the event survives the close");
        }
        CHECK(nv_acquire_file_va(&f->nvfp, NV_TRUE) == &f->file_mapping_list, "file va list");
        nv_release_file_va(&f->nvfp, NV_TRUE);
        nvxnu_file_close(f);
        CHECK(nv_get_file_private(7, &osp) == NULL, "closed connection is gone");

        nv_acquire_mmap_lock(&gpu.nv);
        nv_set_safe_to_mmap_locked(&gpu.nv, NV_FALSE);
        CHECK(nv_get_all_mappings_revoked_locked(&gpu.nv) == NV_TRUE, "no mappings yet");
        nv_release_mmap_lock(&gpu.nv);

        memset(&op, 0, sizeof(op));
        op.log_level = GPU_OPERATIONAL_EVENT_LOG_LEVEL_ERROR;
        EXPECT(nv_emit_tracepoint_gpu_op_event(&gpu.nv, &op), NV_OK);
        op.log_level = 0xff;
        EXPECT(nv_emit_tracepoint_gpu_op_event(&gpu.nv, &op), NV_ERR_INVALID_ARGUMENT);
        {
            int duped = 0;
            EXPECT(nv_acquire_fabric_mgmt_cap(3, &duped), NV_ERR_INSUFFICIENT_PERMISSIONS);
        }
        nvxnu_gpu_fini(&gpu);
    }

    /* PCI configuration space: os-pci.c */
    {
        NvU16 ven = 0, dev = 0;
        NvU8 b;
        NvU16 w;
        NvU32 d;
        void *h;
        static nv_state_t pnv;
        NvU64 pdi = 0;

        memset(nvxnu_host_pci_cfg, 0, 4096);
        cfg_put32(0, 0x2d5810deu);
        nvxnu_host_pci_present = 0;
        CHECK(os_pci_init_handle(0, 1, 0, 0, &ven, &dev) == NULL, "absent device");
        nvxnu_host_pci_present = 1;
        nvxnu_kpi_set_interrupts(0);
        CHECK(os_pci_init_handle(0, 1, 0, 0, &ven, &dev) == NULL, "no lookup from atomic context");
        nvxnu_kpi_set_interrupts(1);
        h = os_pci_init_handle(0, 1, 0, 0, &ven, &dev);
        CHECK(h != NULL && ven == 0x10de && dev == 0x2d58, "device found with its ids");
        EXPECT(os_pci_write_dword(h, 0x40, 0x11223344u), NV_OK);
        EXPECT(os_pci_read_byte(h, 0x41, &b), NV_OK);
        CHECK(b == 0x33, "byte read");
        EXPECT(os_pci_read_word(h, 0x42, &w), NV_OK);
        CHECK(w == 0x1122, "word read");
        EXPECT(os_pci_write_word(h, 0x40, 0xbeef), NV_OK);
        EXPECT(os_pci_read_dword(h, 0x40, &d), NV_OK);
        CHECK(d == 0x1122beefu, "word write");
        EXPECT(os_pci_write_byte(h, 0x43, 0x99), NV_OK);
        EXPECT(os_pci_read_dword(h, 0x40, &d), NV_OK);
        CHECK(d == 0x9922beefu, "byte write");
        EXPECT(os_pci_read_byte(h, 0x1000, &b), NV_ERR_NOT_SUPPORTED);
        EXPECT(os_pci_read_word(h, 0x1000, &w), NV_ERR_NOT_SUPPORTED);
        EXPECT(os_pci_read_dword(h, 0x1000, &d), NV_ERR_NOT_SUPPORTED);
        CHECK(b == 0xff && w == 0xffff && d == 0xffffffffu, "past the space reads all ones");
        EXPECT(os_pci_write_dword(h, 0x1000, 0), NV_ERR_NOT_SUPPORTED);
        EXPECT(os_pci_read_word(h, 0x41, &w), NV_OK);  /* a failed (misaligned) access reads as all ones */
        CHECK(w == 0xffff, "failed access reads all ones");
        CHECK(os_pci_remove_supported() == NV_FALSE, "no PCI removal");
        EXPECT(os_enable_pci_req_atomics(h, OS_INTF_PCIE_REQ_ATOMICS_32BIT), NV_ERR_NOT_SUPPORTED);

        /* NVIDIA DVSEC 3: the PDI (nv-pci.c) */
        pnv.handle = h;
        EXPECT(nv_pci_read_gpu_pdi_from_dvsec(NULL, &pdi), NV_ERR_INVALID_ARGUMENT);
        cfg_chain(3, 0x14, 0x0123456789abcdefull);
        EXPECT(nv_pci_read_gpu_pdi_from_dvsec(&pnv, &pdi), NV_OK);
        CHECK(pdi == 0x0123456789abcdefull, "PDI read from DVSEC 3");
        cfg_chain(2, 0x14, 0x5);
        EXPECT(nv_pci_read_gpu_pdi_from_dvsec(&pnv, &pdi), NV_ERR_NOT_SUPPORTED);  /* other DVSEC only */
        cfg_chain(3, 0x10, 0x5);
        EXPECT(nv_pci_read_gpu_pdi_from_dvsec(&pnv, &pdi), NV_ERR_INVALID_DATA);   /* too short */
        cfg_chain(3, 0x14, 0);
        EXPECT(nv_pci_read_gpu_pdi_from_dvsec(&pnv, &pdi), NV_ERR_NOT_SUPPORTED);  /* PDI 0 is invalid */
        cfg_chain(3, 0x14, 0x5);
        cfg_put32(0x140, 0x0023u | (1u << 16) | (0x140u << 20));                   /* points at itself */
        cfg_put32(0x148, 2);
        EXPECT(nv_pci_read_gpu_pdi_from_dvsec(&pnv, &pdi), NV_ERR_CYCLE_DETECTED);
        cfg_put32(0x100, 0x0001u | (1u << 16) | (0x142u << 20));                   /* misaligned next */
        EXPECT(nv_pci_read_gpu_pdi_from_dvsec(&pnv, &pdi), NV_ERR_INVALID_OFFSET);
        memset(nvxnu_host_pci_cfg + 0x100, 0, 0xf00);
        EXPECT(nv_pci_read_gpu_pdi_from_dvsec(&pnv, &pdi), NV_ERR_NOT_SUPPORTED);  /* no extended capabilities */

        /* D-K31: Resizable BAR (ext cap 0x15) as the RTX 5050 shows it: AER at 0x100 -> ReBAR at 0x134, two entries */
        {
            unsigned int sizes = 0, cur = 0;
            cfg_put32(0x100, 0x0001u | (1u << 16) | (0x134u << 20));
            cfg_put32(0x134, 0x0015u | (1u << 16));
            cfg_put32(0x138, 0x3fc0u << 4);                         /* BAR0 entry: 64 MiB..8 GiB, not asked for */
            cfg_put32(0x13c, 0u | (2u << 5) | (6u << 8));           /* BAR0, two resizable BARs, 64 MiB */
            cfg_put32(0x140, 0x7fc0u << 4);                         /* BAR1 entry: 64 MiB..16 GiB */
            cfg_put32(0x144, 1u | (6u << 8));                       /* BAR1 at 64 MiB */
            CHECK(nvxnu_pci_rebar(h, 1, &sizes, &cur) && sizes == 0x7fc0u && cur == 6, "ReBAR entry of BAR1");
            CHECK(!nvxnu_pci_rebar(h, 3, &sizes, &cur), "no ReBAR entry for BAR3");
            memset(nvxnu_host_pci_cfg + 0x100, 0, 0xf00);
            CHECK(!nvxnu_pci_rebar(h, 1, &sizes, &cur), "no ReBAR capability");
        }

        /* D-K32: BAR1 resized to 8 GiB and placed at xnvgbar1, BAR3 after it, the root port's window around them */
        {
            static unsigned char gpu[4096];
            struct nvxnu_pci_info bi;
            unsigned char *br = nvxnu_host_bridge_cfg;
            NvU32 v;
#define G32(a, o) ((NvU32)(a)[o] | (NvU32)(a)[(o) + 1] << 8 | (NvU32)(a)[(o) + 2] << 16 | (NvU32)(a)[(o) + 3] << 24)
#define P32(a, o, x) do { (a)[o] = (unsigned char)(x); (a)[(o) + 1] = (unsigned char)((x) >> 8); \
                          (a)[(o) + 2] = (unsigned char)((x) >> 16); (a)[(o) + 3] = (unsigned char)((x) >> 24); } while (0)
            memset(gpu, 0, sizeof(gpu));
            memset(br, 0, 4096);
            memset(&bi, 0, sizeof(bi));
            P32(gpu, 0x04, 0x0007u);
            P32(gpu, 0x14, 0x4000000cu); P32(gpu, 0x18, 0x8u);           /* BAR1 0x840000000, 64-bit prefetchable */
            P32(gpu, 0x1c, 0x4400000cu); P32(gpu, 0x20, 0x8u);           /* BAR3 0x844000000 */
            P32(gpu, 0x100, 0x0001u | (1u << 16) | (0x134u << 20));
            P32(gpu, 0x134, 0x0015u | (1u << 16));
            P32(gpu, 0x138, 0x3fc0u << 4); P32(gpu, 0x13c, 1u | (1u << 5) | (6u << 8));  /* BAR1: 64 MiB..8 GiB, 64 MiB */
            P32(br, 0x04, 0x0007u); P32(br, 0x0c, 0x00010000u);           /* type 1 header */
            P32(br, 0x24, 0x45f14001u); P32(br, 0x28, 0x8u); P32(br, 0x2c, 0x8u);
            bi.bar[0].phys = 0xf8000000ull; bi.bar[0].size = 64ull << 20;
            bi.bar[1].phys = 0x840000000ull; bi.bar[1].size = 64ull << 20; bi.bar[1].flags = NVXNU_BAR_64 | NVXNU_BAR_PREFETCH;
            bi.bar[3].phys = 0x844000000ull; bi.bar[3].size = 32ull << 20; bi.bar[3].flags = NVXNU_BAR_64 | NVXNU_BAR_PREFETCH;

            CHECK(nvxnu_pci_place_bar1(gpu, br, &bi, 0x7c00000000ull + (1ull << 30), 48) == -1, "misaligned base refused");
            nvxnu_host_used_base[0] = 0x7d00000000ull; nvxnu_host_used_size[0] = 1u << 20;
            CHECK(nvxnu_pci_place_bar1(gpu, br, &bi, 0x7c00000000ull, 48) == -1 && G32(gpu, 0x18) == 8u,
                  "range in use refused, nothing written");
            nvxnu_host_used_size[0] = 0;
            CHECK(nvxnu_pci_place_bar1(gpu, br, &bi, 0x7c00000000ull, 36) == -1, "past the CPU's address bits");
            CHECK(nvxnu_pci_place_bar1(gpu, NULL, &bi, 0x7c00000000ull, 48) == -1, "no bridge refused");
            CHECK(nvxnu_pci_place_bar1(gpu, br, &bi, 0x7c00000000ull, 48) == 1, "BAR1 placed");
            v = G32(gpu, 0x13c);
            CHECK(((v >> 8) & 0x3fu) == 13u, "ReBAR size 8 GiB");
            CHECK(G32(gpu, 0x14) == 0 && G32(gpu, 0x18) == 0x7cu, "BAR1 at 0x7c00000000");
            CHECK(G32(gpu, 0x1c) == 0 && G32(gpu, 0x20) == 0x7eu, "BAR3 at 0x7e00000000");
            CHECK(G32(br, 0x28) == 0x7cu && G32(br, 0x2c) == 0x7eu && G32(br, 0x24) == 0x01f00000u, "bridge window");
            CHECK((G32(gpu, 0x04) & 0xffffu) == 0x0007u, "command register as it was");
            CHECK(bi.bar[1].phys == 0x7c00000000ull && bi.bar[1].size == (8ull << 30) && bi.bar[3].phys == 0x7e00000000ull,
                  "probe sees the new BARs");
            CHECK(nvxnu_host_range_phys[1] == 0x7c00000000ull && nvxnu_host_range_size[1] == (8ull << 30) &&
                  nvxnu_host_range_phys[3] == 0x7e00000000ull && nvxnu_host_range_size[3] == (32ull << 20) &&
                  nvxnu_host_range_size[0] == 0, "IODeviceMemory follows the moved BARs, BAR0 untouched (D-K35)");
            CHECK(nvxnu_pci_bar1_translate(gpu, 0x840000000ull) == 0x7c00000000ull &&
                  nvxnu_pci_bar1_translate(gpu, 0x840001000ull) == 0x7c00001000ull &&
                  nvxnu_pci_bar1_translate(gpu, 0x844000000ull) == 0x844000000ull &&
                  nvxnu_pci_bar1_translate(NULL, 0x840000000ull) == 0x840000000ull, "console follows the moved BAR1");
            nvxnu_host_console_phys = 0x840000001ull;
            CHECK(nvxnu_pci_bar1_console_follow(NULL) == 0 && nvxnu_host_console_phys == 0x840000001ull,
                  "console stays when this device moved nothing");
            CHECK(nvxnu_pci_bar1_console_follow(gpu) == 2 && nvxnu_host_console_silenced == 1 &&
                  nvxnu_host_console_phys == 0x840000001ull, "console silenced by default, address kept (D-K36)");
            nvxnu_host_console_mode = 2;
            CHECK(nvxnu_pci_bar1_console_follow(gpu) == 1 && nvxnu_host_console_phys == 0x7c00000001ull,
                  "xnvgcons=2: platform console moved with BAR1, flag bit kept (D-K34)");
            nvxnu_host_console_mode = 0;
            nvxnu_host_console_phys = 0x840000001ull;
            CHECK(nvxnu_pci_bar1_console_follow(gpu) == 0 && nvxnu_host_console_phys == 0x840000001ull &&
                  nvxnu_host_console_silenced == 1, "xnvgcons=0: console left alone");
            nvxnu_host_console_mode = 1;
            nvxnu_host_console_phys = 0xd0000001ull;
            CHECK(nvxnu_pci_bar1_console_follow(gpu) == 0 && nvxnu_host_console_phys == 0xd0000001ull,
                  "console elsewhere left alone");
            nvxnu_host_console_phys = 0;
            CHECK(nvxnu_pci_place_bar1(gpu, br, &bi, 0x7c00000000ull, 48) == 0, "already 8 GiB: nothing to do");
            CHECK(nvxnu_pci_bar1_undo(NULL) == 0, "undo: no device");
            CHECK(nvxnu_pci_bar1_undo(gpu) == 1, "undo: the firmware's layout back (D-K42)");
            CHECK(((G32(gpu, 0x13c) >> 8) & 0x3fu) == 6u && G32(gpu, 0x14) == 0x4000000cu && G32(gpu, 0x18) == 8u &&
                  G32(gpu, 0x1c) == 0x4400000cu && G32(gpu, 0x20) == 8u, "undo: ReBAR size, BAR1 and BAR3 as before");
            CHECK(G32(br, 0x24) == 0x45f14001u && G32(br, 0x28) == 8u && G32(br, 0x2c) == 8u,
                  "undo: bridge window back at its old range");
            CHECK((G32(gpu, 0x04) & 0x6u) == 0x2u, "undo: decoding as it was, bus mastering off");
            CHECK(nvxnu_pci_bar1_undo(gpu) == 0 && (G32(gpu, 0x04) & 0x4u) == 0, "undo once: mastering off only");

            /* Turing / GTX 16: 256 MiB is all it offers; it stays unless the boot screen is inside, then it moves as is */
            P32(gpu, 0x138, 0x1c0u << 4); P32(gpu, 0x13c, 1u | (1u << 5) | (8u << 8));
            P32(gpu, 0x14, 0xc000000cu); P32(gpu, 0x18, 0u); P32(gpu, 0x1c, 0xd000000cu); P32(gpu, 0x20, 0u);
            P32(br, 0x24, 0xd1f1c001u); P32(br, 0x28, 0u); P32(br, 0x2c, 0u);
            bi.bar[1].phys = 0xc0000000ull; bi.bar[1].size = 256ull << 20; bi.bar[3].phys = 0xd0000000ull;
            nvxnu_host_console_phys = 0xe0000001ull;
            CHECK(nvxnu_pci_place_bar1(gpu, br, &bi, 0x7c00000000ull, 48) == 0 && G32(gpu, 0x14) == 0xc000000cu,
                  "256 MiB, console elsewhere: left alone");
            nvxnu_host_console_phys = 0xc0000001ull;
            CHECK(nvxnu_pci_place_bar1(gpu, br, &bi, 0x7c00000000ull, 48) == 1 && ((G32(gpu, 0x13c) >> 8) & 0x3fu) == 8u &&
                  G32(gpu, 0x18) == 0x7cu && bi.bar[1].phys == 0x7c00000000ull && bi.bar[1].size == 256ull << 20 &&
                  bi.bar[3].phys == 0x7c10000000ull, "256 MiB over the console: moved at its own size");
            CHECK(nvxnu_pci_bar1_undo(gpu) == 1 && G32(gpu, 0x14) == 0xc000000cu && G32(br, 0x24) == 0xd1f1c001u, "and put back");
            /* 16 GiB from the firmware: down to 8 GiB */
            P32(gpu, 0x138, 0x7fc0u << 4); P32(gpu, 0x13c, 1u | (1u << 5) | (14u << 8));
            P32(gpu, 0x14, 0xcu); P32(gpu, 0x18, 0x70u);
            bi.bar[1].phys = 0x7000000000ull; bi.bar[1].size = 16ull << 30;
            nvxnu_host_console_phys = 0;
            CHECK(nvxnu_pci_place_bar1(gpu, br, &bi, 0x7c00000000ull, 48) == 1 && ((G32(gpu, 0x13c) >> 8) & 0x3fu) == 13u &&
                  bi.bar[1].size == (8ull << 30), "16 GiB: brought down to 8 GiB");
            CHECK(nvxnu_pci_bar1_undo(gpu) == 1 && ((G32(gpu, 0x13c) >> 8) & 0x3fu) == 14u, "and the firmware's 16 GiB back");
#undef G32
#undef P32
        }
        nvxnu_kpi_pci_release_all();
    }

    /* platform answers */
    {
        os_version_info vi;
        NvBool open = NV_FALSE;
        static nv_state_t inv;
        NvU32 pd = 0;
        nvxnu_host_notebook = 1;
        CHECK(nv_is_chassis_notebook() == NV_TRUE, "notebook from the platform");
        nvxnu_host_notebook = 0;
        CHECK(nv_is_chassis_notebook() == NV_FALSE, "desktop");
        CHECK(nv_platform_supports_s0ix() == NV_FALSE && nv_s2idle_pm_configured() == NV_FALSE, "no s0ix");
        EXPECT(os_get_is_openrm(&open), NV_OK);
        CHECK(open == NV_TRUE, "open RM");
        EXPECT(os_get_version_info(&vi), NV_OK);
        CHECK(vi.os_build_version_str != NULL && strcmp(vi.os_build_version_str, "host conformance") == 0, "version string");
        CHECK(os_is_efi_enabled() == NV_TRUE, "UEFI boot");
        EXPECT(os_device_vm_present(), NV_ERR_NOT_SUPPORTED);
        EXPECT(nv_get_device_memory_config(NULL, NULL, NULL, NULL, NULL, NULL, NULL), NV_ERR_NOT_SUPPORTED);
        CHECK(nv_grdma_pci_topology_supported(NULL, NULL) == NV_FALSE, "no peer DMA topology");
        inv.current_soc_irq = -1;
        EXPECT(nv_get_current_irq_priv_data(&inv, &pd), NV_ERR_GENERIC);
        CHECK(nv_get_current_irq_type(&inv) == NV_SOC_IRQ_INVALID_TYPE, "no SoC interrupt type");
    }

    /* threads and work queues: os-interface.c, nv-kthread-q.c */
    {
        static work_rec r[4];
        static nvxnu_gpu_t qgpu;
        NvU64 tid = 0;
        int i;

        EXPECT(os_get_current_thread(&tid), NV_OK);
        CHECK(tid != 0, "thread id in thread context");
        nvxnu_kpi_isr_enter();
        EXPECT(os_get_current_thread(&tid), NV_OK);
        CHECK(tid == 0 && os_is_isr() == NV_TRUE, "0 inside the ISR");
        CHECK(os_get_cpu_number() == 0 && os_get_cpu_number() == 0,
              "inside rm_isr the CPU number is the ISR slot, stable across migrations (D-K38)");
        nvxnu_kpi_isr_exit();
        CHECK(os_is_isr() == NV_FALSE, "not in the ISR");
        EXPECT(os_schedule(), NV_OK);
        nvxnu_kpi_set_interrupts(0);
        EXPECT(os_schedule(), NV_ERR_ILLEGAL_ACTION);
        EXPECT(os_flush_work_queue(NULL, NV_FALSE), NV_ERR_ILLEGAL_ACTION);
        EXPECT(os_queue_work_item(NULL, &r[0]), NV_OK);           /* queueing works from atomic context */
        nvxnu_kpi_set_interrupts(1);
        for (i = 1; i < 3; i++)
            EXPECT(os_queue_work_item(NULL, &r[i]), NV_OK);
        EXPECT(os_flush_work_queue(NULL, NV_TRUE), NV_OK);
        CHECK(r[0].seq == 1 && r[1].seq == 2 && r[2].seq == 3, "global queue runs every item, in order");
        CHECK(r[2].flush_seen == NV_TRUE, "unload flush visible to the items it waits for");
        CHECK(os_is_queue_flush_ongoing(NULL) == NV_FALSE, "flush over");
        CHECK(r[0].thread != 0 && r[0].thread != tid, "items run on the queue's own thread");

        EXPECT(nvxnu_gpu_init(&qgpu, NULL, 1), NV_OK);
        CHECK(qgpu.nv.queue != NULL, "each GPU has its own queue");
        self_flush_queue = qgpu.nv.queue;
        r[3].self_flush_try = NV_TRUE;
        EXPECT(os_queue_work_item(qgpu.nv.queue, &r[3]), NV_OK);
        EXPECT(os_flush_work_queue(qgpu.nv.queue, NV_FALSE), NV_OK);
        CHECK(r[3].seq == 4 && r[3].flush_seen == NV_FALSE, "GPU queue ran its item, no unload flush");
        CHECK(r[3].self_flush == NV_ERR_ILLEGAL_ACTION, "an item cannot flush its own queue");
        self_flush_queue = NULL;
        nvxnu_gpu_fini(&qgpu);
        CHECK(qgpu.nv.queue == NULL, "GPU queue stopped");
    }

    /* device lookups: nv.c */
    {
        static nvxnu_gpu_t ga, gb;
        nvxnu_file_t *fa;
        int x;

        CHECK(nv_get_ctl_state() != NULL && nv_get_ctl_state() == &nvxnu_ctl_gpu()->nv, "control device");
        EXPECT(nvxnu_gpu_init(&ga, (void *)0x1, 0), NV_OK);
        EXPECT(nvxnu_gpu_init(&gb, (void *)0x2, 1), NV_OK);
        ga.nv.pci_info.domain = 0; ga.nv.pci_info.bus = 1; ga.nv.pci_info.slot = 0;
        gb.nv.pci_info.domain = 0; gb.nv.pci_info.bus = 2; gb.nv.pci_info.slot = 0;
        CHECK(nv_get_adapter_state(0, 1, 0) == NULL, "not listed before its probe finishes");
        nvxnu_gpu_publish(&ga);
        nvxnu_gpu_publish(&gb);
        nvxnu_gpu_publish(&gb);
        CHECK(nv_get_adapter_state(0, 1, 0) == &ga.nv && nv_get_adapter_state(0, 2, 0) == &gb.nv, "lookup by PCI");
        CHECK(nv_get_adapter_state(0, 3, 0) == NULL, "unknown PCI location");
        CHECK(nv_get_state_ptr_from_nvfp(NULL) == NULL, "no file, no device");
        CHECK(nv_is_gpu_accessible(&ga.nv) == NV_FALSE, "no connection yet");
        fa = nvxnu_file_open(&ga, 11);
        CHECK(nv_get_state_ptr_from_nvfp(&fa->nvfp) == &ga.nv, "device of a connection");
        CHECK(nv_is_gpu_accessible(&ga.nv) == NV_TRUE && nv_is_gpu_accessible(&gb.nv) == NV_FALSE,
              "accessible through this process's connection only");
        CHECK(nv_match_gpu_os_info(&ga.nv, fa) == NV_TRUE && nv_match_gpu_os_info(&gb.nv, fa) == NV_FALSE,
              "os info matches its own GPU");
        CHECK(nv_match_gpu_os_info(&ga.nv, &x) == NV_FALSE, "anything else does not match");
        nvxnu_file_close(fa);
        CHECK(nv_match_gpu_os_info(&ga.nv, fa) == NV_FALSE && nv_is_gpu_accessible(&ga.nv) == NV_FALSE,
              "closed connection no longer counts");
        nvxnu_gpu_fini(&gb);
        CHECK(nv_get_adapter_state(0, 2, 0) == NULL, "removed from the device list");
        nvxnu_gpu_fini(&ga);
    }

    /* firmware (K1, D-K20): nv.c request_firmware, names from nv-firmware.h, NVIDIA's files checked by size and SHA-1 */
    {
        static nv_state_t fnv;
        const void *buf = NULL, *h;
        NvU32 size = 0;
        unsigned char dg[20];
        char dir[] = "/tmp/nvxnu-fw-XXXXXX", path[256];
        const char *real = getenv("NVXNU_HOST_REAL_FW_DIR");  /* NVIDIA firmware matching this build */
        const struct nvxnu_fw_file *gsp_profile = nvxnu_fw_lookup("gsp_ga10x.bin");
        const struct nvxnu_fw_file *ucodes_profile = nvxnu_fw_lookup("ucodes_ga10x.bin");
        FILE *f;

        nvxnu_kpi_sha1("abc", 3, dg);
        CHECK(dg[0] == 0xa9 && dg[1] == 0x99 && dg[19] == 0x9d, "SHA-1 of \"abc\" (FIPS 180-4 example)");
        CHECK(nvxnu_fw_lookup("gsp_ga10x.bin") != NULL && nvxnu_fw_lookup("ucodes_ga10x.bin") != NULL &&
              nvxnu_fw_lookup("gsp_log_ga10x.bin") == NULL && nvxnu_fw_lookup("bindata_image.bin") == NULL,
              "only the four files NVIDIA's package ships");
        CHECK(mkdtemp(dir) != NULL, "fixture directory");
        nvxnu_host_fw_dir = dir;
        CHECK(nv_get_firmware(&fnv, NV_FIRMWARE_TYPE_GSP, NV_FIRMWARE_CHIP_FAMILY_GB20X, &buf, &size) == NULL &&
              nvxnu_host_files_live == 0 && strncmp(nvxnu_host_last_crumb, "fw-missing", 10) == 0,
              "Blackwell GSP firmware absent: no file, crumb fw-missing");
        snprintf(path, sizeof(path), "%s/gsp_ga10x.bin", dir);
        f = fopen(path, "wb");
        fputs("not NVIDIA's firmware", f);
        fclose(f);
        CHECK(nv_get_firmware(&fnv, NV_FIRMWARE_TYPE_GSP, NV_FIRMWARE_CHIP_FAMILY_GB20X, &buf, &size) == NULL &&
              nvxnu_host_files_live == 0, "a file of another size is refused and released");
        {
            unsigned char *same = NULL;
            CHECK(gsp_profile != NULL && gsp_profile->size > 0, "GSP profile has a positive file size");
            if (gsp_profile != NULL && gsp_profile->size > 0) {
                same = calloc((size_t)gsp_profile->size, 1);
                CHECK(same != NULL, "allocate profile-sized wrong-digest fixture");
                if (same != NULL) {
                    f = fopen(path, "wb");
                    CHECK(f != NULL, "open profile-sized firmware fixture");
                    if (f != NULL) {
                        size_t written = fwrite(same, 1, (size_t)gsp_profile->size, f);
                        CHECK(written == (size_t)gsp_profile->size, "write profile-sized firmware fixture");
                        CHECK(fclose(f) == 0, "close profile-sized firmware fixture");
                        if (written == (size_t)gsp_profile->size)
                            CHECK(nv_get_firmware(&fnv, NV_FIRMWARE_TYPE_GSP, NV_FIRMWARE_CHIP_FAMILY_GB20X,
                                                 &buf, &size) == NULL && nvxnu_host_files_live == 0 &&
                                  strncmp(nvxnu_host_last_crumb, "fw-mismatch", 11) == 0,
                                  "profile-sized, wrong digest: refused");
                    }
                    free(same);
                }
            }
        }
        unlink(path);
        rmdir(dir);
        CHECK(nv_get_firmware(&fnv, NV_FIRMWARE_TYPE_GSP_LOG, NV_FIRMWARE_CHIP_FAMILY_GB20X, &buf, &size) == NULL,
              "gsp_log is not in the package");
        CHECK(nv_get_firmware(&fnv, NV_FIRMWARE_TYPE_GSP, NV_FIRMWARE_CHIP_FAMILY_NULL, &buf, &size) == NULL,
              "no name for an unknown family");
        if (real != NULL) {
            nvxnu_host_fw_dir = real;
            h = nv_get_firmware(&fnv, NV_FIRMWARE_TYPE_GSP, NV_FIRMWARE_CHIP_FAMILY_GB20X, &buf, &size);
            CHECK(h != NULL && gsp_profile != NULL && size == gsp_profile->size && nvxnu_host_files_live == 1,
                  "matching NVIDIA gsp_ga10x.bin accepted");
            nv_put_firmware(h);
            h = nv_get_firmware(&fnv, NV_FIRMWARE_TYPE_UCODES, NV_FIRMWARE_CHIP_FAMILY_GB20X, &buf, &size);
            CHECK(h != NULL && ucodes_profile != NULL && size == ucodes_profile->size,
                  "matching NVIDIA ucodes_ga10x.bin accepted for GB20X");
            nv_put_firmware(h);
            nvxnu_kpi_set_interrupts(0);
            CHECK(nv_get_firmware(&fnv, NV_FIRMWARE_TYPE_GSP, NV_FIRMWARE_CHIP_FAMILY_GB20X, &buf, &size) == NULL,
                  "never from atomic context");
            nvxnu_kpi_set_interrupts(1);
        }
        CHECK(nvxnu_host_files_live == 0, "nothing left held");
        nvxnu_host_fw_dir = NULL;
    }

    /* K1 (D-K21): xnvg=1 initialises the GPU on its first open, never at probe */
    {
        extern int nvxnu_host_k1_level;
        extern NvU32 NVreg_GpuInitOnProbe;
        NvU32 saved = NVreg_GpuInitOnProbe;
        nvxnu_host_k1_level = 1;
        NVreg_GpuInitOnProbe = 2;  /* AUTO */
        CHECK(os_registry_init() == NV_OK && NVreg_GpuInitOnProbe == 0, "xnvg=1: init-on-probe forced off");
        nvxnu_host_k1_level = 0;
        NVreg_GpuInitOnProbe = 2;
        CHECK(os_registry_init() == NV_OK && NVreg_GpuInitOnProbe == 2, "without xnvg the policy stays NVIDIA's");
        NVreg_GpuInitOnProbe = saved;
    }

    /* capabilities: nv-caps.c; no descriptor can prove one on macOS yet */
    {
        nv_cap_t *mig, *cfg;
        CHECK(nvidia_caps_root != NULL, "capability root made at layer start");
        mig = os_nv_cap_create_dir_entry(nvidia_caps_root, "mig", 0555);
        cfg = os_nv_cap_create_file_entry(mig, "config", 0400);
        CHECK(mig != NULL && cfg != NULL, "RM capability tree");
        CHECK(os_nv_cap_create_file_entry(NULL, "x", 0400) == NULL, "no parent, no entry");
        CHECK(os_nv_cap_validate_and_dup_fd(cfg, 3) == -1, "no descriptor proves a capability");
        os_nv_cap_close_fd(-1);
        os_nv_cap_destroy_entry(cfg);
        os_nv_cap_destroy_entry(mig);
    }

    /* boot console: nv.c nv_get_screen_info */
    {
        static nv_state_t snv;
        NvU64 pa = 1, sz = 1;
        NvU32 w = 1, h = 1, d = 1, pitch = 1;
        snv.bars[NV_GPU_BAR_INDEX_FB].cpu_address = 0xc0000000ull;
        nvxnu_host_console_phys = 0;
        nv_get_screen_info(&snv, &pa, &w, &h, &d, &pitch, &sz);
        CHECK(pa == 0 && w == 0 && sz == 0, "no boot console");
        nvxnu_host_console_phys = 0xd0000000ull;
        nv_get_screen_info(&snv, &pa, &w, &h, &d, &pitch, &sz);
        CHECK(pa == 0 && sz == 0, "console on another device is not this GPU's");
        nvxnu_host_console_phys = 0xc0000000ull;
        nv_get_screen_info(&snv, &pa, &w, &h, &d, &pitch, &sz);
        CHECK(pa == 0xc0000000ull && w == 1920 && h == 1080 && d == 32 && pitch == 7680 && sz == 1080ull * 7680,
              "GOP console in BAR1");
        nvxnu_host_console_phys = 0xc0000001ull;  /* x86 PE_Video: bit 0 flags a physical address (D-K34) */
        nv_get_screen_info(&snv, &pa, &w, &h, &d, &pitch, &sz);
        CHECK(pa == 0xc0000000ull && sz == 1080ull * 7680, "console flag bits masked: the RM sees its BAR1 base");
        nvxnu_host_rmcons = 0;
        nv_get_screen_info(&snv, &pa, &w, &h, &d, &pitch, &sz);
        CHECK(pa == 0 && sz == 0, "xnvgrmcons=0: no console for the RM (D-K37)");
        nvxnu_host_rmcons = -1;
        nvxnu_host_console_phys = 0;
    }

    /* ACPI, runtime power, I2C: the Linux paths for kernels without them */
    {
        NvU32 present = 9, rsdp = 9, outStatus = 0;
        NvS32 scl, sda;
        NvU16 outSize = 0;
        nv_acpi_methods_init(&present);
        CHECK(present == 0, "no ACPI handles");
        EXPECT(nv_acpi_dsm_method(NULL, NULL, 0, NV_FALSE, 0, NULL, 0, &outStatus, NULL, &outSize), NV_ERR_NOT_SUPPORTED);
        EXPECT(nv_acpi_rom_method(NULL, NULL, NULL), NV_ERR_NOT_SUPPORTED);
        CHECK(nv_acpi_is_battery_present() == NV_FALSE, "no battery reported");
        EXPECT(os_get_acpi_rsdp_from_uefi(NULL), NV_ERR_INVALID_STATE);
        EXPECT(os_get_acpi_rsdp_from_uefi(&rsdp), NV_ERR_NOT_SUPPORTED);
        CHECK(rsdp == 0, "RSDP cleared");
        nv_acpi_methods_uninit();
        EXPECT(nv_indicate_idle(NULL), NV_ERR_NOT_SUPPORTED);
        EXPECT(nv_indicate_not_idle(NULL), NV_ERR_NOT_SUPPORTED);
        CHECK(nv_dynamic_power_available(NULL) == NV_FALSE, "no runtime PM");
        CHECK(os_supports_kernel_suspend_notifiers() == NV_FALSE, "no suspend notifiers registered");
        CHECK(nv_i2c_add_adapter(NULL, 0) == (void *)1, "OS I2C adapter for the RM (DDC/CI, test_ddc.c)");
        EXPECT(nv_i2c_transfer(NULL, 0, 0x50, NULL, 0), NV_OK);
        EXPECT(nv_i2c_bus_status(NULL, 0, &scl, &sda), NV_ERR_GENERIC);
    }

    /* display audio: nv_audio_dynamic_power wakes the card's HD audio function (D3hot -> D0), nothing else */
    {
        static nvxnu_gpu_t ag;
        unsigned char *c = nvxnu_host_pci_cfg_audio;
        const unsigned pm = 0x60;                     /* power management capability: id 1, next 0, PMCSR at +4 */

        memset(&ag, 0, sizeof ag);
        ag.nv.pci_info.bus = 1;
        memset(c, 0, 4096);
        c[0] = 0xde; c[1] = 0x10; c[2] = 0x34; c[3] = 0x12;      /* NVIDIA, some device */
        c[9] = 0x00; c[10] = 0x03; c[11] = 0x04;                 /* prog-if 0, subclass 3, class 4: 0x040300, HD audio */
        c[6] = 0x10;                                             /* status: capability list */
        c[0x34] = (unsigned char)pm; c[pm] = 1; c[pm + 1] = 0;
        c[pm + 4] = 3; c[pm + 5] = 0x81;                         /* PMCSR: D3hot, PME_En (bit 8), PME_Status (bit 15) set */
        nvxnu_host_pci_audio_present = 1;
        nv_audio_dynamic_power(&ag.nv);
        CHECK((c[pm + 4] & 3) == 0, "audio function woken to D0");
        CHECK(c[pm + 5] == 0x01, "PME_En kept, PME_Status not written back as 1");
        c[pm + 4] = 3;
        ag.nv.pci_info.function = 1;                              /* asked about the audio function itself: nothing */
        nv_audio_dynamic_power(&ag.nv);
        CHECK((c[pm + 4] & 3) == 3, "only the display function's call acts");
        ag.nv.pci_info.function = 0;
        c[11] = 0x03;                                             /* a display class function is never touched */
        nv_audio_dynamic_power(&ag.nv);
        CHECK((c[pm + 4] & 3) == 3, "not an HD audio controller: left alone");
        c[11] = 0x04; c[1] = 0x80;                                /* another vendor */
        nv_audio_dynamic_power(&ag.nv);
        CHECK((c[pm + 4] & 3) == 3, "not NVIDIA: left alone");
        c[1] = 0x10; c[6] = 0;                                    /* no capability list */
        nv_audio_dynamic_power(&ag.nv);
        CHECK((c[pm + 4] & 3) == 3, "no capability list: left alone");
        nvxnu_host_pci_audio_present = 0;
        nv_audio_dynamic_power(&ag.nv);                           /* no audio function: no crash */
        nv_audio_dynamic_power(NULL);
    }

    /* system memory, kernel and DMA mappings, user pages: nv.c, nv-vm.c, nv-dma.c, os-mlock.c */
    {
        static nvxnu_gpu_t mg;
        NvU64 pte[64], va[64], ua = 0;
        void *at = NULL, *at2 = NULL, *kp = NULL, *dpriv, *ul = NULL, *uat;
        NvU8 *k, *k2;
        NvU32 n = 0, i;
        static NvU8 userbuf[4 * 4096] __attribute__((aligned(4096)));

        EXPECT(nvxnu_gpu_init(&mg, (void *)0x3, 2), NV_OK);
        /* contiguous, zeroed, write-combined, 32-bit device: one aligned chunk below 4 GiB */
        unsigned long long sys0 = 0, sys1 = 0, peak = 0;
        nvxnu_vm_usage(&sys0, &peak);
        EXPECT(nv_alloc_pages(&mg.nv, 3, 4096, NV_TRUE, NV_MEMORY_WRITECOMBINED, NV_TRUE, NV_FALSE, -1, pte, &at), NV_OK);
        nvxnu_vm_usage(&sys1, &peak);
        CHECK(sys1 == sys0 + 3 * 4096 && peak >= sys1, "xnvg-sysmem counts the pages");
        CHECK(nvxnu_host_mem_live == 1 && nvxnu_host_mem_last_contig == 1 && nvxnu_host_mem_last_cache == NVXNU_CACHE_WC &&
              nvxnu_host_mem_last_mask == 0xffffffffull && nvxnu_host_mem_last_align == 16384, "contiguous chunk");
        k = nv_alloc_kernel_mapping(&mg.nv, at, 0, 16, 3 * 4096 - 16, &kp);
        CHECK(k != NULL && kp == NULL && (NvU64)(NvUPtr)k == pte[0] + 16, "the layer's own mapping is reused");
        CHECK(k[0] == 0 && k[3 * 4096 - 17] == 0, "zeroed when asked (by the KPI)");
        CHECK(nv_alloc_kernel_mapping(&mg.nv, at, 2, 0, 8192, &kp) == NULL, "past the end");
        EXPECT(nv_get_num_phys_pages(at, &n), NV_OK);
        CHECK(n == 3, "page count");
        EXPECT(nv_alloc_user_mapping(&mg.nv, at, 1, 8, 16, 3, &ua, &kp), NV_OK);
        CHECK(ua == pte[0] + 4096 + 8, "user mapping offset of a contiguous allocation");
        nv_inc_alloc_refcount(at);
        EXPECT(nv_free_pages(&mg.nv, 3, NV_TRUE, NV_MEMORY_WRITECOMBINED, at), NV_OK);
        CHECK(nvxnu_host_mem_live == 1, "still referenced: free deferred");
        nv_dec_alloc_refcount(&mg.nv, at);
        nv_inc_alloc_refcount(at);
        EXPECT(nv_free_pages(&mg.nv, 3, NV_TRUE, NV_MEMORY_WRITECOMBINED, at), NV_OK);
        CHECK(nvxnu_host_mem_live == 1, "the layer's own mapping still out: pages kept (cuc9)");
        nv_free_kernel_mapping(&mg.nv, at, k, kp);
        CHECK(nvxnu_host_mem_live == 0, "last reference and last mapping free");
        nvxnu_vm_usage(&sys1, &peak);
        CHECK(sys1 == sys0, "xnvg-sysmem back after the free");
        /* the usual order: unmapped first, then freed at once */
        EXPECT(nv_alloc_pages(&mg.nv, 2, 4096, NV_TRUE, NV_MEMORY_CACHED, NV_FALSE, NV_FALSE, -1, pte, &at), NV_OK);
        k = nv_alloc_kernel_mapping(&mg.nv, at, 0, 0, 8192, &kp);
        CHECK(k != NULL && kp == NULL, "own mapping");
        nv_free_kernel_mapping(&mg.nv, at, k, kp);
        EXPECT(nv_free_pages(&mg.nv, 2, NV_TRUE, NV_MEMORY_CACHED, at), NV_OK);
        CHECK(nvxnu_host_mem_live == 0, "unmapped then freed");
        /* H2: a mapping made from the physical pages (pages the RM already had: no mapping of the layer's) holds them too */
        {
            NvU64 gp = (NvU64)(NvUPtr)userbuf;
            EXPECT(nv_alias_pages(&mg.nv, 2, 4096, NV_TRUE, NV_MEMORY_CACHED, 0, &gp, NV_FALSE, &at), NV_OK);
            k = nv_alloc_kernel_mapping(&mg.nv, at, 0, 0, 8192, &kp);
            CHECK(k != NULL && kp != NULL, "mapped from the physical pages");
            log_reset();
            EXPECT(nv_free_pages(&mg.nv, 2, NV_TRUE, NV_MEMORY_CACHED, at), NV_OK);
            CHECK(strstr(nvxnu_host_log, "kept until unmapped") != NULL, "still mapped: pages kept");
            log_reset();
            nv_free_kernel_mapping(&mg.nv, at, k, kp);
            CHECK(strstr(nvxnu_host_log, "released with their last kernel mapping") != NULL, "freed with the mapping");
        }

        /* discontiguous 4 KiB pages: one chunk, per-page addresses; wider device: no mask */
        nv_set_dma_address_size(&mg.nv, 47);
        CHECK(mg.dma_dev.addressable_range.limit == 0x7fffffffffffull, "DMA window from the RM's width");
        /* D-K40: one physical lookup per contiguous run; runs of 3 pages, 1 MiB apart */
        nvxnu_host_mem_run_pages = 3;
        nvxnu_host_mem_phys_calls = 0;
        EXPECT(nv_alloc_pages(&mg.nv, 8, 4096, NV_FALSE, NV_MEMORY_UNCACHED, NV_TRUE, NV_FALSE, 0, pte, &at), NV_OK);
        CHECK(nvxnu_host_mem_phys_calls == 3 &&
              pte[1] == pte[0] + 4096 && pte[2] == pte[0] + 2 * 4096 && pte[3] == pte[0] + 3 * 4096 + (1ull << 20) &&
              pte[5] == pte[3] + 2 * 4096 && pte[6] == pte[0] + 6 * 4096 + (2ull << 20) && pte[7] == pte[6] + 4096,
              "physical runs: one lookup each, every page's address");
        EXPECT(nv_free_pages(&mg.nv, 8, NV_FALSE, NV_MEMORY_UNCACHED, at), NV_OK);
        nvxnu_host_mem_run_pages = 0;
        nvxnu_host_mem_phys_calls = 0;
        EXPECT(nv_alloc_pages(&mg.nv, 4, 4096, NV_FALSE, NV_MEMORY_CACHED, NV_FALSE, NV_FALSE, 0, pte, &at), NV_OK);
        CHECK(nvxnu_host_mem_live == 1 && nvxnu_host_mem_last_contig == 0 && nvxnu_host_mem_last_mask == ~0ull,
              "one discontiguous chunk, any address");
        CHECK(pte[3] == pte[0] + 3 * 4096 && nvxnu_host_mem_phys_calls == 1, "per-page physical addresses, one lookup");
        /* 64 KiB pages: one contiguous chunk per page */
        EXPECT(nv_alloc_pages(&mg.nv, 40, 65536, NV_FALSE, NV_MEMORY_UNCACHED, NV_FALSE, NV_FALSE, -1, va, &at2) == NV_OK
               ? NV_OK : NV_ERR_GENERIC, NV_OK);
        CHECK(nvxnu_host_mem_live == 1 + 3 && nvxnu_host_mem_last_contig == 1 && nvxnu_host_mem_last_align == 65536,
              "64 KiB pages: three contiguous chunks (16 + 16 + 8)");
        k = nv_alloc_kernel_mapping(&mg.nv, at2, 15, 0, 8192, &kp);
        CHECK(k == NULL || kp != NULL, "a range across chunks needs its own mapping");
        if (kp != NULL) nv_free_kernel_mapping(&mg.nv, at2, k, kp);
        EXPECT(nv_free_pages(&mg.nv, 40, NV_FALSE, NV_MEMORY_UNCACHED, at2), NV_OK);
        CHECK(nvxnu_host_mem_live == 1, "chunks freed");

        /* pages larger than macOS finds without walking all its memory: the RM is told there are none, and a caller that
         * asks for one all the same hears no at once, with nothing asked of macOS. One contiguous piece of any size is
         * another thing: it has no smaller way, and is still looked for */
        CHECK(os_max_page_size == 65536, "64 KiB is the largest page the RM is told of");
        nvxnu_host_mem_last_align = 1;
        EXPECT(nv_alloc_pages(&mg.nv, 8, 2ull << 20, NV_FALSE, NV_MEMORY_CACHED, NV_TRUE, NV_FALSE, -1, va, &at2), NV_ERR_NO_MEMORY);
        CHECK(nvxnu_host_mem_last_align == 1 && nvxnu_host_mem_live == 1, "2 MiB pages: no, without asking macOS");
        EXPECT(nv_alloc_pages(&mg.nv, 32, 2ull << 20, NV_TRUE, NV_MEMORY_CACHED, NV_TRUE, NV_FALSE, -1, va, &at2), NV_OK);
        CHECK(nvxnu_host_mem_last_contig == 1 && nvxnu_host_mem_last_align == 32 * 4096, "one contiguous piece: looked for");
        EXPECT(nv_free_pages(&mg.nv, 32, NV_TRUE, NV_MEMORY_CACHED, at2), NV_OK);

        /* DMA mapping: CPU physical in, bus out, checked against the window */
        for (i = 0; i < 4; i++) va[i] = pte[i];
        dpriv = at;
        EXPECT(nv_dma_map_alloc(mg.nv.dma_dev, 4, va, NV_FALSE, NV_FALSE, &dpriv), NV_OK);
        CHECK(dpriv != at && va[2] == pte[2] && nvxnu_host_dma_live == 1, "bus addresses (identity here)");
        EXPECT(nv_dma_unmap_alloc(mg.nv.dma_dev, 4, va, &dpriv), NV_OK);
        CHECK(nvxnu_host_dma_live == 0, "unmapped");
        EXPECT(nv_dma_unmap_alloc(mg.nv.dma_dev, 4, va, NULL), NV_ERR_NOT_SUPPORTED);
        nv_set_dma_address_size(&mg.nv, 12);           /* a window too small for these pages */
        for (i = 0; i < 4; i++) va[i] = pte[i];
        dpriv = at;
        EXPECT(nv_dma_map_alloc(mg.nv.dma_dev, 4, va, NV_FALSE, NV_FALSE, &dpriv), NV_ERR_INVALID_ADDRESS);
        CHECK(dpriv == at && nvxnu_host_dma_live == 0, "refused and undone");
        nv_set_dma_address_size(&mg.nv, 64);
        EXPECT(nv_free_pages(&mg.nv, 4, NV_FALSE, NV_MEMORY_CACHED, at), NV_OK);
        CHECK(nvxnu_host_mem_live == 0, "freed");

        /* argument and context checks */
        EXPECT(nv_alloc_pages(&mg.nv, 1, 0, NV_FALSE, NV_MEMORY_CACHED, NV_FALSE, NV_FALSE, -1, pte, &at), NV_ERR_INVALID_ARGUMENT);
        EXPECT(nv_alloc_pages(&mg.nv, 1, 4096, NV_FALSE, NV_MEMORY_CACHED, NV_FALSE, NV_FALSE, 1, pte, &at), NV_ERR_INVALID_ARGUMENT);
        EXPECT(nv_alloc_pages(&mg.nv, 1, 4096, NV_FALSE, 7, NV_FALSE, NV_FALSE, -1, pte, &at), NV_ERR_INVALID_ARGUMENT);
        nvxnu_kpi_set_interrupts(0);
        EXPECT(nv_alloc_pages(&mg.nv, 1, 4096, NV_FALSE, NV_MEMORY_CACHED, NV_FALSE, NV_FALSE, -1, pte, &at), NV_ERR_NO_MEMORY);
        nvxnu_kpi_set_interrupts(1);
        nvxnu_host_mem_fail_after = 1;                 /* the second chunk fails: nothing leaks */
        EXPECT(nv_alloc_pages(&mg.nv, 32, 65536, NV_FALSE, NV_MEMORY_CACHED, NV_FALSE, NV_FALSE, -1, va, &at), NV_ERR_NO_MEMORY);
        CHECK(nvxnu_host_mem_live == 0, "partial allocation undone");

        /* aliased and registered physical pages: mapped on demand */
        pte[0] = (NvU64)(NvUPtr)userbuf;
        EXPECT(nv_alias_pages(&mg.nv, 2, 4096, 1, NV_MEMORY_UNCACHED, 0, pte, NV_FALSE, &at), NV_OK);
        k = nv_alloc_kernel_mapping(&mg.nv, at, 0, 4, 100, &kp);
        CHECK(k == userbuf + 4 && kp != NULL && nvxnu_host_maps_live == 1, "aliased pages mapped on demand");
        nv_free_kernel_mapping(&mg.nv, at, k, kp);
        CHECK(nvxnu_host_maps_live == 0, "kernel mapping released");
        EXPECT(nv_free_pages(&mg.nv, 2, NV_TRUE, NV_MEMORY_UNCACHED, at), NV_OK);
        va[0] = (NvU64)(NvUPtr)userbuf; va[1] = va[0] + 4096;
        EXPECT(nv_register_phys_pages(&mg.nv, va, 2, NV_MEMORY_CACHED, &at), NV_OK);
        k = nv_alloc_kernel_mapping(&mg.nv, at, 1, 0, 10, &kp);
        CHECK(k == userbuf + 4096 && kp != NULL, "registered physical pages mapped on demand");
        nv_free_kernel_mapping(&mg.nv, at, k, kp);
        nv_unregister_phys_pages(&mg.nv, at);
        {   /* PA4: NVGA's page list (struct nvg_sgt) as the RM's sg_table */
            unsigned long long pl[2] = { va[0], va[1] };
            struct nvg_sgt sg = { NVG_SGT_MAGIC, 0, 2, pl }, bad = sg;
            void *ip = (void *)&sg, *sat = NULL; struct sg_table *rs = (struct sg_table *)(void *)&sg;
            NvU64 got[2] = { 0, 0 };
            EXPECT(nv_dma_import_sgt(NULL, (struct sg_table *)(void *)&sg, NULL), NV_OK);
            bad.magic = 0; EXPECT(nv_dma_import_sgt(NULL, (struct sg_table *)(void *)&bad, NULL), NV_ERR_NOT_SUPPORTED);
            bad = sg; bad.phys = NULL; EXPECT(nv_dma_import_sgt(NULL, (struct sg_table *)(void *)&bad, NULL), NV_ERR_NOT_SUPPORTED);
            EXPECT(nv_dma_import_sgt(NULL, NULL, NULL), NV_ERR_NOT_SUPPORTED);
            EXPECT(nv_register_sgt(&mg.nv, got, 3, NV_MEMORY_CACHED, &sat, rs, ip, NV_FALSE), NV_ERR_INVALID_ARGUMENT);
            EXPECT(nv_register_sgt(&mg.nv, got, 2, NV_MEMORY_CACHED, &sat, rs, ip, NV_TRUE), NV_ERR_INVALID_ARGUMENT);
            pl[1] = va[1] + 1;
            EXPECT(nv_register_sgt(&mg.nv, got, 2, NV_MEMORY_CACHED, &sat, rs, ip, NV_FALSE), NV_ERR_INVALID_ADDRESS);
            pl[1] = va[1];
            EXPECT(nv_register_sgt(&mg.nv, got, 2, NV_MEMORY_UNCACHED, &sat, rs, ip, NV_FALSE), NV_OK);
            CHECK(got[0] == va[0] && got[1] == va[1] && sat != NULL, "sgt pages registered");
            pl[0] = pl[1] = 0;                         /* the record is the caller's: the registration kept its own copy */
            k = nv_alloc_kernel_mapping(&mg.nv, sat, 1, 0, 10, &kp);
            CHECK(k == userbuf + 4096 && kp != NULL, "sgt pages mapped on demand");
            nv_free_kernel_mapping(&mg.nv, sat, k, kp);
            struct sg_table *os = rs; void *oip = NULL;
            nv_unregister_sgt(&mg.nv, &os, &oip, sat);
            CHECK(os == NULL && oip == ip, "sgt unregistered, import handed back");
        }

        /* user pages: lock, register, DMA-map from the user pages, unregister, unlock */
        EXPECT(os_lock_user_pages(NULL, 2, &ul, 1), NV_ERR_INVALID_ADDRESS);
        nvxnu_kpi_set_interrupts(0);
        EXPECT(os_lock_user_pages(userbuf, 2, &ul, 1), NV_ERR_NOT_SUPPORTED);
        nvxnu_kpi_set_interrupts(1);
        {   /* R6: the pin ceiling (3/4 of RAM for users; root and WindowServer free) */
            extern int nvxnu_pin_admit(NvU64, NvU64, unsigned int);
            extern unsigned long long nvxnu_host_ram;
            CHECK(nvxnu_pin_admit(6, 8 * 4096, 501) && !nvxnu_pin_admit(7, 8 * 4096, 501), "user pins up to 3/4 of RAM");
            CHECK(nvxnu_pin_admit(8, 8 * 4096, 0) && nvxnu_pin_admit(8, 8 * 4096, 88), "root and WindowServer unlimited");
            unsigned long long ram = nvxnu_host_ram; unsigned int eu = nvxnu_host_euid;
            nvxnu_host_ram = 4 * 4096; nvxnu_host_euid = 501;
            EXPECT(os_lock_user_pages(userbuf, 4, &ul, 1), NV_ERR_NO_MEMORY);
            nvxnu_host_euid = 88;
            EXPECT(os_lock_user_pages(userbuf, 4, &ul, 1), NV_OK);
            EXPECT(os_unlock_user_pages(4, ul, 1), NV_OK);
            nvxnu_host_ram = ram; nvxnu_host_euid = eu;
        }
        EXPECT(os_lock_user_pages(userbuf, 4, &ul, 1), NV_OK);
        CHECK(nvxnu_host_wired_live == 1, "user range wired");
        uat = ul;
        EXPECT(nv_register_user_pages(&mg.nv, 4, va, NULL, &uat, NV_FALSE), NV_OK);
        CHECK(va[1] == (NvU64)(NvUPtr)userbuf + 4096, "physical addresses of the user pages");
        k2 = nv_alloc_kernel_mapping(&mg.nv, uat, 0, 0, 3 * 4096, &kp);
        CHECK(k2 == userbuf && kp != NULL, "user pages mapped in the kernel");
        nv_free_kernel_mapping(&mg.nv, uat, k2, kp);
        dpriv = uat;
        for (i = 0; i < 4; i++) pte[i] = 0;            /* the user pages' addresses come from the allocation */
        EXPECT(nv_dma_map_alloc(mg.nv.dma_dev, 4, pte, NV_FALSE, NV_TRUE, &dpriv), NV_OK);
        CHECK(pte[3] == va[3], "DMA of user pages uses their physical addresses");
        EXPECT(nv_dma_unmap_alloc(mg.nv.dma_dev, 4, pte, &dpriv), NV_OK);
        nv_unregister_user_pages(&mg.nv, 4, NULL, &uat);
        CHECK(uat == ul, "lock handed back for unlocking");
        EXPECT(os_unlock_user_pages(4, ul, 1), NV_OK);
        CHECK(nvxnu_host_wired_live == 0, "unwired");
        /* H2/F1: user pages given up while still mapped in the kernel stay wired until the mapping goes */
        EXPECT(os_lock_user_pages(userbuf, 4, &ul, 1), NV_OK);
        uat = ul;
        EXPECT(nv_register_user_pages(&mg.nv, 4, va, NULL, &uat, NV_FALSE), NV_OK);
        k2 = nv_alloc_kernel_mapping(&mg.nv, uat, 0, 0, 3 * 4096, &kp);
        dpriv = uat;
        nv_unregister_user_pages(&mg.nv, 4, NULL, &uat);
        EXPECT(os_unlock_user_pages(4, ul, 1), NV_OK);
        CHECK(nvxnu_host_wired_live == 1, "kept wired");
        nv_free_kernel_mapping(&mg.nv, dpriv, k2, kp);
        CHECK(nvxnu_host_wired_live == 0, "unwired with the last mapping, record freed (no leak)");
        /* F1: the same for pages that are not the layer's (ASan says if the record is not freed) */
        {
            NvU64 gp = (NvU64)(NvUPtr)userbuf;
            EXPECT(nv_register_phys_pages(&mg.nv, &gp, 1, NV_MEMORY_CACHED, &dpriv), NV_OK);
            k2 = nv_alloc_kernel_mapping(&mg.nv, dpriv, 0, 0, 4096, &kp);
            log_reset();
            nv_unregister_phys_pages(&mg.nv, dpriv);
            nv_free_kernel_mapping(&mg.nv, dpriv, k2, kp);
            CHECK(strstr(nvxnu_host_log, "released with their last kernel mapping") != NULL, "record released");
        }
        EXPECT(os_lookup_user_io_memory(userbuf, 1, (NvU64 **)&kp), NV_ERR_INVALID_ADDRESS);

        /* kernel space mappings */
        CHECK(os_map_kernel_space(0, 4096, NV_MEMORY_UNCACHED) == NULL &&
              os_map_kernel_space(0, 4096, NV_MEMORY_WRITECOMBINED) == NULL && nvxnu_host_maps_live == 0,
              "address 0: never uncached or write-combined");
        k = os_map_kernel_space(0, 0x600, NV_MEMORY_CACHED);   /* x86emu's BIOS data area, as Linux's direct map */
        CHECK(k != NULL && nvxnu_host_maps_live == 1, "address 0 cached: mapped");
        os_unmap_kernel_space(k, 0x600);
        CHECK(nvxnu_host_maps_live == 0, "address 0: unmapped");
        k = os_map_kernel_space((NvU64)(NvUPtr)userbuf, 4096, NV_MEMORY_WRITECOMBINED);
        CHECK(k == userbuf && nvxnu_host_maps_live == 1, "mapped");
        CHECK(os_map_kernel_space(0x1000, 4096, 9) == NULL, "unknown mode");
        os_unmap_kernel_space(k, 4096);
        CHECK(nvxnu_host_maps_live == 0, "unmapped through the registry");
        CHECK(os_map_device_paddr_range_protected(0x1000, 4096) == NULL, "no protected device mappings");

        /* the rest of the DMA and mapping answers */
        CHECK(nv_requires_dma_remap(&mg.nv) == NV_TRUE, "page arrays are CPU physical");
        CHECK(nv_dma_is_map_resource_usable(mg.nv.dma_dev) == NV_FALSE, "no dma_map_resource");
        ua = 0x1000;
        EXPECT(nv_dma_map_mmio(mg.nv.dma_dev, 1, &ua), NV_OK);
        CHECK(ua == 0x1000, "peer MMIO passes through");
        EXPECT(nv_revoke_gpu_mappings(&mg.nv), NV_OK);
        EXPECT(nv_revoke_gpu_mappings(&nvxnu_ctl_gpu()->nv), NV_ERR_NOT_SUPPORTED);
        EXPECT(nv_get_phys_pages(at, NULL, &n), NV_ERR_INVALID_ARGUMENT);
        nvxnu_gpu_fini(&mg);
    }

    /* Linux features macOS lacks: dma-buf, NUMA pages, SVA, page offlining */
    {
        void *h = (void *)1;
        NvU32 pasid = 7;
        NvU64 a = 0, b = 0;
        NvBool id = NV_FALSE;
        EXPECT(nv_dma_import_from_fd(NULL, 3, NV_FALSE, NULL, NULL, NULL), NV_ERR_NOT_SUPPORTED);
        EXPECT(os_alloc_pages_node(0, 4096, 0, &a), NV_ERR_NOT_SUPPORTED);
        EXPECT(os_iommu_sva_bind(NULL, NULL, &pasid), NV_ERR_INVALID_ARGUMENT);
        EXPECT(os_iommu_sva_bind(NULL, &h, &pasid), NV_ERR_INVALID_STATE);
        CHECK(h == NULL && pasid == 0, "SVA outputs cleared");
        EXPECT(os_offline_page_at_address(0x1000), NV_ERR_NOT_SUPPORTED);
        EXPECT(nv_dma_init_sysmem_window_for_fabric_access(NULL, 0, &a, &b, &id), NV_ERR_INVALID_ARGUMENT);
        EXPECT(nv_dma_init_sysmem_window_for_fabric_access(NULL, 4096, &a, &b, &id), NV_ERR_NOT_SUPPORTED);
        CHECK(nv_dma_get_dev_pagemap(0x1000) == NULL, "no coherent device pagemap");
    }

    /* generated stubs: honest answer and one log line each */
    log_reset();
    EXPECT(os_get_numa_node_memory_usage(0, NULL, NULL), NV_ERR_NOT_SUPPORTED);
    EXPECT(os_get_numa_node_memory_usage(0, NULL, NULL), NV_ERR_NOT_SUPPORTED);
    CHECK(strcmp(nvxnu_host_log, "NVRM-xnu: STUB os_get_numa_node_memory_usage\n") == 0, "stub logs once");

    nvxnu_test_device(&pass, &fail);  /* ends with nvxnu_module_stop, which stops the layer */
    nvxnu_layer_fini();
    printf("K0E conformance pass %d fail %d\n", pass, fail);
    return fail != 0;
}
