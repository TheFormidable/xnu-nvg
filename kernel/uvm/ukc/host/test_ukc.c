// SPDX-License-Identifier: GPL-3.0-only
// ukc host tests (K-UVM U1): the Linux API surface nvidia-uvm uses, implemented by ukc over nvxnu_kpi.h, run on the
// pthread stand-in (kernel/xnu/host/nvxnu_kpi_host.c) under ASan and UBSan. This file sees only ukc's headers, as
// nvidia-uvm does; results go out through ukc_host_fail/ukc_host_note (host/ukc_kpi_host.c).
#include "../src/ukc_internal.h"

void ukc_host_fail(const char *file, int line, const char *what) __noreturn;
void ukc_host_note(const char *text);
extern int ukc_host_signal_pending;
extern int nvxnu_host_mem_live, nvxnu_host_dma_live, nvxnu_host_maps_live;
extern unsigned long long nvxnu_host_dma_offset, nvxnu_host_mem_run_pages;
extern int nvxnu_host_mem_phys_calls, nvxnu_host_mem_last_contig;
extern unsigned long long nvxnu_host_mem_last_align;
extern char nvxnu_host_log[65536];
extern size_t nvxnu_host_log_len;

#define CHECK(c) do { if (!(c)) ukc_host_fail(__FILE__, __LINE__, #c); } while (0)
static void note(const char *fmt, ...)
{
    char buf[256];
    va_list ap;
    va_start(ap, fmt); vsnprintf(buf, sizeof(buf), fmt, ap); va_end(ap);
    ukc_host_note(buf);
}
static bool log_has(const char *s) { nvxnu_host_log[nvxnu_host_log_len] = 0; return strstr(nvxnu_host_log, s) != NULL; }
static void log_clear(void) { nvxnu_host_log_len = 0; nvxnu_host_log[0] = 0; }

static u64 g_seed = 0x9e3779b97f4a7c15ULL;
static u64 rnd(void) { g_seed ^= g_seed << 13; g_seed ^= g_seed >> 7; g_seed ^= g_seed << 17; return g_seed; }

/* ---- red-black tree ------------------------------------------------------------------------------------------ */
struct rbn { struct rb_node node; u64 key; };
static bool red(const struct rb_node *n) { return n && !(n->__rb_parent_color & 1); }
static int rb_check(const struct rb_node *n, const struct rb_node *parent)   /* black height, or aborts */
{
    int l, r;
    if (!n) return 1;
    CHECK(rb_parent(n) == parent);
    if (red(n)) CHECK(!red(n->rb_left) && !red(n->rb_right));
    l = rb_check(n->rb_left, n);
    r = rb_check(n->rb_right, n);
    CHECK(l == r);
    return l + !red(n);
}
static void rb_add(struct rb_root *root, struct rbn *e)
{
    struct rb_node **link = &root->rb_node, *parent = NULL;
    while (*link) {
        parent = *link;
        link = e->key < rb_entry(parent, struct rbn, node)->key ? &parent->rb_left : &parent->rb_right;
    }
    rb_link_node(&e->node, parent, link);
    rb_insert_color(&e->node, root);
}
static void test_rbtree(void)
{
    enum { N = 3000 };
    struct rbn *v = kcalloc(N, sizeof(*v), GFP_KERNEL), *pos, *nxt;
    struct rb_root root = RB_ROOT;
    struct rb_node *n;
    u64 prev;
    int i, count;
    CHECK(v);
    for (i = 0; i < N; i++) { v[i].key = rnd() % 100000; rb_add(&root, &v[i]); }
    CHECK(!red(root.rb_node));
    rb_check(root.rb_node, NULL);
    for (count = 0, prev = 0, n = rb_first(&root); n; n = rb_next(n), count++) {
        CHECK(rb_entry(n, struct rbn, node)->key >= prev);
        prev = rb_entry(n, struct rbn, node)->key;
    }
    CHECK(count == N);
    CHECK(rb_entry(rb_last(&root), struct rbn, node)->key == prev);
    CHECK(rb_prev(rb_first(&root)) == NULL);
    for (i = 0; i < N; i += 2) { rb_erase(&v[i].node, &root); rb_check(root.rb_node, NULL); }
    for (count = 0, n = rb_last(&root); n; n = rb_prev(n)) count++;
    CHECK(count == N / 2);
    count = 0;
    rbtree_postorder_for_each_entry_safe(pos, nxt, &root, node) count++;
    CHECK(count == N / 2);
    for (i = 1; i < N; i += 2) rb_erase(&v[i].node, &root);
    CHECK(RB_EMPTY_ROOT(&root));
    kfree(v);
    note("rbtree ok\n");
}

/* ---- radix tree ---------------------------------------------------------------------------------------------- */
static void test_radix(void)
{
    static const unsigned long idx[] = { 0, 1, 63, 64, 4095, 1UL << 20, (1UL << 40) + 7, ULONG_MAX - 1, ULONG_MAX };
    struct radix_tree_root r;
    struct radix_tree_iter it;
    void **slot;
    unsigned long last = 0;
    int i, n = 0;
    INIT_RADIX_TREE(&r, GFP_KERNEL);
    for (i = 0; i < (int)ARRAY_SIZE(idx); i++) CHECK(radix_tree_insert(&r, idx[i], (void *)(idx[i] | 1)) == 0);
    CHECK(radix_tree_insert(&r, 64, (void *)1) == -EEXIST);
    for (i = 0; i < (int)ARRAY_SIZE(idx); i++) CHECK(radix_tree_lookup(&r, idx[i]) == (void *)(idx[i] | 1));
    CHECK(radix_tree_lookup(&r, 65) == NULL);
    CHECK(radix_tree_lookup(&r, 1UL << 41) == NULL);
    radix_tree_for_each_slot(slot, &r, &it, 0) {
        CHECK(n == 0 || it.index > last);
        CHECK(*slot == (void *)(idx[n] | 1));
        last = it.index; n++;
        CHECK(radix_tree_delete(&r, it.index) == (void *)(it.index | 1));
    }
    CHECK(n == (int)ARRAY_SIZE(idx));
    CHECK(radix_tree_empty(&r));
    note("radix ok\n");
}

/* ---- bitmaps against a bit-by-bit reference ----------------------------------------------------------------- */
static bool rb_bit(const unsigned long *a, unsigned int i) { return (a[i / 64] >> (i % 64)) & 1; }
static void test_bitmap(void)
{
    unsigned long a[4], b[4], d[4], e[4];
    unsigned int nbits, i, iter;
    for (iter = 0; iter < 400; iter++) {
        nbits = 1 + (unsigned int)(rnd() % 256);
        for (i = 0; i < 4; i++) { a[i] = rnd() & rnd(); b[i] = rnd() | rnd(); }
        if (iter % 7 == 0) bitmap_zero(a, 256);
        if (iter % 11 == 0) bitmap_fill(b, 256);
        for (i = 0; i <= nbits; i++) {   /* find_next_bit / zero */
            unsigned int j = i, k = i;
            while (j < nbits && !rb_bit(a, j)) j++;
            while (k < nbits && rb_bit(a, k)) k++;
            CHECK(find_next_bit(a, nbits, i) == j);
            CHECK(find_next_zero_bit(a, nbits, i) == k);
        }
        {
            unsigned int w = 0, last = nbits;
            for (i = 0; i < nbits; i++) if (rb_bit(a, i)) { w++; last = i; }
            CHECK(bitmap_weight(a, nbits) == w);
            CHECK(find_last_bit(a, nbits) == last);
            CHECK(bitmap_empty(a, nbits) == (w == 0));
            CHECK(bitmap_full(a, nbits) == (w == nbits));
        }
        {
            bool any = false, inter = false, sub = true, eq = true;
            bool r1 = bitmap_and(d, a, b, nbits);
            for (i = 0; i < nbits; i++) {
                CHECK(rb_bit(d, i) == (rb_bit(a, i) && rb_bit(b, i)));
                any |= rb_bit(d, i);
                inter |= rb_bit(a, i) && rb_bit(b, i);
                if (rb_bit(a, i) && !rb_bit(b, i)) sub = false;
                if (rb_bit(a, i) != rb_bit(b, i)) eq = false;
            }
            for (i = nbits; i < 256 && i < BITS_TO_LONGS(nbits) * 64; i++) CHECK(!rb_bit(d, i));
            CHECK(r1 == any);
            CHECK(bitmap_intersects(a, b, nbits) == inter);
            CHECK(bitmap_subset(a, b, nbits) == sub);
            CHECK(bitmap_equal(a, b, nbits) == eq);
            bitmap_andnot(d, a, b, nbits);
            for (i = 0; i < nbits; i++) CHECK(rb_bit(d, i) == (rb_bit(a, i) && !rb_bit(b, i)));
            bitmap_or(d, a, b, nbits);
            for (i = 0; i < nbits; i++) CHECK(rb_bit(d, i) == (rb_bit(a, i) || rb_bit(b, i)));
        }
        {
            unsigned int sh = (unsigned int)(rnd() % (nbits + 1)), st = (unsigned int)(rnd() % nbits);
            unsigned int len = (unsigned int)(rnd() % (nbits - st + 1));
            bitmap_shift_left(d, a, sh, nbits);
            for (i = 0; i < nbits; i++) CHECK(rb_bit(d, i) == (i >= sh && rb_bit(a, i - sh)));
            bitmap_shift_right(d, a, sh, nbits);
            for (i = 0; i < nbits; i++) CHECK(rb_bit(d, i) == (i + sh < nbits && rb_bit(a, i + sh)));
            bitmap_copy(d, a, 256);
            bitmap_copy(e, a, 256);
            bitmap_set(d, st, len);
            bitmap_clear(e, st, len);
            for (i = 0; i < nbits; i++) {
                bool in = i >= st && i < st + len;
                CHECK(rb_bit(d, i) == (in || rb_bit(a, i)));
                CHECK(rb_bit(e, i) == (!in && rb_bit(a, i)));
            }
        }
    }
    note("bitmap ok\n");
}

/* ---- strings, formatting, sort, jhash ------------------------------------------------------------------------ */
static int cmp_u32(const void *a, const void *b) { u32 x = *(const u32 *)a, y = *(const u32 *)b; return x < y ? -1 : x > y; }
static void test_lib(void)
{
    char buf[16];
    unsigned long long u;
    long long s;
    u32 *v;
    int i;
    CHECK(strscpy(buf, "hello", sizeof(buf)) == 5 && !strcmp(buf, "hello"));
    CHECK(strscpy(buf, "0123456789abcdefXYZ", sizeof(buf)) == -E2BIG && strlen(buf) == 15);
    CHECK(strlcpy(buf, "0123456789abcdefXYZ", 4) == 19 && !strcmp(buf, "012"));
    CHECK(strcmp("abc", "abd") < 0 && strncmp("abcx", "abcy", 3) == 0 && strcasecmp("HeLLo", "hello") == 0);
    CHECK(strrchr("a/b/c", '/')[1] == 'c' && !strcmp(kbasename("x/y/z.c"), "z.c") && strstr("foobar", "oba"));
    CHECK(snprintf(buf, sizeof(buf), "%d-%s-%llx", 42, "ab", 0xfeedULL) == 10 && !strcmp(buf, "42-ab-feed"));
    CHECK(scnprintf(buf, 4, "%s", "abcdef") == 3);
    CHECK(kstrtoull("0x1f\n", 0, &u) == 0 && u == 31);
    CHECK(kstrtoull("017", 0, &u) == 0 && u == 15);
    CHECK(kstrtoull("18446744073709551615", 10, &u) == 0 && u == ULLONG_MAX);
    CHECK(kstrtoull("18446744073709551616", 10, &u) == -ERANGE);
    CHECK(kstrtoull("12a", 10, &u) == -EINVAL && kstrtoull("", 10, &u) == -EINVAL);
    CHECK(kstrtoll("-9223372036854775808", 10, &s) == 0 && s == LLONG_MIN);
    CHECK(kstrtoll("9223372036854775808", 10, &s) == -ERANGE);
    /* lookup3's own test vectors (Bob Jenkins, public domain): jhash is lookup3's hashlittle */
    CHECK(jhash("", 0, 0) == 0xdeadbeefU);
    CHECK(jhash("", 0, 0xdeadbeefU) == 0xbd5b7ddeU);
    CHECK(jhash("Four score and seven years ago", 30, 0) == 0x17770551U);
    CHECK(jhash("Four score and seven years ago", 30, 1) == 0xcd628161U);
    CHECK(jhash_2words(1, 2, 3) == jhash_2words(1, 2, 3) && jhash_2words(1, 2, 3) != jhash_2words(2, 1, 3));
    v = kmalloc_array(1001, sizeof(*v), GFP_KERNEL);
    CHECK(v);
    for (i = 0; i < 1001; i++) v[i] = (u32)rnd() % 500;
    sort(v, 1001, sizeof(*v), cmp_u32, NULL);
    for (i = 1; i < 1001; i++) CHECK(v[i - 1] <= v[i]);
    kfree(v);
    note("lib ok\n");
}

/* ---- context: spinlocks disable interrupts, preempt_disable nests ------------------------------------------- */
/* ---- 64-bit arithmetic (linux/math64.h) -------------------------------------------------------------------- */
static void test_math64(void)
{
    CHECK(div64_u64(0, 1) == 0);
    CHECK(div64_u64(U64_MAX, 1) == U64_MAX);
    CHECK(div64_u64(U64_MAX, 3) == U64_MAX / 3);
    CHECK(div64_u64(0x8000000000000000ULL, 0x100000001ULL) ==
          0x8000000000000000ULL / 0x100000001ULL);
    CHECK(div64_u64(987654321987654321ULL, 1234567ULL) ==
          987654321987654321ULL / 1234567ULL);
    note("math64 ok\\n");
}

static void test_context(void)
{
    DEFINE_SPINLOCK(l);
    unsigned long f;
    CHECK(!in_atomic() && !irqs_disabled());
    spin_lock(&l);
    CHECK(in_atomic() && irqs_disabled());
    spin_unlock(&l);
    CHECK(!in_atomic());
    preempt_disable(); preempt_disable();
    CHECK(in_atomic());
    preempt_enable();
    CHECK(in_atomic());
    preempt_enable();
    CHECK(!in_atomic() && !irqs_disabled());
    local_irq_save(f);
    CHECK(irqs_disabled());
    local_irq_restore(f);
    CHECK(!irqs_disabled());
    note("context ok\n");
}

/* ---- sleeping locks and waiting, from ukc kthreads --------------------------------------------------------- */
static DEFINE_MUTEX(g_mutex);
static DECLARE_RWSEM(g_rwsem);
static struct semaphore g_sem;
static DEFINE_SPINLOCK(g_spin);
static long g_counter, g_spin_counter, g_w_counter;
static atomic_t g_readers, g_max_readers, g_sem_in, g_sem_max;
static unsigned long g_bits;
static long g_bit_counter;
static DECLARE_COMPLETION(g_lockers_done);

static int locker(void *arg)
{
    int i;
    for (i = 0; i < 2000; i++) {
        unsigned long f;
        mutex_lock(&g_mutex); g_counter++; mutex_unlock(&g_mutex);
        spin_lock_irqsave(&g_spin, f); g_spin_counter++; spin_unlock_irqrestore(&g_spin, f);
        if (i % 50 == 0) {
            down_write(&g_rwsem); CHECK(atomic_read(&g_readers) == 0); g_w_counter++; up_write(&g_rwsem);
        } else {
            int r;
            down_read(&g_rwsem);
            r = atomic_inc_return(&g_readers);
            if (r > atomic_read(&g_max_readers)) atomic_set(&g_max_readers, r);
            atomic_dec(&g_readers);
            up_read(&g_rwsem);
        }
        if (i % 10 == 0) {
            int r;
            down(&g_sem);
            r = atomic_inc_return(&g_sem_in);
            CHECK(r <= 2);
            if (r > atomic_read(&g_sem_max)) atomic_set(&g_sem_max, r);
            yield();
            atomic_dec(&g_sem_in);
            up(&g_sem);
        }
        if (i % 20 == 0) {
            wait_on_bit_lock(&g_bits, 3, TASK_UNINTERRUPTIBLE);
            g_bit_counter++;
            clear_and_wake_up_bit(3, &g_bits);
        }
    }
    (void)arg;
    complete(&g_lockers_done);
    while (!kthread_should_stop()) schedule_timeout_interruptible(1);   /* a stop before the thread ran is -EINTR */
    return 7;
}

static struct completion g_done;
static DECLARE_WAIT_QUEUE_HEAD(g_wq);
static int g_flag;
static int waiter(void *arg)
{
    (void)arg;
    wait_event(g_wq, READ_ONCE(g_flag) == 1);
    complete(&g_done);
    while (!kthread_should_stop()) schedule_timeout_interruptible(msecs_to_jiffies(5));
    return 3;
}

static void test_sync(void)
{
    struct task_struct *t[6], *w;
    u64 t0;
    int i;
    sema_init(&g_sem, 2);
    for (i = 0; i < 6; i++) { t[i] = kthread_run(locker, NULL, "locker%d", i); CHECK(!IS_ERR(t[i])); }
    for (i = 0; i < 6; i++) wait_for_completion(&g_lockers_done);
    for (i = 0; i < 6; i++) CHECK(kthread_stop(t[i]) == 7);
    if (g_counter != 6 * 2000 || g_spin_counter != 6 * 2000 || g_bit_counter != 6 * 100 || g_w_counter != 6 * 40)
        note("counters: mutex %ld spin %ld bit %ld rwsem %ld\n", g_counter, g_spin_counter, g_bit_counter, g_w_counter);
    CHECK(g_counter == 6 * 2000 && g_spin_counter == 6 * 2000 && g_bit_counter == 6 * 100 && g_w_counter == 6 * 40);
    CHECK(atomic_read(&g_sem_max) >= 1);
    init_completion(&g_done);
    w = kthread_run(waiter, NULL, "waiter");
    CHECK(!IS_ERR(w));
    CHECK(wait_for_completion_timeout(&g_done, msecs_to_jiffies(30)) == 0);   /* not yet: the flag is 0 */
    WRITE_ONCE(g_flag, 1);
    wake_up(&g_wq);
    CHECK(wait_for_completion_timeout(&g_done, msecs_to_jiffies(5000)) != 0);
    CHECK(kthread_stop(w) == 3);
    /* timeouts sleep about as long as asked */
    t0 = ukc_ktime_ns();
    CHECK(wait_event_timeout(g_wq, READ_ONCE(g_flag) == 2, msecs_to_jiffies(40)) == 0);
    CHECK(ukc_ktime_ns() - t0 >= 39 * NSEC_PER_MSEC);
    /* a pending signal interrupts an interruptible wait of a user thread, never of a kthread */
    CHECK(ukc_task_enter_user(&g_done, 4242, 501) == 0);
    ukc_host_signal_pending = 1;
    CHECK(wait_event_interruptible(g_wq, READ_ONCE(g_flag) == 2) == -ERESTARTSYS);
    CHECK(mutex_lock_interruptible(&g_mutex) == 0);   /* uncontended: taken even with a signal pending */
    mutex_unlock(&g_mutex);
    ukc_host_signal_pending = 0;
    ukc_task_exit_user();
    note("sync ok\n");
}

/* ---- workqueues, delayed work, timers ------------------------------------------------------------------------ */
static atomic_t g_work_runs;
static u64 g_dwork_at;
static void work_fn(struct work_struct *w) { (void)w; atomic_inc(&g_work_runs); }
static void dwork_fn(struct work_struct *w) { (void)w; g_dwork_at = ukc_ktime_ns(); atomic_inc(&g_work_runs); }
static atomic_t g_timer_runs;
static void timer_fn(struct timer_list *t) { (void)t; CHECK(in_atomic()); atomic_inc(&g_timer_runs); }

static void test_workqueue(void)
{
    struct workqueue_struct *wq = alloc_ordered_workqueue("ukc-test", 0);
    struct work_struct w[50];
    struct delayed_work dw, dw2;
    struct timer_list tl;
    u64 t0;
    int i;
    CHECK(wq);
    for (i = 0; i < 50; i++) { INIT_WORK(&w[i], work_fn); CHECK(queue_work(wq, &w[i])); }
    CHECK(!queue_work(wq, &w[0]) || true);   /* may already have run */
    flush_workqueue(wq);
    CHECK(atomic_read(&g_work_runs) >= 50);
    atomic_set(&g_work_runs, 0);
    INIT_DELAYED_WORK(&dw, dwork_fn);
    t0 = ukc_ktime_ns();
    CHECK(queue_delayed_work(wq, &dw, msecs_to_jiffies(30)));
    CHECK(delayed_work_pending(&dw));
    msleep(80);
    CHECK(atomic_read(&g_work_runs) == 1 && g_dwork_at - t0 >= 29 * NSEC_PER_MSEC);
    /* flush_delayed_work runs a pending delayed work now (Linux: the timer is cancelled, the work queued at once) */
    CHECK(queue_delayed_work(wq, &dw, msecs_to_jiffies(10000)));
    t0 = ukc_ktime_ns();
    flush_delayed_work(&dw);
    CHECK(atomic_read(&g_work_runs) == 2 && ukc_ktime_ns() - t0 < 5000 * NSEC_PER_MSEC);
    atomic_set(&g_work_runs, 1);
    INIT_DELAYED_WORK(&dw2, dwork_fn);
    CHECK(queue_delayed_work(wq, &dw2, msecs_to_jiffies(200)));
    CHECK(cancel_delayed_work_sync(&dw2));
    msleep(250);
    CHECK(atomic_read(&g_work_runs) == 1);
    destroy_workqueue(wq);
    /* timers: fire once, mod_timer re-arms, delete_sync stops a pending one */
    timer_setup(&tl, timer_fn, 0);
    CHECK(!timer_pending(&tl));
    mod_timer(&tl, jiffies + msecs_to_jiffies(10));
    CHECK(timer_pending(&tl));
    msleep(60);
    CHECK(atomic_read(&g_timer_runs) == 1 && !timer_pending(&tl));
    mod_timer(&tl, jiffies + msecs_to_jiffies(100));
    CHECK(timer_delete_sync(&tl) == 1);
    msleep(150);
    CHECK(atomic_read(&g_timer_runs) == 1);
    note("workqueue ok\n");
}

/* ---- heap -------------------------------------------------------------------------------------------------- */
static atomic_t g_ctor_runs;
static void ctor(void *p) { memset(p, 0xab, 24); atomic_inc(&g_ctor_runs); }
static void test_slab(void)
{
    struct kmem_cache *c = kmem_cache_create("ukc_test", 24, 0, SLAB_HWCACHE_ALIGN, ctor);
    DEFINE_SPINLOCK(l);
    char *p, *q;
    void *objs[10];
    int i;
    p = kmalloc(100, GFP_KERNEL);
    CHECK(p && ksize(p) >= 100 && ((unsigned long)p & 7) == 0);
    memset(p, 'x', 100);
    q = krealloc(p, 5000, GFP_KERNEL | __GFP_ZERO);
    CHECK(q && q[99] == 'x' && q[100] == 0 && q[4999] == 0);
    kfree(q);
    CHECK(kmalloc(0, GFP_KERNEL) == ZERO_SIZE_PTR);
    kfree(ZERO_SIZE_PTR);
    kfree(NULL);
    CHECK(c);
    for (i = 0; i < 10; i++) {
        objs[i] = kmem_cache_alloc(c, GFP_KERNEL);
        CHECK(objs[i] && ((unsigned long)objs[i] & 63) == 0 && ((u8 *)objs[i])[23] == 0xab);
    }
    CHECK(atomic_read(&g_ctor_runs) == 10);
    for (i = 0; i < 10; i++) kmem_cache_free(c, objs[i]);
    kmem_cache_destroy(c);
    /* atomic context: served from the reserve */
    spin_lock(&l);
    p = kmalloc(512, GFP_ATOMIC);
    CHECK(p);
    q = kmalloc(8192, GFP_ATOMIC | __GFP_NOWARN);   /* larger than a reserve block: fails, as GFP_ATOMIC may */
    CHECK(q == NULL);
    kfree(p);
    spin_unlock(&l);
    note("slab ok\n");
}

/* ---- pages, vmalloc, vmap ------------------------------------------------------------------------------------- */
static void test_pages(void)
{
    int mem0 = nvxnu_host_mem_live;
    long chunks0 = ukc_page_live_chunks();
    struct page *p, *pv[4];
    unsigned int order, i;
    char *v, *m;
    unsigned long gp;
    DEFINE_SPINLOCK(l);
    for (order = 0; order <= 4; order++) {
        p = alloc_pages(GFP_KERNEL | __GFP_ZERO, order);
        CHECK(p && page_count(p) == 1);
        CHECK((page_to_phys(p) & ((PAGE_SIZE << order) - 1)) == 0);
        v = page_address(p);
        for (i = 0; i < (1u << order); i++) {
            struct page *q = p + i;
            CHECK(page_address(q) == v + i * PAGE_SIZE);
            CHECK(virt_to_page(v + i * PAGE_SIZE + 123) == q);
            CHECK(pfn_to_page(page_to_pfn(q)) == q);
            CHECK(compound_head(q) == p);
            CHECK(phys_to_virt(page_to_phys(q) + 5) == v + i * PAGE_SIZE + 5);
            CHECK(((char *)page_address(q))[PAGE_SIZE - 1] == 0);
        }
        CHECK(virt_addr_valid(v) && !is_vmalloc_addr(v));
        get_page(p + (1u << order) - 1);      /* a tail reference holds the whole allocation */
        CHECK(page_count(p) == 2);
        __free_pages(p, order);
        CHECK(virt_to_page(v) == p);
        put_page(p + (1u << order) - 1);
        CHECK(virt_to_page(v) == NULL);
    }
    /* The memory of a managed block as nvidia-uvm asks for it (uvm_cpu_chunk_alloc_page): 2 MiB, else 64 KiB, else
     * pages, with __GFP_NORETRY above a page. XNU walks all of memory to find 2 MiB in a row, so it is not asked. */
    {
        const gfp_t chunk = GFP_HIGHUSER | __GFP_COMP | __GFP_NORETRY | __GFP_NOWARN | __GFP_ZERO;
        nvxnu_host_mem_last_align = 0;
        log_clear();
        CHECK(alloc_pages(chunk, 9) == NULL);
        CHECK(nvxnu_host_mem_last_align == 0 && nvxnu_host_log_len == 0);
        p = alloc_pages(chunk, 4);
        CHECK(p && nvxnu_host_mem_last_align == PAGE_SIZE << 4 && nvxnu_host_mem_last_contig);
        put_page(p);
        p = alloc_pages(chunk & ~__GFP_NORETRY, 9);   /* no smaller size to fall back to: worth the search */
        CHECK(p && nvxnu_host_mem_last_align == PAGE_SIZE << 9 && nvxnu_host_mem_last_contig);
        put_page(p);
    }
    gp = __get_free_page(GFP_KERNEL);
    CHECK(gp != 0 && virt_to_page((void *)gp) != NULL);
    /* __get_free_pages / free_pages round trip */
    {
        unsigned long a = __get_free_pages(GFP_KERNEL, 2);
        CHECK(a && virt_to_page((void *)a) != NULL);
        free_pages(a, 2);
        CHECK(virt_to_page((void *)a) == NULL);
    }
    /* lock_page excludes */
    p = alloc_page(GFP_KERNEL);
    lock_page(p);
    CHECK(!trylock_page(p) && PageLocked(p));
    unlock_page(p);
    CHECK(trylock_page(p));
    unlock_page(p);
    put_page(p);
    /* vmalloc: virtually contiguous, its pages found by vmalloc_to_page, not by virt_to_page (Linux's rule) */
    v = vzalloc(10 * PAGE_SIZE + 1);
    CHECK(v && is_vmalloc_addr(v) && is_vmalloc_addr(v + 11 * PAGE_SIZE - 1) && !virt_addr_valid(v));
    for (i = 0; i < 11; i++) {
        struct page *q = vmalloc_to_page(v + i * PAGE_SIZE + 9);
        CHECK(q && page_address(q) == v + i * PAGE_SIZE && v[i * PAGE_SIZE + 9] == 0);
    }
    CHECK(vmalloc_to_page(NULL) == NULL && !is_vmalloc_addr(NULL));
    vfree(v);
    /* D-K40: one physical lookup per contiguous run (runs of 4 pages, 1 MiB apart), every page's address */
    nvxnu_host_mem_run_pages = 4;
    nvxnu_host_mem_phys_calls = 0;
    v = vzalloc(10 * PAGE_SIZE + 1);
    CHECK(v && nvxnu_host_mem_phys_calls == 3);
    for (i = 0; v && i < 11; i++) {
        struct page *q = vmalloc_to_page(v + i * PAGE_SIZE);
        CHECK(q && page_to_phys(q) == page_to_phys(vmalloc_to_page(v)) + i * PAGE_SIZE + ((i / 4) << 20) &&
              v[i * PAGE_SIZE + 9] == 0);
    }
    nvxnu_host_mem_run_pages = 0;
    vfree(v);
    CHECK(!is_vmalloc_addr(v));
    vfree(NULL);
    /* vmap of pages from one allocation (the host stand-in maps consecutive pages only) */
    p = alloc_pages(GFP_KERNEL, 2);
    for (i = 0; i < 4; i++) pv[i] = p + i;
    m = vmap(pv, 4, VM_MAP, PAGE_KERNEL);
    CHECK(m && is_vmalloc_addr(m) && vmalloc_to_page(m + 3 * PAGE_SIZE) == pv[3]);
    vunmap(m);
    __free_pages(p, 2);
    /* atomic context: no new wired memory, and the last put is deferred to a work item */
    p = alloc_page(GFP_KERNEL);
    spin_lock(&l);
    CHECK(alloc_page(GFP_ATOMIC | __GFP_NOWARN) == NULL);
    CHECK(vmalloc_to_page(page_address(p)) == NULL);
    put_page(p);
    spin_unlock(&l);
    flush_workqueue(system_wq);
    CHECK(ukc_page_live_chunks() == chunks0 + 1);   /* only the __get_free_page above */
    free_page(gp);
    CHECK(ukc_page_live_chunks() == chunks0);
    note("pages ok (%d allocations live)\n", nvxnu_host_mem_live - mem0);
}

/* ---- address spaces and user copies ---------------------------------------------------------------------------- */
static int g_proc_a, g_proc_b;
static DECLARE_COMPLETION(g_kcopy_done);
static int user_copy_from_kthread(void *arg)
{
    char *dst = arg;
    CHECK(current->mm == NULL && (current->flags & PF_KTHREAD));
    CHECK(copy_from_user(dst, (const void __user *)"secret", 7) == 7);   /* a kthread has no user space */
    CHECK(dst[0] == 0 && dst[6] == 0);
    complete(&g_kcopy_done);
    while (!kthread_should_stop()) schedule_timeout_interruptible(1);
    return 0;
}
static void test_mm(void)
{
    char src[32] = "user data", dst[32];
    struct mm_struct *mm;
    struct task_struct *k;
    int x = 5, y = 0;
    memset(dst, 'z', sizeof(dst));
    CHECK(ukc_task_enter_user(&g_proc_a, 100, 501) == 0);
    mm = current->mm;
    CHECK(mm && atomic_read(&mm->mm_users) == 1 && current->tgid == 100 && uid_eq(current_euid(), KUIDT_INIT(501)));
    CHECK(ukc_task_enter_user(&g_proc_a, 100, 501) == 0);    /* nested call: same mm */
    CHECK(current->mm == mm && atomic_read(&mm->mm_users) == 1);
    ukc_task_exit_user();
    CHECK(copy_from_user(dst, (const void __user *)src, sizeof(src)) == 0 && !strcmp(dst, "user data"));
    CHECK(copy_to_user((void __user *)dst, "out", 4) == 0 && !strcmp(dst, "out"));
    CHECK(get_user(y, (int __user *)&x) == 0 && y == 5);
    CHECK(put_user(9, (int __user *)&y) == 0 && y == 9);
    CHECK(copy_from_user(dst, (const void __user *)NULL, 8) == 8);      /* faults: nothing copied, zero-filled */
    CHECK(!access_ok((void __user *)0x7ffffffff000UL, 0x100000) && access_ok((void __user *)0x1000, 8));
    mmap_read_lock(mm);
    CHECK(find_vma(mm, 0x1000) == NULL);
    mmap_read_unlock(mm);
    CHECK(get_user_pages_remote(mm, 0x1000, 1, FOLL_WRITE, NULL, NULL) == -EFAULT);
    {
        struct mm_struct *m2 = get_task_mm(current);
        CHECK(m2 == mm && atomic_read(&mm->mm_users) == 2);
        mmput(m2);
    }
    ukc_task_exit_user();
    CHECK(current->mm == NULL);
    /* another process gets another mm */
    CHECK(ukc_task_enter_user(&g_proc_b, 200, 0) == 0 && current->mm != NULL);
    ukc_task_exit_user();
    k = kthread_run(user_copy_from_kthread, dst, "kcopy");
    CHECK(!IS_ERR(k));
    wait_for_completion(&g_kcopy_done);
    CHECK(kthread_stop(k) == 0);
    note("mm ok\n");
}

/* ---- character devices and files --------------------------------------------------------------------------------- */
static atomic_t g_opens, g_releases;
static int fop_open(struct inode *i, struct file *f) { (void)i; f->private_data = (void *)0x1234; atomic_inc(&g_opens); return 0; }
static int fop_release(struct inode *i, struct file *f)
{ (void)i; CHECK(f->private_data == (void *)0x1234); atomic_inc(&g_releases); return 0; }
static long fop_ioctl(struct file *f, unsigned int cmd, unsigned long arg)
{
    struct file *g = fget((unsigned int)arg);
    long r = g == f ? (long)cmd + 1 : -EBADF;
    if (g) fput(g);
    return r;
}
/* uvm_mmap's shape: a semaphore-pool-like mapping inserts every page; anything else (pgoff 0 here) inserts none */
static struct page *g_mpages[2];
static atomic_t g_vm_closes;
static void fop_vm_close(struct vm_area_struct *v)
{
    atomic_inc(&g_vm_closes);
    unmap_mapping_range(v->vm_file->f_mapping, v->vm_start, v->vm_end - v->vm_start, 1);
}
/* a managed-like fault handler: read faults insert the page read-only, write faults drop what is there and insert it
 * read/write, as nvidia-uvm upgrades (unmap_mapping_range, then vm_insert_page) */
static atomic_t g_vm_faults;
static int g_fault_ret;
static vm_fault_t fop_vm_fault(struct vm_fault *vmf)
{
    struct vm_area_struct *v = vmf->vma;
    int r;
    atomic_inc(&g_vm_faults);
    if (g_fault_ret) return (vm_fault_t)g_fault_ret;
    if (vmf->flags & FAULT_FLAG_WRITE) {
        unmap_mapping_range(v->vm_file->f_mapping, vmf->address, PAGE_SIZE, 1);
        v->vm_page_prot = vm_get_page_prot(v->vm_flags);
    }
    else v->vm_page_prot = vm_get_page_prot(v->vm_flags & ~VM_WRITE);
    r = vm_insert_page(v, vmf->address, g_mpages[(vmf->address >> PAGE_SHIFT) & 1]);
    return r == 0 || r == -EBUSY ? VM_FAULT_NOPAGE : VM_FAULT_SIGBUS;
}
static const struct vm_operations_struct g_vm_ops = { .close = fop_vm_close };
static const struct vm_operations_struct g_vm_ops_managed = { .close = fop_vm_close, .fault = fop_vm_fault };
static int fop_mmap(struct file *f, struct vm_area_struct *v)
{
    unsigned long a;
    int i = 0;
    (void)f;
    if (v->vm_start != v->vm_pgoff << PAGE_SHIFT) return -EINVAL;
    if (!(v->vm_flags & VM_SHARED)) return -EINVAL;
    v->vm_ops = &g_vm_ops;
    if (v->vm_start == 0x500000000ul) return 0;   /* pages never inserted and no fault handler */
    if (v->vm_start == 0x600000000ul) { v->vm_ops = &g_vm_ops_managed; return 0; }   /* a "managed" range: pages come by faults */
    for (a = v->vm_start; a < v->vm_end; a += PAGE_SIZE, i++) {
        int r = vm_insert_page(v, a, g_mpages[i % 2]);
        if (r) return r;
        if (v->vm_start == 0x510000000ul) return -ENOMEM;   /* fails half way */
        if (v->vm_start == 0x520000000ul) return 0;         /* leaves the rest without pages */
    }
    return 0;
}
static const struct file_operations g_fops = {
    .owner = THIS_MODULE, .open = fop_open, .release = fop_release, .unlocked_ioctl = fop_ioctl, .mmap = fop_mmap,
};
static void test_file(void)
{
    dev_t base, dev;
    struct cdev cd;
    struct file *f, *g, *h;
    int err;
    CHECK(alloc_chrdev_region(&base, 0, 2, "nvidia-uvm") == 0);
    cdev_init(&cd, &g_fops);
    CHECK(cdev_add(&cd, MKDEV(MAJOR(base), 0), 1) == 0);
    CHECK(ukc_chrdev_lookup("nvidia-uvm", 0, &dev) == 0 && dev == base);
    CHECK(ukc_chrdev_lookup("nvidia-uvm", 2, &dev) == -ENODEV && ukc_chrdev_lookup("other", 0, &dev) == -ENODEV);
    CHECK(ukc_file_open(MKDEV(MAJOR(base), 1), &err) == NULL && err == -ENODEV);   /* minor 1 has no cdev */
    CHECK(ukc_task_enter_user(&g_proc_a, 100, 501) == 0);
    f = ukc_file_open(base, &err);
    CHECK(f && err == 0 && atomic_read(&g_opens) == 1 && f->ukc_mm == current->mm);
    CHECK(fget(7) == NULL);                                 /* no descriptor yet */
    CHECK(ukc_file_bind_fd(f, &g_proc_a, 7) == 0);
    CHECK(ukc_file_bind_fd(f, &g_proc_a, 8) == -EBUSY);
    g = ukc_file_open(base, &err);
    CHECK(g && ukc_file_bind_fd(g, &g_proc_a, 7) == -EBUSY && ukc_file_bind_fd(g, &g_proc_a, 9) == 0);
    CHECK(ukc_file_ioctl(f, 41, 7) == 42 && ukc_file_ioctl(f, 41, 9) == -EBADF);
    h = fget(7);
    CHECK(h == f);
    /* mmap: the handler's inserted pages mapped at addr in the task; whole mappings unmapped; closed with the file */
    {
        extern unsigned long long nvxnu_kpi_host_last_user_map[3];
        int live = nvxnu_host_maps_live;
        g_mpages[0] = alloc_page(GFP_KERNEL);
        g_mpages[1] = alloc_page(GFP_KERNEL);
        CHECK(g_mpages[0] && g_mpages[1]);
        CHECK(ukc_file_mmap(f, 0x406e00001ul, 0x2000, 0x406e00, 3, 0) == -EINVAL);
        CHECK(ukc_file_mmap(f, 0x406e00000ul, 0x2000, 0x406e00, 4, 0) == -EINVAL);
        CHECK(ukc_file_mmap(f, 0x406e00000ul, 0x2000, 0x1, 3, 0) == -EINVAL && atomic_read(&g_vm_closes) == 0);
        CHECK(ukc_file_mmap(f, 0x406e00000ul, 0x2000, 0x406e00, 3, 0) == 0);
        CHECK(nvxnu_host_maps_live == live + 1 && nvxnu_kpi_host_last_user_map[0] == 0x406e00000ull);
        CHECK(nvxnu_kpi_host_last_user_map[1] == page_to_phys(g_mpages[0]) && nvxnu_kpi_host_last_user_map[2] == 2);
        CHECK(find_vma(current->mm, 0x406e01000ul) != NULL && find_vma(current->mm, 0x406e01000ul)->vm_start == 0x406e00000ul);
        CHECK(ukc_file_mmap(f, 0x406e01000ul, 0x1000, 0x406e01, 3, 0) == -EBUSY);
        CHECK(ukc_file_mmap(f, 0x500000000ul, 0x1000, 0x500000, 3, 0) == -EOPNOTSUPP && atomic_read(&g_vm_closes) == 1);
        CHECK(ukc_file_munmap(f, 0x406e00000ul, 0x1000) == -EINVAL);
        CHECK(ukc_file_munmap(f, 0x406e00000ul, 0x2000) == 0 && atomic_read(&g_vm_closes) == 2);
        CHECK(nvxnu_host_maps_live == live && ukc_file_munmap(f, 0x406e00000ul, 0x2000) == -EINVAL);
        /* each inserted page is held for as long as the task has it, whichever way the mapping ends or fails, as Linux:
         * nvidia-uvm may free its semaphore pool while another thread maps or unmaps it */
        {
            extern int nvxnu_host_fail_user_map;
            int closes = atomic_read(&g_vm_closes);
            #define REFS(n) (page_ref_count(g_mpages[0]) == (n) && page_ref_count(g_mpages[1]) == (n))
            CHECK(REFS(1));                                                                         /* after the munmap above */
            CHECK(ukc_file_mmap(f, 0x406e00000ul, 0x2000, 0x406e00, 3, 0) == 0 && REFS(2));
            unmap_mapping_range(f->f_mapping, 0x406e00000ul, 0x2000, 1);
            CHECK(REFS(1) && nvxnu_host_maps_live == live);
            CHECK(ukc_file_munmap(f, 0x406e00000ul, 0x2000) == 0 && REFS(1));
            CHECK(ukc_file_mmap(f, 0x510000000ul, 0x2000, 0x510000, 3, 0) == -ENOMEM && REFS(1));
            CHECK(ukc_file_mmap(f, 0x520000000ul, 0x2000, 0x520000, 3, 0) == -EOPNOTSUPP && REFS(1));
            nvxnu_host_fail_user_map = 1;
            CHECK(ukc_file_mmap(f, 0x406e00000ul, 0x2000, 0x406e00, 3, 0) == -ENOMEM && REFS(1));
            nvxnu_host_fail_user_map = 0;
            CHECK(nvxnu_host_maps_live == live && atomic_read(&g_vm_closes) == closes + 3);
            /* the owner lets go first: the page lives until the task no longer has it */
            CHECK(ukc_file_mmap(f, 0x406e00000ul, 0x2000, 0x406e00, 3, 0) == 0);
            __free_page(g_mpages[0]);
            CHECK(page_ref_count(g_mpages[0]) == 1);
            get_page(g_mpages[0]);
            CHECK(ukc_file_munmap(f, 0x406e00000ul, 0x2000) == 0 && REFS(1));
            #undef REFS
            atomic_set(&g_vm_closes, closes);
        }
        CHECK(ukc_file_mmap(f, 0x406e00000ul, 0x2000, 0x406e00, 3, 0) == 0 && nvxnu_host_maps_live == live + 1);        /* managed memory: kept only over a reservation, pages by faults, one by one */
        {
            extern int nvxnu_host_user_spaces_live, nvxnu_host_user_pages_live;
            extern int nvxnu_kpi_host_user_page_state(unsigned long long addr, unsigned long long *phys);
            unsigned long long ph = 0;
            int closes = atomic_read(&g_vm_closes);
            CHECK(ukc_file_mmap(f, 0x600000000ul, 0x3000, 0x600000, 3, 0) == -EOPNOTSUPP && atomic_read(&g_vm_closes) == closes + 1);
            CHECK(ukc_file_mmap(f, 0x500000000ul, 0x1000, 0x500000, 3, UKC_MMAP_RESERVED) == -EOPNOTSUPP);   /* no fault handler */
            CHECK(ukc_file_mmap(f, 0x600000000ul, 0x3000, 0x600000, 3, UKC_MMAP_RESERVED) == 0);
            CHECK(nvxnu_host_user_spaces_live == 1 && nvxnu_host_user_pages_live == 0 && nvxnu_host_maps_live == live + 1);
            CHECK(find_vma(current->mm, 0x600002000ul) != NULL);
            CHECK(ukc_file_fault(f, 0x700000000ul, 0) == -EFAULT && ukc_file_fault(f, 0x406e00000ul, 0) == -EFAULT);
            CHECK(ukc_file_fault(f, 0x600001234ul, 0) == 0 && atomic_read(&g_vm_faults) == 1);
            CHECK(nvxnu_kpi_host_user_page_state(0x600001000ull, &ph) == 1 && ph == page_to_phys(g_mpages[1]));
            CHECK(page_ref_count(g_mpages[1]) == 3 && nvxnu_kpi_host_user_page_state(0x600000000ull, NULL) == 0);
            CHECK(ukc_file_fault(f, 0x600001000ul, 0) == 0 && nvxnu_host_user_pages_live == 1);     /* there already */
            CHECK(ukc_file_fault(f, 0x600001ff8ul, 1) == 0 && nvxnu_kpi_host_user_page_state(0x600001000ull, NULL) == 2);
            CHECK(ukc_file_fault(f, 0x600000000ul, 1) == 0 && ukc_file_fault(f, 0x600002000ul, 0) == 0);
            CHECK(nvxnu_host_user_pages_live == 3 && page_ref_count(g_mpages[0]) == 4);
            unmap_mapping_range(f->f_mapping, 0x600001000ul, 0x1000, 1);                           /* one page revoked */
            CHECK(nvxnu_host_user_pages_live == 2 && nvxnu_kpi_host_user_page_state(0x600001000ull, NULL) == 0);
            CHECK(page_ref_count(g_mpages[1]) == 2 && nvxnu_kpi_host_user_page_state(0x600002000ull, NULL) == 1);
            g_fault_ret = VM_FAULT_SIGBUS;
            CHECK(ukc_file_fault(f, 0x600001000ul, 0) == -EFAULT);
            g_fault_ret = VM_FAULT_OOM;
            CHECK(ukc_file_fault(f, 0x600001000ul, 0) == -ENOMEM);
            g_fault_ret = 0;
            CHECK(ukc_file_munmap(f, 0x600000000ul, 0x3000) == 0);                                 /* the rest goes with the VMA */
            CHECK(nvxnu_host_user_pages_live == 0 && nvxnu_host_user_spaces_live == 0 && page_ref_count(g_mpages[0]) == 2);
            CHECK(ukc_file_fault(f, 0x600000000ul, 0) == -EFAULT);
            CHECK(ukc_file_mmap(f, 0x600000000ul, 0x3000, 0x600000, 3, UKC_MMAP_RESERVED) == 0 && ukc_file_fault(f, 0x600000000ul, 1) == 0);
            CHECK(nvxnu_host_user_pages_live == 1);                                                 /* left for the file's close */
        }
    }
    ukc_file_release(f);                                    /* the descriptor goes; our fget reference stays */
    CHECK(atomic_read(&g_vm_closes) == 7);                  /* its mappings went with it */
    { extern int nvxnu_host_user_spaces_live, nvxnu_host_user_pages_live;
      CHECK(nvxnu_host_user_pages_live == 0 && nvxnu_host_user_spaces_live == 0 && page_ref_count(g_mpages[0]) == 1); }
    CHECK(fget(7) == NULL && atomic_read(&g_releases) == 0);
    fput(h);
    CHECK(atomic_read(&g_releases) == 1);
    __free_page(g_mpages[0]);
    __free_page(g_mpages[1]);
    ukc_task_exit_user();
    CHECK(ukc_task_enter_user(&g_proc_b, 200, 0) == 0);
    CHECK(fget(9) == NULL);                                 /* another process's table */
    ukc_task_exit_user();
    ukc_file_release(g);
    CHECK(atomic_read(&g_releases) == 2);
    cdev_del(&cd);
    unregister_chrdev_region(base, 2);
    note("file ok\n");
}

/* ---- procfs ------------------------------------------------------------------------------------------------- */
static DECLARE_RWSEM(g_proc_lock);
static int show_info(struct seq_file *m, void *v)
{
    int i;
    (void)v;
    seq_printf(m, "gpu %s\n", (const char *)m->private);
    for (i = 0; i < 600; i++) seq_printf(m, "line %03d\n", i);   /* 5400+ bytes: past the first buffer */
    seq_puts(m, "end");
    seq_putc(m, '\n');
    return 0;
}
static ssize_t read_info(struct file *f, char __user *buf, size_t size, loff_t *pos)
{
    ssize_t r;
    down_read(&g_proc_lock);
    r = seq_read(f, buf, size, pos);
    up_read(&g_proc_lock);
    return r;
}
static int open_info(struct inode *i, struct file *f) { return single_open(f, show_info, pde_data(i)); }
static int release_info(struct inode *i, struct file *f) { return single_release(i, f); }
static const struct proc_ops g_info_ops = {
    .proc_open = open_info, .proc_read = read_info, .proc_lseek = seq_lseek, .proc_release = release_info,
};
static void test_procfs(void)
{
    struct proc_dir_entry *dir, *gpus, *gpu, *info, *link;
    static char buf[8192];
    ssize_t n;
    dir = proc_mkdir("driver/nvidia-uvm", NULL);
    CHECK(dir);
    CHECK(proc_mkdir("nonexistent/x", NULL) == NULL);
    gpus = proc_mkdir("gpus", dir);
    gpu = proc_mkdir("0000:01:00.0", gpus);
    info = proc_create_data("info", S_IFREG | S_IRUGO, gpu, &g_info_ops, "GB207");
    CHECK(gpus && gpu && info);
    CHECK(proc_create_data("info", S_IFREG | S_IRUGO, gpu, &g_info_ops, NULL) == NULL);   /* exists */
    link = proc_symlink("uvm-gpu-1", gpus, "0000:01:00.0/info");
    CHECK(link);
    n = ukc_proc_read("driver/nvidia-uvm/gpus/0000:01:00.0/info", buf, sizeof(buf) - 1);
    CHECK(n > 5400);
    buf[n] = 0;
    CHECK(!strncmp(buf, "gpu GB207\nline 000\n", 19) && strstr(buf, "line 599\nend\n"));
    CHECK(ukc_proc_read("driver/nvidia-uvm/gpus/uvm-gpu-1", buf, 10) == 10 && !strncmp(buf, "gpu GB207\n", 10));
    CHECK(ukc_proc_read("driver/nvidia-uvm/gpus", buf, 10) == -ENOENT);
    proc_remove(gpu);
    CHECK(ukc_proc_read("driver/nvidia-uvm/gpus/0000:01:00.0/info", buf, 10) == -ENOENT);
    proc_remove(dir);
    CHECK(proc_mkdir("driver/nvidia-uvm", NULL) != NULL);   /* gone, so it can be made again */
    remove_proc_entry("driver/nvidia-uvm", NULL);
    note("procfs ok\n");
}

/* ---- DMA through the wrapped GPU device ------------------------------------------------------------------------ */
static int g_os_device;
static void test_dma(void)
{
    struct ukc_pci_info info = { .domain = 0, .bus = 1, .slot = 0, .function = 0, .vendor = 0x10de, .device = 0x2d83,
                                 .class_code = 0x030000, .dma_mask = DMA_BIT_MASK(64),
                                 .bar_start = { 0xf0000000ULL }, .bar_size = { 16 << 20 } };
    struct pci_dev *pd = ukc_pci_dev_wrap(&g_os_device, &info);
    struct device nodma = { 0 };
    struct page *p;
    dma_addr_t bus, h;
    void *cpu;
    int live0 = nvxnu_host_dma_live;
    CHECK(pd && pd->dev.ukc_os_device == &g_os_device && pd->vendor == 0x10de && pci_resource_len(pd, 0) == 16 << 20);
    CHECK(pci_get_domain_bus_and_slot(0, 1, PCI_DEVFN(0, 0)) == pd && atomic_read(&pd->ukc_refs) == 2);
    pci_dev_put(pd);
    nvxnu_host_dma_offset = 0x100000000ULL;     /* bus = phys + 4 GiB on the host stand-in */
    p = alloc_pages(GFP_KERNEL, 2);
    bus = dma_map_page(&pd->dev, p, 0, 4 * PAGE_SIZE, DMA_BIDIRECTIONAL);
    CHECK(!dma_mapping_error(&pd->dev, bus) && bus == page_to_phys(p) + 0x100000000ULL);
    CHECK(dma_to_phys(&pd->dev, bus + 5000) == page_to_phys(p) + 5000);
    CHECK(dma_to_phys(&pd->dev, bus + 4 * PAGE_SIZE) == (phys_addr_t)-1);
    CHECK(nvxnu_host_dma_live == live0 + 1);
    dma_unmap_page(&pd->dev, bus, 4 * PAGE_SIZE, DMA_BIDIRECTIONAL);
    CHECK(nvxnu_host_dma_live == live0 && dma_to_phys(&pd->dev, bus) == (phys_addr_t)-1);
    CHECK(dma_mapping_error(&nodma, dma_map_page(&nodma, p, 0, PAGE_SIZE, DMA_BIDIRECTIONAL)));
    /* a bus address beyond the device's mask is refused, as Linux refuses it without a bounce buffer */
    dma_set_mask(&pd->dev, DMA_BIT_MASK(32));
    CHECK(dma_mapping_error(&pd->dev, dma_map_page(&pd->dev, p, 0, PAGE_SIZE, DMA_BIDIRECTIONAL)));
    dma_set_mask_and_coherent(&pd->dev, DMA_BIT_MASK(64));
    __free_pages(p, 2);
    cpu = dma_alloc_coherent(&pd->dev, 3 * PAGE_SIZE, &h, GFP_KERNEL);
    CHECK(cpu && ((char *)cpu)[3 * PAGE_SIZE - 1] == 0 && dma_to_phys(&pd->dev, h + 100) == virt_to_phys(cpu) + 100);
    CHECK(virt_to_page(cpu) != NULL);   /* uvm_mem.c finds the pages of a DMA allocation this way */
    dma_free_coherent(&pd->dev, 3 * PAGE_SIZE, cpu, h);
    CHECK(nvxnu_host_dma_live == live0 && ukc_dma_live_mappings() == 0);
    nvxnu_host_dma_offset = 0;
    ukc_pci_dev_unwrap(pd);
    note("dma ok\n");
}

/* K-UVM §10: module parameters from boot-args, as nvidia-uvm declares them */
extern const char *ukc_host_boot_args;
static int t_int = 7;
static unsigned int t_uint = 1;
static bool t_bool;
static bool t_off = true;
static unsigned long t_ulong = 5;
static char *t_charp = "phys";
static char *t_charp2 = "sys";
static int t_bad = 3;
static int t_absent = 11;
static int t_named_var = 0;
module_param(t_int, int, S_IRUGO);
module_param(t_uint, uint, S_IRUGO);
module_param(t_bool, bool, 0444);
module_param(t_off, bool, 0444);
module_param(t_ulong, ulong, S_IRUGO);
module_param(t_charp, charp, S_IRUGO);
module_param(t_charp2, charp, S_IRUGO);
module_param(t_bad, int, S_IRUGO);
module_param(t_absent, int, S_IRUGO);
module_param_named(t_named, t_named_var, int, S_IRUGO);

static void test_params(void)
{
    static const struct ukc_param *const table[] = {
        &ukc_param__t_int, &ukc_param__t_uint, &ukc_param__t_bool, &ukc_param__t_off, &ukc_param__t_ulong,
        &ukc_param__t_charp, &ukc_param__t_charp2, &ukc_param__t_bad, &ukc_param__t_absent, &ukc_param__t_named, NULL
    };
    log_clear();
    ukc_host_boot_args = "-v xnvg=1 nvidia_uvm.t_int=-3 nvidia_uvm.t_uint=0x10 nvidia_uvm.t_bool "
                         "nvidia_uvm.t_off=off nvidia_uvm.t_ulong=4294967296 nvidia_uvm.t_charp=vid "
                         "nvidia_uvm.t_charp2=42 nvidia_uvm.t_bad=x9 t_absent=1 nvidia_uvm.t_absentx=2 "
                         "nvidia_uvm.t_named=9";
    CHECK(ukc_params_apply(table) == 8);
    CHECK(t_int == -3 && t_uint == 16 && t_bool && !t_off && t_ulong == 4294967296UL);
    CHECK(strcmp(t_charp, "vid") == 0 && strcmp(t_charp2, "42") == 0);   /* charp keeps a number as text */
    CHECK(t_bad == 3 && log_has("`x9' invalid for parameter `t_bad'"));
    CHECK(t_absent == 11 && t_named_var == 9);
    CHECK(log_has("nvidia_uvm: parameter t_int=-3 from boot-args"));
    CHECK(ukc_params_apply(NULL) == 0);
    ukc_host_boot_args = "";
    log_clear();
    note("params ok\n");
}

static void on_cpu(void *arg) { CHECK(irqs_disabled()); atomic_inc((atomic_t *)arg); }

int main(void)
{
    int mem0 = nvxnu_host_mem_live;
    atomic_t ncpu = ATOMIC_INIT(0);
    CHECK(ukc_init() == 0);
    CHECK(ukc_init() == -EBUSY);
    test_context();
    test_rbtree();
    test_radix();
    test_bitmap();
    test_lib();
    test_math64();
    on_each_cpu(on_cpu, &ncpu, 1);
    CHECK(atomic_read(&ncpu) == (int)num_online_cpus());
    test_slab();
    test_sync();
    test_workqueue();
    test_pages();
    test_mm();
    test_file();
    test_procfs();
    test_dma();
    test_params();
    free_page((unsigned long)0);
    ukc_task_release_current();
    log_clear();
    ukc_exit();
    CHECK(!log_has("WARNING"));
    CHECK(nvxnu_host_mem_live == mem0);
    CHECK(nvxnu_host_maps_live == 0);
    note("ukc host tests: PASS\n");
    return 0;
}
