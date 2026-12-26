// SPDX-License-Identifier: GPL-3.0-only
// ukc: kmalloc, kmem_cache (ukc/slab.h).
#include "ukc_internal.h"

#define UKC_HDR_MAGIC  0x756b636dU   /* "ukcm" */
#define KIND_HEAP      1u
#define KIND_RESERVE   2u
struct ukc_hdr {
    u64          size;       /* bytes asked for */
    u32          magic;
    u32          kind;
    void        *base;       /* what the allocator returned */
    u64          total;      /* bytes the allocator returned */
};
_Static_assert(sizeof(struct ukc_hdr) % 16 == 0, "kmalloc header keeps 16-byte alignment");

/* ---- the atomic reserve: blocks for non-blocking requests made where XNU cannot allocate ---------------------- */
#define RESERVE_BLOCK   4096u
#define RESERVE_TARGET  64u
#define RESERVE_LOW     16u
struct reserve_block { struct reserve_block *next; };
static DEFINE_SPINLOCK(g_reserve_lock);
static struct reserve_block *g_reserve;
static unsigned int g_reserve_count;

static void reserve_refill(void)
{
    while (READ_ONCE(g_reserve_count) < RESERVE_TARGET) {
        struct reserve_block *b = nvxnu_kpi_alloc(RESERVE_BLOCK);
        unsigned long f;
        if (!b) return;
        spin_lock_irqsave(&g_reserve_lock, f);
        b->next = g_reserve; g_reserve = b; g_reserve_count++;
        spin_unlock_irqrestore(&g_reserve_lock, f);
    }
}

static void *reserve_take(void)
{
    struct reserve_block *b;
    unsigned long f;
    spin_lock_irqsave(&g_reserve_lock, f);
    b = g_reserve;
    if (b) { g_reserve = b->next; g_reserve_count--; }
    spin_unlock_irqrestore(&g_reserve_lock, f);
    return b;
}

static void reserve_give(void *p)
{
    struct reserve_block *b = p;
    unsigned long f;
    spin_lock_irqsave(&g_reserve_lock, f);
    b->next = g_reserve; g_reserve = b; g_reserve_count++;
    spin_unlock_irqrestore(&g_reserve_lock, f);
}

bool ukc_gfp_may_block(gfp_t gfp) { return gfpflags_allow_blocking(gfp) && !ukc_in_atomic(); }

static void *alloc_aligned(size_t size, size_t align, gfp_t gfp)
{
    size_t total;
    void *base;
    u32 kind;
    struct ukc_hdr *h;
    unsigned long p;
    if (align < 16) align = 16;
    if (check_add_overflow(size, sizeof(struct ukc_hdr) + align - 16, &total)) return NULL;
    if (ukc_in_atomic() || !gfpflags_allow_blocking(gfp)) {
        if (!ukc_in_atomic()) {
            if (READ_ONCE(g_reserve_count) < RESERVE_LOW) reserve_refill();
            base = nvxnu_kpi_alloc(total); kind = KIND_HEAP;
        }
        else if (total <= RESERVE_BLOCK) { base = reserve_take(); kind = KIND_RESERVE; total = RESERVE_BLOCK; }
        else base = NULL, kind = 0;
    } else {
        if (READ_ONCE(g_reserve_count) < RESERVE_LOW) reserve_refill();
        base = nvxnu_kpi_alloc(total);
        kind = KIND_HEAP;
    }
    if (!base) {
        if (!(gfp & __GFP_NOWARN)) printk(KERN_WARNING "ukc: allocation of %zu bytes failed (gfp 0x%x)\n", size, gfp);
        return NULL;
    }
    p = ALIGN((unsigned long)base + sizeof(struct ukc_hdr), align);
    h = (struct ukc_hdr *)p - 1;
    h->size = size; h->magic = UKC_HDR_MAGIC; h->kind = kind; h->base = base; h->total = total;
    if (gfp & __GFP_ZERO) memset((void *)p, 0, size);
    return (void *)p;
}

static struct ukc_hdr *hdr_of(const void *p)
{
    struct ukc_hdr *h = (struct ukc_hdr *)p - 1;
    if (h->magic != UKC_HDR_MAGIC) panic("ukc: kfree/ksize of %p, not a kmalloc pointer", p);
    return h;
}

void *ukc_kmalloc(size_t size, gfp_t flags)
{
    if (size == 0) return ZERO_SIZE_PTR;
    if (size > KMALLOC_MAX_SIZE * 64) return NULL;
    return alloc_aligned(size, ARCH_KMALLOC_MINALIGN, flags);
}

void ukc_kfree(const void *p)
{
    struct ukc_hdr *h;
    if (ZERO_OR_NULL_PTR(p)) return;
    h = hdr_of(p);
    h->magic = 0;
    if (h->kind == KIND_RESERVE) reserve_give(h->base);
    else nvxnu_kpi_free(h->base, h->total);
}

size_t ukc_ksize(const void *p)
{
    if (ZERO_OR_NULL_PTR(p)) return 0;
    return (size_t)hdr_of(p)->size;
}

void *ukc_krealloc(const void *p, size_t size, gfp_t flags)
{
    void *n;
    size_t old;
    if (ZERO_OR_NULL_PTR(p)) return ukc_kmalloc(size, flags);
    if (size == 0) { ukc_kfree(p); return ZERO_SIZE_PTR; }
    old = ukc_ksize(p);
    if (size <= old) return (void *)p;
    n = ukc_kmalloc(size, flags & ~__GFP_ZERO);
    if (!n) return NULL;
    memcpy(n, p, old);
    if (flags & __GFP_ZERO) memset((char *)n + old, 0, size - old);
    ukc_kfree(p);
    return n;
}

/* ---- kmem_cache -------------------------------------------------------------------------------------------- */
struct kmem_cache {
    char          name[48];
    unsigned int  size;
    unsigned int  align;
    void        (*ctor)(void *);
    atomic_long_t live;
};

struct kmem_cache *kmem_cache_create(const char *name, unsigned int size, unsigned int align, slab_flags_t flags,
                                     void (*ctor)(void *))
{
    struct kmem_cache *c = kzalloc(sizeof(*c), GFP_KERNEL);
    if (!c) {
        if (flags & SLAB_PANIC) panic("ukc: kmem_cache_create(%s) failed", name);
        return NULL;
    }
    strscpy(c->name, name ? name : "?", sizeof(c->name));
    c->size = size;
    c->align = (flags & SLAB_HWCACHE_ALIGN) && align < 64 ? 64 : (align ? align : 8);
    c->ctor = ctor;
    atomic_long_set(&c->live, 0);
    return c;
}

struct kmem_cache *kmem_cache_create_usercopy(const char *name, unsigned int size, unsigned int align,
                                              slab_flags_t flags, unsigned int uo, unsigned int us, void (*ctor)(void *))
{
    (void)uo; (void)us;
    return kmem_cache_create(name, size, align, flags, ctor);
}

void kmem_cache_destroy(struct kmem_cache *c)
{
    if (!c) return;
    WARN(atomic_long_read(&c->live) != 0, "ukc: kmem_cache %s destroyed with %ld objects live\n", c->name,
         atomic_long_read(&c->live));
    kfree(c);
}

void *kmem_cache_alloc(struct kmem_cache *c, gfp_t flags)
{
    void *p = alloc_aligned(c->size, c->align, flags);
    if (!p) return NULL;
    atomic_long_inc(&c->live);
    if (c->ctor) c->ctor(p);
    return p;
}

void kmem_cache_free(struct kmem_cache *c, void *p)
{
    if (!p) return;
    atomic_long_dec(&c->live);
    ukc_kfree(p);
}

unsigned int kmem_cache_size(struct kmem_cache *c) { return c->size; }

int ukc_slab_init(void) { reserve_refill(); return g_reserve_count ? 0 : -ENOMEM; }
void ukc_slab_exit(void)
{
    struct reserve_block *b;
    while ((b = reserve_take()) != NULL) nvxnu_kpi_free(b, RESERVE_BLOCK);
}
