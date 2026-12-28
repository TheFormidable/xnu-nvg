/* SPDX-License-Identifier: GPL-3.0-only */
/* ukc: pages, address spaces and mappings (linux/mm.h, mm_types.h, gfp.h, highmem.h, vmalloc.h, pagemap.h,
 * sched/mm.h, io.h, asm/page.h, asm/pgtable.h). src/ukc_page.c (pages, vmalloc, vmap), src/ukc_mm.c.
 *
 * XNU has no struct page and no direct map. ukc allocates a descriptor for every page it hands out (alloc_pages,
 * vmalloc, vmap'ed arrays); the descriptor carries the page's physical address and the kernel virtual address of the
 * wired allocation. page_address/page_to_phys/page_to_pfn read it; virt_to_page and pfn_to_page look it up in ukc's
 * index of live allocations and return NULL for memory ukc did not hand out (Linux would hand back a page of the
 * direct map; nvidia-uvm only asks for pages it allocated itself).
 *
 * mm_struct is one per XNU process that opened /dev/nvidia-uvm (ukc_task_enter_user). ukc knows no Linux VMAs of a
 * process: find_vma returns NULL and get/pin_user_pages fail with -EFAULT, which is what Linux returns for an address
 * range with no VMA. mmap of /dev/nvidia-uvm and managed memory (the tranche after U5) fill this in. */
#ifndef UKC_MM_H
#define UKC_MM_H

#define PAGE_SHIFT      12
#define PAGE_SIZE       (1UL << PAGE_SHIFT)
#define PAGE_MASK       (~(PAGE_SIZE - 1))
#define PAGE_ALIGN(a)   ALIGN(a, PAGE_SIZE)
#define PAGE_ALIGNED(a) IS_ALIGNED((unsigned long)(a), PAGE_SIZE)
#define offset_in_page(p) ((unsigned long)(p) & ~PAGE_MASK)
#define PFN_UP(x)       (((x) + PAGE_SIZE - 1) >> PAGE_SHIFT)
#define PFN_DOWN(x)     ((x) >> PAGE_SHIFT)
#define PFN_PHYS(x)     ((phys_addr_t)(x) << PAGE_SHIFT)
#define PHYS_PFN(x)     ((unsigned long)((x) >> PAGE_SHIFT))
#define PMD_SHIFT       21
#define PMD_SIZE        (1UL << PMD_SHIFT)
#define PMD_MASK        (~(PMD_SIZE - 1))
#define PUD_SHIFT       30
#define PUD_SIZE        (1UL << PUD_SHIFT)
#define HPAGE_SHIFT     PMD_SHIFT
#define HPAGE_SIZE      PMD_SIZE
#define HPAGE_PMD_ORDER (PMD_SHIFT - PAGE_SHIFT)
#define MAX_ORDER       10
#define MAX_PAGE_ORDER  10
#define TASK_SIZE       (1UL << 47)

/* gfp */
#define ___GFP_DMA             0x01u
#define ___GFP_HIGHMEM         0x02u
#define ___GFP_DMA32           0x04u
#define ___GFP_MOVABLE         0x08u
#define ___GFP_RECLAIMABLE     0x10u
#define ___GFP_HIGH            0x20u
#define ___GFP_IO              0x40u
#define ___GFP_FS              0x80u
#define ___GFP_ZERO            0x100u
#define ___GFP_DIRECT_RECLAIM  0x400u
#define ___GFP_KSWAPD_RECLAIM  0x800u
#define ___GFP_NOWARN          0x2000u
#define ___GFP_RETRY_MAYFAIL   0x4000u
#define ___GFP_NOFAIL          0x8000u
#define ___GFP_NORETRY         0x10000u
#define ___GFP_MEMALLOC        0x20000u
#define ___GFP_COMP            0x40000u
#define ___GFP_NOMEMALLOC      0x80000u
#define ___GFP_HARDWALL        0x100000u
#define ___GFP_THISNODE        0x200000u
#define ___GFP_ACCOUNT         0x400000u
#define __GFP_DMA              ((gfp_t)___GFP_DMA)
#define __GFP_HIGHMEM          ((gfp_t)___GFP_HIGHMEM)
#define __GFP_DMA32            ((gfp_t)___GFP_DMA32)
#define __GFP_MOVABLE          ((gfp_t)___GFP_MOVABLE)
#define __GFP_RECLAIMABLE      ((gfp_t)___GFP_RECLAIMABLE)
#define __GFP_HIGH             ((gfp_t)___GFP_HIGH)
#define __GFP_IO               ((gfp_t)___GFP_IO)
#define __GFP_FS               ((gfp_t)___GFP_FS)
#define __GFP_ZERO             ((gfp_t)___GFP_ZERO)
#define __GFP_DIRECT_RECLAIM   ((gfp_t)___GFP_DIRECT_RECLAIM)
#define __GFP_KSWAPD_RECLAIM   ((gfp_t)___GFP_KSWAPD_RECLAIM)
#define __GFP_RECLAIM          (__GFP_DIRECT_RECLAIM | __GFP_KSWAPD_RECLAIM)
#define __GFP_NOWARN           ((gfp_t)___GFP_NOWARN)
#define __GFP_RETRY_MAYFAIL    ((gfp_t)___GFP_RETRY_MAYFAIL)
#define __GFP_NOFAIL           ((gfp_t)___GFP_NOFAIL)
#define __GFP_NORETRY          ((gfp_t)___GFP_NORETRY)
#define __GFP_MEMALLOC         ((gfp_t)___GFP_MEMALLOC)
#define __GFP_COMP             ((gfp_t)___GFP_COMP)
#define __GFP_NOMEMALLOC       ((gfp_t)___GFP_NOMEMALLOC)
#define __GFP_HARDWALL         ((gfp_t)___GFP_HARDWALL)
#define __GFP_THISNODE         ((gfp_t)___GFP_THISNODE)
#define __GFP_ACCOUNT          ((gfp_t)___GFP_ACCOUNT)
#define GFP_ATOMIC             (__GFP_HIGH | __GFP_KSWAPD_RECLAIM)
#define GFP_KERNEL             (__GFP_RECLAIM | __GFP_IO | __GFP_FS)
#define GFP_KERNEL_ACCOUNT     (GFP_KERNEL | __GFP_ACCOUNT)
#define GFP_NOWAIT             (__GFP_KSWAPD_RECLAIM)
#define GFP_NOIO               (__GFP_RECLAIM)
#define GFP_NOFS               (__GFP_RECLAIM | __GFP_IO)
#define GFP_USER               (__GFP_RECLAIM | __GFP_IO | __GFP_FS | __GFP_HARDWALL)
#define GFP_DMA                __GFP_DMA
#define GFP_DMA32              __GFP_DMA32
#define GFP_HIGHUSER           (GFP_USER | __GFP_HIGHMEM)
#define GFP_HIGHUSER_MOVABLE   (GFP_HIGHUSER | __GFP_MOVABLE)
static inline bool gfpflags_allow_blocking(gfp_t f) { return !!(f & __GFP_DIRECT_RECLAIM); }

/* struct page */
struct address_space;
struct dev_pagemap;
struct page {
    unsigned long         flags;
    atomic_t              _refcount;
    atomic_t              _mapcount;
    unsigned long         private;
    struct address_space *mapping;
    pgoff_t               index;
    struct list_head      lru;
    union {
        void             *zone_device_data;
        struct dev_pagemap *pgmap;
    };
    /* ukc */
    void                 *ukc_virtual;   /* kernel VA of the page, or NULL */
    phys_addr_t           ukc_phys;
    struct page          *ukc_head;      /* first page of the allocation */
    unsigned int          ukc_order;     /* on the head: order of the allocation */
    unsigned int          ukc_kind;      /* on the head: how ukc got it (src/ukc_page.c) */
    void                 *ukc_mem;       /* the ukc chunk the page belongs to (src/ukc_page.c) */
};
struct folio { struct page page; };
#define page_folio(p)        ((struct folio *)((p)->ukc_head ? (p)->ukc_head : (p)))
#define folio_page(f, n)     (&(f)->page + (n))
static inline bool folio_test_swapcache(struct folio *f) { (void)f; return false; }

enum pageflags { PG_locked, PG_referenced, PG_uptodate, PG_dirty, PG_lru, PG_head, PG_reserved, PG_private,
                 PG_writeback, PG_swapcache, PG_mappedtodisk, PG_reclaim, PG_swapbacked, PG_unevictable };
static inline int PageDirty(struct page *p)     { return test_bit(PG_dirty, &p->flags); }
static inline void SetPageDirty(struct page *p) { set_bit(PG_dirty, &p->flags); }
static inline void ClearPageDirty(struct page *p) { clear_bit(PG_dirty, &p->flags); }
static inline int PageLocked(struct page *p)    { return test_bit(PG_locked, &p->flags); }
static inline int PageReserved(struct page *p)  { return test_bit(PG_reserved, &p->flags); }
static inline void SetPageReserved(struct page *p) { set_bit(PG_reserved, &p->flags); }
static inline void ClearPageReserved(struct page *p) { clear_bit(PG_reserved, &p->flags); }
static inline int PageSwapCache(struct page *p) { (void)p; return 0; }
static inline int PageHighMem(struct page *p)   { (void)p; return 0; }
static inline int PageCompound(struct page *p)  { return p->ukc_head && (p->ukc_head != p || p->ukc_order > 0); }
static inline int PageHead(struct page *p)      { return p->ukc_head == p && p->ukc_order > 0; }
static inline int PageTail(struct page *p)      { return p->ukc_head && p->ukc_head != p; }
static inline int PageAnon(struct page *p)      { (void)p; return 0; }
static inline int PageLRU(struct page *p)       { (void)p; return 0; }
static inline int is_zone_device_page(const struct page *p) { (void)p; return 0; }
static inline bool is_device_private_page(const struct page *p) { (void)p; return false; }
static inline bool is_device_coherent_page(const struct page *p) { (void)p; return false; }
static inline int get_order(unsigned long size) { return size <= PAGE_SIZE ? 0 : fls64((size - 1) >> PAGE_SHIFT); }
static inline struct page *compound_head(struct page *p) { return p->ukc_head ? p->ukc_head : p; }
static inline unsigned int compound_order(struct page *p) { return PageHead(p) ? p->ukc_order : 0; }
static inline unsigned long page_size(struct page *p) { return PAGE_SIZE << compound_order(p); }
static inline int page_to_nid(const struct page *p) { (void)p; return 0; }
#define page_private(p)        ((p)->private)
#define set_page_private(p, v) ((p)->private = (v))

struct page *alloc_pages(gfp_t gfp, unsigned int order);
static inline struct page *alloc_pages_node(int nid, gfp_t gfp, unsigned int order) { (void)nid; return alloc_pages(gfp, order); }
static inline struct page *alloc_page(gfp_t gfp) { return alloc_pages(gfp, 0); }
#define __alloc_pages(gfp, order, nid, nodemask) alloc_pages(gfp, order)
void __free_pages(struct page *p, unsigned int order);
#define __free_page(p) __free_pages((p), 0)
unsigned long __get_free_pages(gfp_t gfp, unsigned int order);
#define __get_free_page(gfp) __get_free_pages((gfp), 0)
static inline unsigned long get_zeroed_page(gfp_t gfp) { return __get_free_pages(gfp | __GFP_ZERO, 0); }
void free_pages(unsigned long addr, unsigned int order);
#define free_page(addr) free_pages((addr), 0)
static inline int page_ref_count(const struct page *p) { return atomic_read(&compound_head((struct page *)p)->_refcount); }
static inline int page_count(const struct page *p) { return page_ref_count(p); }
static inline void set_page_count(struct page *p, int v) { atomic_set(&p->_refcount, v); }
static inline void init_page_count(struct page *p) { set_page_count(p, 1); }
static inline void page_ref_inc(struct page *p) { atomic_inc(&compound_head(p)->_refcount); }
static inline int page_ref_dec_return(struct page *p) { return atomic_dec_return(&compound_head(p)->_refcount); }
static inline void get_page(struct page *p) { page_ref_inc(p); }
void put_page(struct page *p);
static inline void *page_address(const struct page *p) { return p->ukc_virtual; }
static inline unsigned long page_to_pfn(const struct page *p) { return (unsigned long)(p->ukc_phys >> PAGE_SHIFT); }
static inline phys_addr_t page_to_phys(const struct page *p) { return p->ukc_phys; }
struct page *ukc_pfn_to_page(unsigned long pfn);
struct page *ukc_virt_to_page(const void *addr);
#define pfn_to_page(pfn)   ukc_pfn_to_page(pfn)
#define virt_to_page(a)    ukc_virt_to_page((const void *)(a))
#define pfn_valid(pfn)     (ukc_pfn_to_page(pfn) != NULL)
#define virt_addr_valid(a) (ukc_virt_to_page((const void *)(a)) != NULL)
#define nth_page(p, n)     ((p) + (n))
phys_addr_t ukc_virt_to_phys(const volatile void *a);
void *ukc_phys_to_virt(phys_addr_t pa);
#define virt_to_phys(a)    ukc_virt_to_phys(a)
#define phys_to_virt(pa)   ukc_phys_to_virt(pa)
#define __pa(a)            ukc_virt_to_phys((void *)(a))
#define __va(pa)           ukc_phys_to_virt((phys_addr_t)(pa))
static inline void *kmap(struct page *p) { might_sleep(); return page_address(p); }
static inline void kunmap(struct page *p) { (void)p; }
static inline void *kmap_atomic(struct page *p) { preempt_disable(); return page_address(p); }
static inline void __kunmap_atomic(void *a) { (void)a; preempt_enable(); }
#define kunmap_atomic(a) __kunmap_atomic(a)
static inline void *kmap_local_page(struct page *p) { return page_address(p); }
static inline void kunmap_local(const void *a) { (void)a; }
static inline void clear_highpage(struct page *p) { memset(page_address(p), 0, PAGE_SIZE); }
static inline void copy_highpage(struct page *to, struct page *from) { memcpy(page_address(to), page_address(from), PAGE_SIZE); }
void lock_page(struct page *p);
void unlock_page(struct page *p);
static inline int trylock_page(struct page *p) { return !test_and_set_bit_lock(PG_locked, &compound_head(p)->flags); }
static inline bool set_page_dirty(struct page *p) { return !test_and_set_bit(PG_dirty, &p->flags); }
static inline int set_page_dirty_lock(struct page *p) { return set_page_dirty(p); }
void release_pages(struct page **pages, int nr);

/* pgprot: ukc's own encoding (XNU takes a cache mode per mapping, not PTE bits). Bits 0-1 cache mode, plus x86-named
 * bits NVIDIA's inline helpers mask (_PAGE_RW, _PAGE_CACHE_MASK). */
typedef struct { unsigned long pgprot; } pgprot_t;
#define _PAGE_PRESENT          0x0100UL
#define _PAGE_RW               0x0200UL
#define _PAGE_USER             0x0400UL
#define _PAGE_NX               0x0800UL
#define _PAGE_CACHE_MASK       0x0003UL
enum page_cache_mode { _PAGE_CACHE_MODE_WB = 0, _PAGE_CACHE_MODE_WC = 1, _PAGE_CACHE_MODE_UC = 2, _PAGE_CACHE_MODE_UC_MINUS = 2 };
static inline unsigned long cachemode2protval(enum page_cache_mode m) { return (unsigned long)m; }
#define __pgprot(x)          ((pgprot_t){ (x) })
#define pgprot_val(x)        ((x).pgprot)
#define UKC_PROT_CACHED      0x0UL
#define UKC_PROT_WC          0x1UL
#define UKC_PROT_UC          0x2UL
#define PAGE_KERNEL          __pgprot(UKC_PROT_CACHED | _PAGE_PRESENT | _PAGE_RW)
#define PAGE_KERNEL_NOENC    PAGE_KERNEL
#define PAGE_KERNEL_RO       PAGE_KERNEL
#define PAGE_SHARED          PAGE_KERNEL
#define pgprot_writecombine(p) __pgprot(UKC_PROT_WC)
#define pgprot_noncached(p)    __pgprot(UKC_PROT_UC)
#define pgprot_decrypted(p)    (p)
#define pgprot_modify(o, n)    (n)

/* vmalloc and vmap */
void *vmalloc(unsigned long size);
void *__vmalloc(unsigned long size, gfp_t gfp);
void *vzalloc(unsigned long size);
void vfree(const void *addr);
#define VM_MAP 0x4UL
void *vmap(struct page **pages, unsigned int count, unsigned long flags, pgprot_t prot);
void vunmap(const void *addr);
bool is_vmalloc_addr(const void *addr);
struct page *vmalloc_to_page(const void *addr);
static inline unsigned long vmalloc_to_pfn(const void *a) { struct page *p = vmalloc_to_page(a); return p ? page_to_pfn(p) : 0; }

/* address spaces */
struct mmu_notifier_subscriptions;
struct mm_struct {
    struct rw_semaphore mmap_lock;
    atomic_t            mm_users;
    atomic_t            mm_count;
    unsigned long       flags;
    unsigned long       task_size;
    struct mmu_notifier_subscriptions *notifier_subscriptions;
    unsigned int        mm_lock_seq;
    /* ukc */
    void               *ukc_proc;     /* the XNU proc (not referenced: the mm dies before the process) */
    unsigned int        ukc_pid;
    struct mm_struct   *ukc_next;
};
static inline void mmap_read_lock(struct mm_struct *mm)   { down_read(&mm->mmap_lock); }
static inline int  mmap_read_trylock(struct mm_struct *mm) { return down_read_trylock(&mm->mmap_lock); }
static inline void mmap_read_unlock(struct mm_struct *mm) { up_read(&mm->mmap_lock); }
static inline void mmap_write_lock(struct mm_struct *mm)  { down_write(&mm->mmap_lock); }
static inline void mmap_write_unlock(struct mm_struct *mm) { up_write(&mm->mmap_lock); }
static inline void mmap_write_downgrade(struct mm_struct *mm) { downgrade_write(&mm->mmap_lock); }
static inline void mmap_assert_locked(struct mm_struct *mm) { WARN_ON(!rwsem_is_locked(&mm->mmap_lock)); }
static inline void mmap_assert_write_locked(struct mm_struct *mm) { WARN_ON(READ_ONCE(mm->mmap_lock.count) != -1); }
static inline void mmgrab(struct mm_struct *mm) { atomic_inc(&mm->mm_count); }
void __mmdrop(struct mm_struct *mm);
static inline void mmdrop(struct mm_struct *mm) { if (atomic_dec_and_test(&mm->mm_count)) __mmdrop(mm); }
static inline void mmget(struct mm_struct *mm) { atomic_inc(&mm->mm_users); }
static inline bool mmget_not_zero(struct mm_struct *mm) { return atomic_inc_not_zero(&mm->mm_users); }
void mmput(struct mm_struct *mm);
#define mmput_async(mm) mmput(mm)
struct mm_struct *get_task_mm(struct task_struct *t);

#define VM_NONE        0x00000000UL
#define VM_READ        0x00000001UL
#define VM_WRITE       0x00000002UL
#define VM_EXEC        0x00000004UL
#define VM_SHARED      0x00000008UL
#define VM_MAYREAD     0x00000010UL
#define VM_MAYWRITE    0x00000020UL
#define VM_MAYEXEC     0x00000040UL
#define VM_MAYSHARE    0x00000080UL
#define VM_GROWSDOWN   0x00000100UL
#define VM_PFNMAP      0x00000400UL
#define VM_LOCKED      0x00002000UL
#define VM_IO          0x00004000UL
#define VM_DONTCOPY    0x00020000UL
#define VM_DONTEXPAND  0x00040000UL
#define VM_ACCOUNT     0x00100000UL
#define VM_NORESERVE   0x00200000UL
#define VM_HUGETLB     0x00400000UL
#define VM_MIXEDMAP    0x10000000UL
#define VM_HUGEPAGE    0x20000000UL
#define VM_NOHUGEPAGE  0x40000000UL
#define VM_DONTDUMP    0x04000000UL
#define VM_WIPEONFORK  0x02000000UL

struct file;
struct vm_fault;
struct vm_area_struct;
struct vm_operations_struct {
    void (*open)(struct vm_area_struct *area);
    void (*close)(struct vm_area_struct *area);
    int  (*may_split)(struct vm_area_struct *area, unsigned long addr);
    int  (*mremap)(struct vm_area_struct *area);
    vm_fault_t (*fault)(struct vm_fault *vmf);
    vm_fault_t (*page_mkwrite)(struct vm_fault *vmf);
    int  (*access)(struct vm_area_struct *vma, unsigned long addr, void *buf, int len, int write);
};
struct anon_vma;
struct vm_area_struct {
    unsigned long        vm_start;
    unsigned long        vm_end;
    struct mm_struct    *vm_mm;
    pgprot_t             vm_page_prot;
    union {
        const vm_flags_t vm_flags;
        vm_flags_t       __vm_flags;
    };
    const struct vm_operations_struct *vm_ops;
    unsigned long        vm_pgoff;
    struct file         *vm_file;
    void                *vm_private_data;
    struct anon_vma     *anon_vma;
    struct list_head     anon_vma_chain;
};
static inline void vm_flags_set(struct vm_area_struct *v, vm_flags_t f) { v->__vm_flags |= f; }
static inline void vm_flags_clear(struct vm_area_struct *v, vm_flags_t f) { v->__vm_flags &= ~f; }
static inline void vm_flags_init(struct vm_area_struct *v, vm_flags_t f) { v->__vm_flags = f; }
static inline void vm_flags_mod(struct vm_area_struct *v, vm_flags_t s, vm_flags_t c) { v->__vm_flags = (v->__vm_flags | s) & ~c; }
static inline unsigned long vma_pages(struct vm_area_struct *v) { return (v->vm_end - v->vm_start) >> PAGE_SHIFT; }
static inline void vma_start_write(struct vm_area_struct *v) { (void)v; }
static inline bool vma_is_anonymous(struct vm_area_struct *v) { return !v->vm_ops; }
#define ACCESS_PRIVATE(p, m) ((p)->m)
pgprot_t vm_get_page_prot(unsigned long vm_flags);
struct vm_area_struct *find_vma(struct mm_struct *mm, unsigned long addr);
struct vm_area_struct *find_vma_intersection(struct mm_struct *mm, unsigned long start, unsigned long end);
static inline struct vm_area_struct *vma_lookup(struct mm_struct *mm, unsigned long a)
{ struct vm_area_struct *v = find_vma(mm, a); return (v && a >= v->vm_start) ? v : NULL; }
int  vm_insert_page(struct vm_area_struct *vma, unsigned long addr, struct page *page);
int  remap_pfn_range(struct vm_area_struct *vma, unsigned long addr, unsigned long pfn, unsigned long size, pgprot_t prot);
vm_fault_t vmf_insert_pfn_prot(struct vm_area_struct *vma, unsigned long addr, unsigned long pfn, pgprot_t prot);
void unmap_mapping_range(struct address_space *mapping, loff_t const holebegin, loff_t const holelen, int even_cows);
void zap_vma_ptes(struct vm_area_struct *vma, unsigned long address, unsigned long size);

enum vm_fault_reason {
    VM_FAULT_OOM = 0x000001, VM_FAULT_SIGBUS = 0x000002, VM_FAULT_MAJOR = 0x000004, VM_FAULT_HWPOISON = 0x000010,
    VM_FAULT_SIGSEGV = 0x000040, VM_FAULT_NOPAGE = 0x000100, VM_FAULT_LOCKED = 0x000200, VM_FAULT_RETRY = 0x000400,
    VM_FAULT_FALLBACK = 0x000800, VM_FAULT_DONE_COW = 0x001000, VM_FAULT_NEEDDSYNC = 0x002000,
    VM_FAULT_COMPLETED = 0x004000,
};
#define VM_FAULT_ERROR (VM_FAULT_OOM | VM_FAULT_SIGBUS | VM_FAULT_SIGSEGV | VM_FAULT_HWPOISON)
#define FAULT_FLAG_WRITE         0x01
#define FAULT_FLAG_MKWRITE       0x02
#define FAULT_FLAG_ALLOW_RETRY   0x04
#define FAULT_FLAG_RETRY_NOWAIT  0x08
#define FAULT_FLAG_KILLABLE      0x10
#define FAULT_FLAG_TRIED         0x20
#define FAULT_FLAG_USER          0x40
#define FAULT_FLAG_REMOTE        0x80
struct vm_fault {
    struct vm_area_struct *vma;
    unsigned int           flags;
    pgoff_t                pgoff;
    unsigned long          address;
    unsigned long          real_address;
    struct page           *page;
};
static inline int vm_fault_to_errno(vm_fault_t f, int foll_flags)
{
    (void)foll_flags;
    if (f & VM_FAULT_OOM) return -ENOMEM;
    if (f & (VM_FAULT_HWPOISON)) return -EHWPOISON;
    if (f & (VM_FAULT_SIGBUS | VM_FAULT_SIGSEGV)) return -EFAULT;
    return 0;
}
struct pt_regs;
vm_fault_t handle_mm_fault(struct vm_area_struct *vma, unsigned long address, unsigned int flags, struct pt_regs *regs);

#define FOLL_WRITE     0x01
#define FOLL_GET       0x04
#define FOLL_FORCE     0x10
#define FOLL_NOWAIT    0x20
#define FOLL_NOFAULT   0x80
#define FOLL_HWPOISON  0x100
#define FOLL_ANON      0x8000
#define FOLL_LONGTERM  0x10000
#define FOLL_PIN       0x40000
long get_user_pages(unsigned long start, unsigned long nr_pages, unsigned int gup_flags, struct page **pages);
long get_user_pages_remote(struct mm_struct *mm, unsigned long start, unsigned long nr_pages, unsigned int gup_flags,
                           struct page **pages, int *locked);
long pin_user_pages(unsigned long start, unsigned long nr_pages, unsigned int gup_flags, struct page **pages);
long pin_user_pages_remote(struct mm_struct *mm, unsigned long start, unsigned long nr_pages, unsigned int gup_flags,
                           struct page **pages, int *locked);
void unpin_user_page(struct page *page);
void unpin_user_pages(struct page **pages, unsigned long npages);
void unpin_user_pages_dirty_lock(struct page **pages, unsigned long npages, bool make_dirty);

/* io */
void __iomem *ioremap(phys_addr_t pa, size_t size);
void __iomem *ioremap_cache(phys_addr_t pa, size_t size);
void __iomem *ioremap_wc(phys_addr_t pa, size_t size);
void iounmap(volatile void __iomem *addr);
#define ioremap_nocache ioremap
static inline void memset_io(volatile void __iomem *a, int v, size_t n) { memset((void *)a, v, n); }
static inline void memcpy_fromio(void *d, const volatile void __iomem *s, size_t n) { memcpy(d, (const void *)s, n); }
static inline void memcpy_toio(volatile void __iomem *d, const void *s, size_t n) { memcpy((void *)d, s, n); }
static inline u8  readb(const volatile void __iomem *a) { return *(const volatile u8 *)a; }
static inline u16 readw(const volatile void __iomem *a) { return *(const volatile u16 *)a; }
static inline u32 readl(const volatile void __iomem *a) { return *(const volatile u32 *)a; }
static inline u64 readq(const volatile void __iomem *a) { return *(const volatile u64 *)a; }
static inline void writeb(u8 v, volatile void __iomem *a)  { *(volatile u8 *)a = v; }
static inline void writew(u16 v, volatile void __iomem *a) { *(volatile u16 *)a = v; }
static inline void writel(u32 v, volatile void __iomem *a) { *(volatile u32 *)a = v; }
static inline void writeq(u64 v, volatile void __iomem *a) { *(volatile u64 *)a = v; }
#define ioread32(a)       readl(a)
#define iowrite32(v, a)   writel(v, a)
#define readl_relaxed(a)  readl(a)
#define writel_relaxed(v, a) writel(v, a)
#define mmiowb()          barrier()

#endif
