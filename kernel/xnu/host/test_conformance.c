/*
 * D-K14: run the NVIDIA side of the XNU layer on the host and compare each return code with what Linux's
 * kernel-open returns for the same call in the same context (thread, interrupts disabled, inside rm_isr).
 * Only return codes and observable effects are checked; nothing simulates a GPU or the RM.
 */
#include "os-interface.h"
#include "nv.h"
#include "nvxnu_internal.h"
#include "nvxnu_state.h"
#include "events/gpu/gpu_event_defs.h"
#include <pthread.h>
#include <unistd.h>
#include <stdio.h>
#include <string.h>

extern char nvxnu_host_log[];
extern size_t nvxnu_host_log_len;
extern int nvxnu_host_superuser;
extern unsigned int nvxnu_host_euid;
extern const char *nvxnu_host_registry_dwords;

/* Test-only: the registry read os_dbg_init makes. The real one is the RM's (osapi.c). */
NV_STATUS NV_API_CALL rm_read_registry_dword(nvidia_stack_t *sp, nv_state_t *nv, const char *k, NvU32 *d)
{
    (void)sp; (void)nv; (void)k; (void)d;
    return NV_ERR_OBJECT_NOT_FOUND;
}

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

static int pass, fail;
#define CHECK(cond, what) do { if (cond) pass++; else { fail++; printf("FAIL %s:%d %s\n", __FILE__, __LINE__, what); } } while (0)
#define EXPECT(expr, code) CHECK((expr) == (code), #expr " == " #code)

static void log_reset(void) { nvxnu_host_log_len = 0; nvxnu_host_log[0] = 0; }

static void *sema_holder;
static void *up_later(void *arg) { (void)arg; nvxnu_kpi_sleep_ms(20); os_release_semaphore(sema_holder); return NULL; }
static os_wait_queue *wq;
static void *wake_later(void *arg) { (void)arg; nvxnu_kpi_sleep_ms(20); os_wake_up(wq); return NULL; }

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
        EXPECT(os_allocate_temporary_file(&pi, 4096), NV_ERR_OPERATING_SYSTEM);
        EXPECT(os_read_file(NULL, NULL, 0, 0), NV_ERR_NOT_SUPPORTED);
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

    /* generated stubs: honest answer and one log line each */
    log_reset();
    EXPECT(os_get_numa_node_memory_usage(0, NULL, NULL), NV_ERR_NOT_SUPPORTED);
    EXPECT(os_get_numa_node_memory_usage(0, NULL, NULL), NV_ERR_NOT_SUPPORTED);
    CHECK(strcmp(nvxnu_host_log, "NVRM-xnu: STUB os_get_numa_node_memory_usage\n") == 0, "stub logs once");

    nvxnu_layer_fini();
    printf("K0E conformance pass %d fail %d\n", pass, fail);
    return fail != 0;
}
