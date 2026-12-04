// SPDX-License-Identifier: Apache-2.0
// ukc: address spaces, user memory access and I/O mappings (ukc/mm.h, ukc/uaccess.h).
//
// One mm_struct per XNU process that calls into nvidia-uvm, found by the process identity the XnuNvgUVM glue passes
// to ukc_task_enter_user. mm_users counts the threads inside a call plus the open files of that process; at zero the
// mm leaves the registry and mm_count's own reference goes, as on Linux at exit_mmap.
//
// ukc does not know a process's VMAs: the XnuNvgUVM user client does not map /dev/nvidia-uvm yet (mmap and managed
// memory are the tranche after U5). So find_vma finds nothing, get/pin_user_pages fail with -EFAULT and handle_mm_fault
// raises SIGBUS, exactly as Linux answers for an address range with no VMA; and unmap_mapping_range has no mapping to
// remove. vm_insert_page and friends are only reachable from an mmap or fault handler, which cannot run.
#include "ukc_internal.h"

static DEFINE_SPINLOCK(g_mm_lock);
static struct mm_struct *g_mms;
static atomic_long_t g_mms_live;

static void mm_unlink(struct mm_struct *mm)
{
    struct mm_struct **pp;
    unsigned long f;
    spin_lock_irqsave(&g_mm_lock, f);
    for (pp = &g_mms; *pp; pp = &(*pp)->ukc_next)
        if (*pp == mm) { *pp = mm->ukc_next; break; }
    spin_unlock_irqrestore(&g_mm_lock, f);
}

struct mm_struct *ukc_mm_get_for_proc(void *proc, unsigned int pid)
{
    struct mm_struct *mm, *n;
    unsigned long f;
    n = kzalloc(sizeof(*n), GFP_KERNEL);
    spin_lock_irqsave(&g_mm_lock, f);
    for (mm = g_mms; mm; mm = mm->ukc_next)
        if (mm->ukc_proc == proc && mm->ukc_pid == pid && mmget_not_zero(mm)) break;
    if (!mm && n) {
        init_rwsem(&n->mmap_lock);
        atomic_set(&n->mm_users, 1);
        atomic_set(&n->mm_count, 1);
        n->task_size = (unsigned long)nvxnu_kpi_max_user_va();
        n->ukc_proc = proc;
        n->ukc_pid = pid;
        n->ukc_next = g_mms;
        g_mms = n;
        mm = n; n = NULL;
        atomic_long_inc(&g_mms_live);
    }
    spin_unlock_irqrestore(&g_mm_lock, f);
    kfree(n);
    return mm;
}

void mmput(struct mm_struct *mm)
{
    might_sleep();
    if (!atomic_dec_and_test(&mm->mm_users)) return;
    mm_unlink(mm);
    mmdrop(mm);
}

void __mmdrop(struct mm_struct *mm)
{
    WARN_ON(atomic_read(&mm->mm_users) != 0);
    atomic_long_dec(&g_mms_live);
    kfree(mm);
}

struct mm_struct *get_task_mm(struct task_struct *t)
{
    struct mm_struct *mm = READ_ONCE(t->mm);
    if (mm && !(t->flags & PF_KTHREAD) && mmget_not_zero(mm)) return mm;
    return NULL;
}

void ukc_mm_exit(void)
{
    WARN(atomic_long_read(&g_mms_live) != 0, "ukc: %ld mm_structs still live at exit\n", atomic_long_read(&g_mms_live));
}

/* ---- VMAs and faults: none known (see the top of the file) ----------------------------------------------------- */
struct vm_area_struct *find_vma(struct mm_struct *mm, unsigned long addr)
{
    (void)addr;
    mmap_assert_locked(mm);
    return NULL;
}

struct vm_area_struct *find_vma_intersection(struct mm_struct *mm, unsigned long start, unsigned long end)
{
    (void)start; (void)end;
    mmap_assert_locked(mm);
    return NULL;
}

long get_user_pages_remote(struct mm_struct *mm, unsigned long start, unsigned long nr_pages, unsigned int gup_flags,
                           struct page **pages, int *locked)
{
    (void)mm; (void)start; (void)gup_flags; (void)pages; (void)locked;
    return nr_pages ? -EFAULT : 0;
}

long get_user_pages(unsigned long start, unsigned long nr_pages, unsigned int gup_flags, struct page **pages)
{
    return get_user_pages_remote(current->mm, start, nr_pages, gup_flags, pages, NULL);
}

long pin_user_pages_remote(struct mm_struct *mm, unsigned long start, unsigned long nr_pages, unsigned int gup_flags,
                           struct page **pages, int *locked)
{
    return get_user_pages_remote(mm, start, nr_pages, gup_flags | FOLL_PIN, pages, locked);
}

long pin_user_pages(unsigned long start, unsigned long nr_pages, unsigned int gup_flags, struct page **pages)
{
    return pin_user_pages_remote(current->mm, start, nr_pages, gup_flags, pages, NULL);
}

void unpin_user_page(struct page *page) { put_page(page); }

void unpin_user_pages(struct page **pages, unsigned long npages)
{
    unsigned long i;
    for (i = 0; i < npages; i++) unpin_user_page(pages[i]);
}

void unpin_user_pages_dirty_lock(struct page **pages, unsigned long npages, bool make_dirty)
{
    unsigned long i;
    for (i = 0; i < npages; i++) {
        if (make_dirty) set_page_dirty_lock(pages[i]);
        unpin_user_page(pages[i]);
    }
}

vm_fault_t handle_mm_fault(struct vm_area_struct *vma, unsigned long address, unsigned int flags, struct pt_regs *regs)
{
    (void)vma; (void)address; (void)flags; (void)regs;
    return VM_FAULT_SIGBUS;
}

pgprot_t vm_get_page_prot(unsigned long vm_flags)
{
    unsigned long v = UKC_PROT_CACHED | _PAGE_PRESENT | _PAGE_USER;
    if (vm_flags & VM_WRITE) v |= _PAGE_RW;
    if (!(vm_flags & VM_EXEC)) v |= _PAGE_NX;
    return __pgprot(v);
}

static int no_user_mappings(const char *who)
{
    WARN_ONCE(1, "ukc: %s: no user mapping of /dev/nvidia-uvm exists on XNU yet\n", who);
    return -EFAULT;
}

int vm_insert_page(struct vm_area_struct *vma, unsigned long addr, struct page *page)
{
    (void)vma; (void)addr; (void)page;
    return no_user_mappings("vm_insert_page");
}

int remap_pfn_range(struct vm_area_struct *vma, unsigned long addr, unsigned long pfn, unsigned long size,
                    pgprot_t prot)
{
    (void)vma; (void)addr; (void)pfn; (void)size; (void)prot;
    return no_user_mappings("remap_pfn_range");
}

vm_fault_t vmf_insert_pfn_prot(struct vm_area_struct *vma, unsigned long addr, unsigned long pfn, pgprot_t prot)
{
    (void)vma; (void)addr; (void)pfn; (void)prot;
    no_user_mappings("vmf_insert_pfn_prot");
    return VM_FAULT_SIGBUS;
}

/* no user mapping of any ukc file exists (no mmap), so nothing is mapped in the range */
void unmap_mapping_range(struct address_space *mapping, loff_t const holebegin, loff_t const holelen, int even_cows)
{
    (void)mapping; (void)holebegin; (void)holelen; (void)even_cows;
}

void zap_vma_ptes(struct vm_area_struct *vma, unsigned long address, unsigned long size)
{
    (void)vma; (void)address; (void)size;
}

/* ---- user copies: only from a thread bound to a user process (ukc_task_enter_user); a kthread has no user space --- */
bool ukc_access_ok(const void __user *addr, unsigned long size)
{
    unsigned long a = (unsigned long)addr, end;
    if (check_add_overflow(a, size, &end)) return false;
    return end <= (unsigned long)nvxnu_kpi_max_user_va();
}

static bool user_context(void)
{
    struct task_struct *t = current;
    return t->mm && !(t->flags & PF_KTHREAD) && !ukc_in_atomic();
}

unsigned long _copy_from_user(void *to, const void __user *from, unsigned long n)
{
    unsigned long left = n;
    if (user_context() && ukc_access_ok(from, n)) {
        while (left) {   /* page by page, so a fault reports how much was not copied */
            unsigned long c = PAGE_SIZE - ((unsigned long)from & ~PAGE_MASK);
            if (c > left) c = left;
            if (nvxnu_kpi_copyin(from, to, c) != 0) break;
            from = (const char __user *)from + c; to = (char *)to + c; left -= c;
        }
    }
    if (left) memset(to, 0, left);   /* as Linux: the part not copied reads as zero */
    return left;
}

unsigned long _copy_to_user(void __user *to, const void *from, unsigned long n)
{
    unsigned long left = n;
    if (!user_context() || !ukc_access_ok(to, n)) return n;
    while (left) {
        unsigned long c = PAGE_SIZE - ((unsigned long)to & ~PAGE_MASK);
        if (c > left) c = left;
        if (nvxnu_kpi_copyout(from, to, c) != 0) break;
        to = (char __user *)to + c; from = (const char *)from + c; left -= c;
    }
    return left;
}

/* ---- device memory mappings ---------------------------------------------------------------------------------- */
struct ukc_iomap { struct ukc_iomap *next; void *addr; void *map; };
static DEFINE_SPINLOCK(g_iomap_lock);
static struct ukc_iomap *g_iomaps;

static void __iomem *iomap(phys_addr_t pa, size_t size, int cache)
{
    struct ukc_iomap *m;
    unsigned long f, off = pa & ~PAGE_MASK;
    might_sleep();
    if (size == 0) return NULL;
    m = kmalloc(sizeof(*m), GFP_KERNEL);
    if (!m) return NULL;
    m->addr = nvxnu_kpi_map_range(pa - off, PAGE_ALIGN(size + off), cache, &m->map);
    if (!m->addr) { kfree(m); return NULL; }
    m->addr = (char *)m->addr + off;
    spin_lock_irqsave(&g_iomap_lock, f);
    m->next = g_iomaps; g_iomaps = m;
    spin_unlock_irqrestore(&g_iomap_lock, f);
    return (void __iomem *)m->addr;
}

void __iomem *ioremap(phys_addr_t pa, size_t size)       { return iomap(pa, size, NVXNU_CACHE_UC); }
void __iomem *ioremap_cache(phys_addr_t pa, size_t size) { return iomap(pa, size, NVXNU_CACHE_WB); }
void __iomem *ioremap_wc(phys_addr_t pa, size_t size)    { return iomap(pa, size, NVXNU_CACHE_WC); }

void iounmap(volatile void __iomem *addr)
{
    struct ukc_iomap **pp, *m = NULL;
    unsigned long f;
    if (!addr) return;
    spin_lock_irqsave(&g_iomap_lock, f);
    for (pp = &g_iomaps; *pp; pp = &(*pp)->next)
        if ((*pp)->addr == (void *)addr) { m = *pp; *pp = m->next; break; }
    spin_unlock_irqrestore(&g_iomap_lock, f);
    if (!m) { WARN(1, "ukc: iounmap(%p): not from ioremap\n", (void *)addr); return; }
    nvxnu_kpi_unmap(m->map);
    kfree(m);
}
