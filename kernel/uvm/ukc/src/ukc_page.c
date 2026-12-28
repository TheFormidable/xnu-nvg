// SPDX-License-Identifier: GPL-3.0-only
// ukc: pages, vmalloc and vmap (ukc/mm.h).
//
// Every allocation ukc hands out as pages is a chunk: one nvxnu_kpi_mem_alloc (wired, mapped write-back in the
// kernel) plus a struct page per 4 KiB page. alloc_pages(order) asks for one physically contiguous run aligned to its
// size, as Linux's buddy allocator returns; vmalloc asks for virtually contiguous memory with any physical layout.
// vmap maps pages someone else allocated and keeps the caller's page pointers for vmalloc_to_page.
//
// Two indexes, both red-black trees under one spinning rwlock (lookups run in any context):
//   by kernel VA   every chunk: virt_to_page (alloc_pages and DMA chunks only, as Linux's virt_addr_valid is false for
//                  vmalloc space), is_vmalloc_addr and vmalloc_to_page (vmalloc and vmap chunks)
//   by physical    physically contiguous chunks: pfn_to_page, phys_to_virt
// The reference count lives on the first page; at zero the chunk is freed, from a work item when the last reference
// goes in atomic context (XNU frees wired memory in thread context only).
#include "ukc_internal.h"

#define CHUNK_PAGES    1u   /* alloc_pages / dma_alloc_attrs: contiguous, owned */
#define CHUNK_VMALLOC  2u   /* vmalloc: owned, any physical layout */
#define CHUNK_VMAP     3u   /* vmap: someone else's pages, mapped */

struct ukc_chunk {
    struct rb_node     by_kva;
    struct rb_node     by_phys;      /* CHUNK_PAGES only */
    unsigned long      kva;
    phys_addr_t        phys;         /* CHUNK_PAGES only */
    unsigned long      npages;
    unsigned int       kind;
    unsigned int       order;        /* CHUNK_PAGES */
    void              *mem;          /* nvxnu_kpi_mem_alloc handle, or the nvxnu_kpi_map_pages handle for CHUNK_VMAP */
    struct ukc_chunk  *free_next;    /* deferred free list */
    struct page      **vmap_pages;   /* CHUNK_VMAP: the caller's pages (copied array) */
    struct page        pages[];      /* CHUNK_PAGES, CHUNK_VMALLOC */
};

static DEFINE_RWLOCK(g_index_lock);
static struct rb_root g_by_kva = RB_ROOT;
static struct rb_root g_by_phys = RB_ROOT;
static atomic_long_t g_chunks_live;

static DEFINE_SPINLOCK(g_free_lock);
static struct ukc_chunk *g_free_list;
static void deferred_free_fn(struct work_struct *w);
static DECLARE_WORK(g_free_work, deferred_free_fn);

/* ---- index --------------------------------------------------------------------------------------------------- */
static void index_insert(struct ukc_chunk *c)
{
    struct rb_node **link, *parent = NULL;
    unsigned long f;
    write_lock_irqsave(&g_index_lock, f);
    link = &g_by_kva.rb_node;
    while (*link) {
        struct ukc_chunk *o = rb_entry(*link, struct ukc_chunk, by_kva);
        parent = *link;
        link = c->kva < o->kva ? &(*link)->rb_left : &(*link)->rb_right;
    }
    rb_link_node(&c->by_kva, parent, link);
    rb_insert_color(&c->by_kva, &g_by_kva);
    if (c->kind == CHUNK_PAGES) {
        parent = NULL;
        link = &g_by_phys.rb_node;
        while (*link) {
            struct ukc_chunk *o = rb_entry(*link, struct ukc_chunk, by_phys);
            parent = *link;
            link = c->phys < o->phys ? &(*link)->rb_left : &(*link)->rb_right;
        }
        rb_link_node(&c->by_phys, parent, link);
        rb_insert_color(&c->by_phys, &g_by_phys);
    }
    write_unlock_irqrestore(&g_index_lock, f);
    atomic_long_inc(&g_chunks_live);
}

static void index_remove(struct ukc_chunk *c)
{
    unsigned long f;
    write_lock_irqsave(&g_index_lock, f);
    rb_erase(&c->by_kva, &g_by_kva);
    if (c->kind == CHUNK_PAGES) rb_erase(&c->by_phys, &g_by_phys);
    write_unlock_irqrestore(&g_index_lock, f);
    atomic_long_dec(&g_chunks_live);
}

/* the chunk whose kernel VA range holds a, with the index lock held */
static struct ukc_chunk *find_kva_locked(unsigned long a)
{
    struct rb_node *n = g_by_kva.rb_node;
    struct ukc_chunk *best = NULL;
    while (n) {
        struct ukc_chunk *c = rb_entry(n, struct ukc_chunk, by_kva);
        if (a < c->kva) n = n->rb_left;
        else { best = c; n = n->rb_right; }
    }
    if (best && a - best->kva < best->npages * PAGE_SIZE) return best;
    return NULL;
}

static struct ukc_chunk *find_phys_locked(phys_addr_t pa)
{
    struct rb_node *n = g_by_phys.rb_node;
    struct ukc_chunk *best = NULL;
    while (n) {
        struct ukc_chunk *c = rb_entry(n, struct ukc_chunk, by_phys);
        if (pa < c->phys) n = n->rb_left;
        else { best = c; n = n->rb_right; }
    }
    if (best && pa - best->phys < (phys_addr_t)best->npages * PAGE_SIZE) return best;
    return NULL;
}

/* ---- chunks -------------------------------------------------------------------------------------------------- */
static struct ukc_chunk *chunk_new(unsigned long npages, unsigned int kind, gfp_t gfp)
{
    size_t n = kind == CHUNK_VMAP ? 0 : npages;
    struct ukc_chunk *c;
    size_t size;
    if (check_mul_overflow(n, sizeof(struct page), &size) || check_add_overflow(size, sizeof(*c), &size)) return NULL;
    c = kzalloc(size, gfp & ~__GFP_ZERO);
    if (!c) return NULL;
    c->npages = npages;
    c->kind = kind;
    RB_CLEAR_NODE(&c->by_kva);
    RB_CLEAR_NODE(&c->by_phys);
    return c;
}

static void page_init(struct ukc_chunk *c, unsigned long i, phys_addr_t phys)
{
    struct page *p = &c->pages[i];
    p->ukc_virtual = (void *)(c->kva + i * PAGE_SIZE);
    p->ukc_phys = phys;
    p->ukc_head = &c->pages[0];
    p->ukc_mem = c;
    INIT_LIST_HEAD(&p->lru);
    atomic_set(&p->_refcount, i == 0 ? 1 : 0);
    atomic_set(&p->_mapcount, -1);
}

static void chunk_release_now(struct ukc_chunk *c)
{
    if (c->kind == CHUNK_VMAP) {
        nvxnu_kpi_unmap(c->mem);
        kfree(c->vmap_pages);
    } else {
        nvxnu_kpi_mem_free(c->mem);
    }
    kfree(c);
}

static void deferred_free_fn(struct work_struct *w)
{
    struct ukc_chunk *c, *next;
    unsigned long f;
    (void)w;
    spin_lock_irqsave(&g_free_lock, f);
    c = g_free_list; g_free_list = NULL;
    spin_unlock_irqrestore(&g_free_lock, f);
    for (; c; c = next) { next = c->free_next; chunk_release_now(c); }
}

/* out of the index already: free it now, or later when this context cannot */
static void chunk_release(struct ukc_chunk *c)
{
    unsigned long f;
    if (!ukc_in_atomic()) { chunk_release_now(c); return; }
    spin_lock_irqsave(&g_free_lock, f);
    c->free_next = g_free_list; g_free_list = c;
    spin_unlock_irqrestore(&g_free_lock, f);
    schedule_work(&g_free_work);
}

static unsigned long long gfp_phys_mask(gfp_t gfp)
{
    if (gfp & __GFP_DMA)   return (1ULL << 24) - 1;
    if (gfp & __GFP_DMA32) return (1ULL << 32) - 1;
    return ~0ULL;
}

/* The largest __GFP_NORETRY request passed on to XNU: 64 KiB. Linux takes such a request from its free lists or gives
 * up early, and nvidia-uvm, which asks this way for the 2 MiB of each managed block, falls back to 64 KiB. XNU keeps no
 * free lists by size: it walks every page of the machine for the run and, when there is none, collects its caches and
 * walks them all again, twice (vm_page_find_contiguous). On macOS 26.7.5 with 32 GB, 3 h after boot, that was 0.4-0.5 s
 * for each 2 MiB, always in vain, and a 64 KiB run was found at once. */
#define NORETRY_ORDER_MAX  4u

/* physically contiguous pages, naturally aligned, write-back. NULL in atomic context: XNU allocates wired memory in
 * thread context only, and a GFP_ATOMIC request there fails as an exhausted Linux kernel would answer it. */
struct page *ukc_alloc_contig(gfp_t gfp, unsigned int order, phys_addr_t phys_mask)
{
    unsigned long i, npages = 1UL << order;
    struct ukc_chunk *c;
    void *kva = NULL;
    unsigned long long phys;
    if (order > MAX_PAGE_ORDER + 9 || ukc_in_atomic()) goto fail;
    if ((gfp & __GFP_NORETRY) && order > NORETRY_ORDER_MAX) goto fail;
    c = chunk_new(npages, CHUNK_PAGES, gfp);
    if (!c) goto fail;
    c->order = order;
    c->mem = nvxnu_kpi_mem_alloc(npages * PAGE_SIZE, npages * PAGE_SIZE, 1, phys_mask & gfp_phys_mask(gfp),
                                 NVXNU_CACHE_WB, &kva);
    if (!c->mem) { kfree(c); goto fail; }
    if (nvxnu_kpi_mem_phys(c->mem, 0, &phys) != 0) { nvxnu_kpi_mem_free(c->mem); kfree(c); goto fail; }
    c->kva = (unsigned long)kva;
    c->phys = phys;
    for (i = 0; i < npages; i++) page_init(c, i, phys + i * PAGE_SIZE);
    c->pages[0].ukc_order = order;
    c->pages[0].ukc_kind = CHUNK_PAGES;
    /* __GFP_ZERO: nvxnu_kpi_mem_alloc hands out zeroed memory (D-K40) */
    index_insert(c);
    return &c->pages[0];
fail:
    if (!(gfp & __GFP_NOWARN))
        printk(KERN_WARNING "ukc: alloc_pages order %u failed (gfp 0x%x%s)\n", order, gfp,
               ukc_in_atomic() ? ", atomic context" : "");
    return NULL;
}

struct page *alloc_pages(gfp_t gfp, unsigned int order)
{
    if (order > MAX_PAGE_ORDER) {
        if (!(gfp & __GFP_NOWARN)) WARN(1, "ukc: alloc_pages order %u above MAX_PAGE_ORDER\n", order);
        return NULL;
    }
    return ukc_alloc_contig(gfp, order, ~0ULL);
}

static void chunk_put(struct page *head)
{
    struct ukc_chunk *c = head->ukc_mem;
    if (!atomic_dec_and_test(&head->_refcount)) return;
    index_remove(c);
    chunk_release(c);
}

static struct page *checked_head(struct page *p, const char *who)
{
    struct page *head = compound_head(p);
    struct ukc_chunk *c = head->ukc_mem;
    if (!c || c->kind != CHUNK_PAGES || head != &c->pages[0])
        panic("ukc: %s of page %p, not a page from alloc_pages", who, p);
    if (atomic_read(&head->_refcount) <= 0) panic("ukc: %s of page %p with no reference", who, p);
    return head;
}

void __free_pages(struct page *p, unsigned int order)
{
    struct page *head = checked_head(p, "__free_pages");
    WARN_ON(head != p);
    WARN_ON(order != head->ukc_order);
    chunk_put(head);
}

void put_page(struct page *p)
{
    struct ukc_chunk *c = p ? p->ukc_mem : NULL;
    if (c && c->kind == CHUNK_VMALLOC) {   /* a vmalloc page someone took a reference on: vfree owns the last one */
        WARN_ON(atomic_dec_return(&p->_refcount) <= 0);
        return;
    }
    chunk_put(checked_head(p, "put_page"));
}

void release_pages(struct page **pages, int nr)
{
    int i;
    for (i = 0; i < nr; i++) if (pages[i]) put_page(pages[i]);
}

bool ukc_page_is_ours(const struct page *p) { return p && p->ukc_mem; }

/* [page + offset, + len) is physically contiguous: inside one page, or inside one alloc_pages chunk (ukc_dma.c) */
bool ukc_page_range_contig(const struct page *p, size_t offset, size_t len)
{
    if (!p) return false;
    const struct ukc_chunk *c = p->ukc_mem;
    if (len == 0) return true;
    if (offset <= PAGE_SIZE && len <= PAGE_SIZE - offset) return true;
    if (!c || c->kind != CHUNK_PAGES || c->npages > (size_t)-1 / PAGE_SIZE) return false;
    size_t index = (size_t)(p - &c->pages[0]);
    if (index >= c->npages) return false;
    size_t remaining = (c->npages - index) * PAGE_SIZE;
    return offset <= remaining && len <= remaining - offset;
}

unsigned long __get_free_pages(gfp_t gfp, unsigned int order)
{
    struct page *p = alloc_pages(gfp, order);
    return p ? (unsigned long)page_address(p) : 0;
}

void free_pages(unsigned long addr, unsigned int order)
{
    struct page *p;
    if (!addr) return;
    p = ukc_virt_to_page((void *)addr);
    if (!p) panic("ukc: free_pages(%lx), not from __get_free_pages", addr);
    __free_pages(p, order);
}

struct page *ukc_virt_to_page(const void *addr)
{
    struct ukc_chunk *c;
    struct page *p = NULL;
    unsigned long f, a = (unsigned long)addr;
    read_lock_irqsave(&g_index_lock, f);
    c = find_kva_locked(a);
    if (c && c->kind == CHUNK_PAGES) p = &c->pages[(a - c->kva) >> PAGE_SHIFT];
    read_unlock_irqrestore(&g_index_lock, f);
    return p;
}

struct page *ukc_pfn_to_page(unsigned long pfn)
{
    struct ukc_chunk *c;
    struct page *p = NULL;
    phys_addr_t pa = (phys_addr_t)pfn << PAGE_SHIFT;
    unsigned long f;
    read_lock_irqsave(&g_index_lock, f);
    c = find_phys_locked(pa);
    if (c) p = &c->pages[(pa - c->phys) >> PAGE_SHIFT];
    read_unlock_irqrestore(&g_index_lock, f);
    return p;
}

phys_addr_t ukc_virt_to_phys(const volatile void *a)
{
    struct page *p = ukc_virt_to_page((const void *)a);
    if (!p) {
        WARN(1, "ukc: virt_to_phys(%p): not memory from alloc_pages\n", (const void *)a);
        return 0;
    }
    return page_to_phys(p) + offset_in_page(a);
}

void *ukc_phys_to_virt(phys_addr_t pa)
{
    struct page *p = ukc_pfn_to_page((unsigned long)(pa >> PAGE_SHIFT));
    return p ? (char *)page_address(p) + (pa & ~PAGE_MASK) : NULL;
}

/* ---- page lock -------------------------------------------------------------------------------------------- */
void lock_page(struct page *p)
{
    might_sleep();
    wait_on_bit_lock(&compound_head(p)->flags, PG_locked, TASK_UNINTERRUPTIBLE);
}

void unlock_page(struct page *p)
{
    struct page *h = compound_head(p);
    WARN_ON(!test_bit(PG_locked, &h->flags));
    clear_and_wake_up_bit(PG_locked, &h->flags);
}

/* ---- vmalloc --------------------------------------------------------------------------------------------- */
void *__vmalloc(unsigned long size, gfp_t gfp)
{
    unsigned long i, npages;
    struct ukc_chunk *c;
    void *kva = NULL;
    if (size == 0 || ukc_in_atomic()) goto fail;
    npages = PFN_UP(size);
    c = chunk_new(npages, CHUNK_VMALLOC, gfp);
    if (!c) goto fail;
    c->mem = nvxnu_kpi_mem_alloc(npages * PAGE_SIZE, PAGE_SIZE, 0, ~0ULL, NVXNU_CACHE_WB, &kva);
    if (!c->mem) { kfree(c); goto fail; }
    c->kva = (unsigned long)kva;
    /* One physical lookup per contiguous run: per page, XNU walks each run to its end every time (D-K40). */
    for (i = 0; i < npages; ) {
        unsigned long long phys, run;
        if (nvxnu_kpi_mem_phys_run(c->mem, i * PAGE_SIZE, &phys, &run) != 0 || run < PAGE_SIZE) {
            nvxnu_kpi_mem_free(c->mem); kfree(c); goto fail;
        }
        for (; run >= PAGE_SIZE && i < npages; run -= PAGE_SIZE, phys += PAGE_SIZE, i++) {
            page_init(c, i, phys);
            c->pages[i].ukc_head = &c->pages[i];   /* vmalloc pages are separate order-0 pages */
            atomic_set(&c->pages[i]._refcount, 1);
        }
    }
    c->pages[0].ukc_kind = CHUNK_VMALLOC;
    /* __GFP_ZERO: nvxnu_kpi_mem_alloc hands out zeroed memory (D-K40) */
    index_insert(c);
    return kva;
fail:
    if (!(gfp & __GFP_NOWARN))
        printk(KERN_WARNING "ukc: vmalloc of %lu bytes failed%s\n", size, ukc_in_atomic() ? " (atomic context)" : "");
    return NULL;
}

void *vmalloc(unsigned long size) { return __vmalloc(size, GFP_KERNEL); }
void *vzalloc(unsigned long size) { return __vmalloc(size, GFP_KERNEL | __GFP_ZERO); }

/* the vmalloc or vmap chunk that starts at addr, taken out of the index */
static struct ukc_chunk *take_area(const void *addr, unsigned int kind, const char *who)
{
    struct ukc_chunk *c;
    unsigned long f;
    write_lock_irqsave(&g_index_lock, f);
    c = find_kva_locked((unsigned long)addr);
    if (c && (c->kind != kind || c->kva != (unsigned long)addr)) c = NULL;
    if (c) {
        rb_erase(&c->by_kva, &g_by_kva);
        atomic_long_dec(&g_chunks_live);
    }
    write_unlock_irqrestore(&g_index_lock, f);
    if (!c) panic("ukc: %s(%p): no such area", who, addr);
    return c;
}

void vfree(const void *addr)
{
    if (!addr) return;
    chunk_release(take_area(addr, CHUNK_VMALLOC, "vfree"));
}

static int prot_cache(pgprot_t prot)
{
    switch (pgprot_val(prot) & _PAGE_CACHE_MASK) {
    case UKC_PROT_WC: return NVXNU_CACHE_WC;
    case UKC_PROT_UC: return NVXNU_CACHE_UC;
    default:          return NVXNU_CACHE_WB;
    }
}

void *vmap(struct page **pages, unsigned int count, unsigned long flags, pgprot_t prot)
{
    struct ukc_chunk *c;
    unsigned long long *phys;
    unsigned int i;
    void *kva;
    (void)flags;
    might_sleep();
    if (count == 0) return NULL;
    c = chunk_new(count, CHUNK_VMAP, GFP_KERNEL);
    if (!c) return NULL;
    c->vmap_pages = kmalloc_array(count, sizeof(*pages), GFP_KERNEL);
    phys = kmalloc_array(count, sizeof(*phys), GFP_KERNEL);
    if (!c->vmap_pages || !phys) goto fail;
    for (i = 0; i < count; i++) { c->vmap_pages[i] = pages[i]; phys[i] = page_to_phys(pages[i]); }
    kva = nvxnu_kpi_map_ram_pages(phys, count, prot_cache(prot), &c->mem);
    kfree(phys);
    phys = NULL;
    if (!kva) goto fail;
    c->kva = (unsigned long)kva;
    index_insert(c);
    return kva;
fail:
    kfree(phys);
    kfree(c->vmap_pages);
    kfree(c);
    return NULL;
}

void vunmap(const void *addr)
{
    if (!addr) return;
    might_sleep();
    chunk_release_now(take_area(addr, CHUNK_VMAP, "vunmap"));
}

bool is_vmalloc_addr(const void *addr)
{
    struct ukc_chunk *c;
    bool r;
    unsigned long f;
    read_lock_irqsave(&g_index_lock, f);
    c = find_kva_locked((unsigned long)addr);
    r = c && (c->kind == CHUNK_VMALLOC || c->kind == CHUNK_VMAP);
    read_unlock_irqrestore(&g_index_lock, f);
    return r;
}

struct page *vmalloc_to_page(const void *addr)
{
    struct ukc_chunk *c;
    struct page *p = NULL;
    unsigned long f, a = (unsigned long)addr;
    read_lock_irqsave(&g_index_lock, f);
    c = find_kva_locked(a);
    if (c && c->kind == CHUNK_VMALLOC) p = &c->pages[(a - c->kva) >> PAGE_SHIFT];
    else if (c && c->kind == CHUNK_VMAP) p = c->vmap_pages[(a - c->kva) >> PAGE_SHIFT];
    read_unlock_irqrestore(&g_index_lock, f);
    return p;
}

/* ---- lifetime ------------------------------------------------------------------------------------------------ */
int ukc_page_init(void) { return 0; }

long ukc_page_live_chunks(void) { return atomic_long_read(&g_chunks_live); }

void ukc_page_exit(void)
{
    struct rb_node *n;
    flush_work(&g_free_work);
    WARN(atomic_long_read(&g_chunks_live) != 0, "ukc: %ld page allocations still live at exit\n",
         atomic_long_read(&g_chunks_live));
    while ((n = rb_first(&g_by_kva)) != NULL) {   /* free what nvidia-uvm leaked: nothing can use it any more */
        struct ukc_chunk *c = rb_entry(n, struct ukc_chunk, by_kva);
        rb_erase(n, &g_by_kva);
        if (c->kind == CHUNK_PAGES) rb_erase(&c->by_phys, &g_by_phys);
        chunk_release_now(c);
    }
    atomic_long_set(&g_chunks_live, 0);
}
