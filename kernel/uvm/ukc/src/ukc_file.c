// SPDX-License-Identifier: Apache-2.0
// ukc: character devices and files (ukc/fs.h).
//
// nvidia-uvm registers its chardev region and cdevs in uvm_init as on Linux; ukc keeps them as a table so the
// XnuNvgUVM glue can open "nvidia-uvm" minor 0 (or the tools minor) by name. A struct file is built per open and
// handed to the cdev's file_operations. The descriptor number the process gave an open (SET_FD) is recorded with the
// process identity, so fget(fd) from a thread of that process finds it, as Linux's fget does in the caller's table.
// The connection closing is the descriptor closing: ukc_file_release forgets the descriptor and drops the open's
// reference; the file is released (f_op->release) when the last reference goes.
#include "ukc_internal.h"

struct ukc_region {
    struct list_head link;
    char             name[32];
    dev_t            base;
    unsigned int     count;
};

struct ukc_file {
    struct file      file;
    struct inode     inode;
    struct list_head bound;          /* in g_bound once SET_FD gave it a descriptor */
};

static const struct address_space_operations g_empty_aops;
static DEFINE_SPINLOCK(g_dev_lock);
static LIST_HEAD(g_regions);
static LIST_HEAD(g_cdevs);
static LIST_HEAD(g_bound);
static unsigned int g_next_major = 511;   /* Linux hands dynamic majors out downwards from 511 (and 254) */
static atomic_long_t g_files_live;

/* ---- chardev regions and cdevs -------------------------------------------------------------------------------- */
int alloc_chrdev_region(dev_t *dev, unsigned int baseminor, unsigned int count, const char *name)
{
    struct ukc_region *r = kzalloc(sizeof(*r), GFP_KERNEL);
    unsigned long f;
    if (!r) return -ENOMEM;
    if (count == 0 || baseminor + count > MINORMASK + 1) { kfree(r); return -EINVAL; }
    strscpy(r->name, name ? name : "", sizeof(r->name));
    r->count = count;
    spin_lock_irqsave(&g_dev_lock, f);
    if (g_next_major < 234) { spin_unlock_irqrestore(&g_dev_lock, f); kfree(r); return -EBUSY; }
    r->base = MKDEV(g_next_major, baseminor);
    g_next_major--;
    list_add_tail(&r->link, &g_regions);
    spin_unlock_irqrestore(&g_dev_lock, f);
    *dev = r->base;
    return 0;
}

void unregister_chrdev_region(dev_t from, unsigned int count)
{
    struct ukc_region *r, *found = NULL;
    unsigned long f;
    spin_lock_irqsave(&g_dev_lock, f);
    list_for_each_entry(r, &g_regions, link)
        if (r->base == from && r->count == count) { found = r; list_del(&r->link); break; }
    spin_unlock_irqrestore(&g_dev_lock, f);
    WARN(!found, "ukc: unregister_chrdev_region(%u:%u, %u): not registered\n", MAJOR(from), MINOR(from), count);
    kfree(found);
}

int ukc_chrdev_lookup(const char *name, unsigned int minor, dev_t *dev)
{
    struct ukc_region *r;
    int ret = -ENODEV;
    unsigned long f;
    spin_lock_irqsave(&g_dev_lock, f);
    list_for_each_entry(r, &g_regions, link)
        if (!strcmp(r->name, name) && minor >= MINOR(r->base) && minor < MINOR(r->base) + r->count) {
            *dev = MKDEV(MAJOR(r->base), minor);
            ret = 0;
            break;
        }
    spin_unlock_irqrestore(&g_dev_lock, f);
    return ret;
}

void cdev_init(struct cdev *c, const struct file_operations *fops)
{
    memset(c, 0, sizeof(*c));
    c->ops = fops;
    INIT_LIST_HEAD(&c->ukc_link);
}

int cdev_add(struct cdev *c, dev_t dev, unsigned int count)
{
    struct cdev *o;
    unsigned long f;
    if (count == 0) return -EINVAL;
    spin_lock_irqsave(&g_dev_lock, f);
    list_for_each_entry(o, &g_cdevs, ukc_link)
        if (dev < o->dev + o->count && o->dev < dev + count) { spin_unlock_irqrestore(&g_dev_lock, f); return -EBUSY; }
    c->dev = dev;
    c->count = count;
    list_add_tail(&c->ukc_link, &g_cdevs);
    spin_unlock_irqrestore(&g_dev_lock, f);
    return 0;
}

void cdev_del(struct cdev *c)
{
    unsigned long f;
    spin_lock_irqsave(&g_dev_lock, f);
    if (!list_empty(&c->ukc_link)) list_del_init(&c->ukc_link);
    spin_unlock_irqrestore(&g_dev_lock, f);
}

/* ---- files ------------------------------------------------------------------------------------------------------ */
void address_space_init_once(struct address_space *mapping) { memset(mapping, 0, sizeof(*mapping)); }

loff_t noop_llseek(struct file *f, loff_t o, int w) { (void)o; (void)w; return f->f_pos; }

struct file *ukc_file_open(dev_t dev, int *err)
{
    const struct file_operations *fops = NULL;
    struct ukc_file *uf;
    struct cdev *c;
    unsigned long f;
    int ret;
    might_sleep();
    spin_lock_irqsave(&g_dev_lock, f);
    list_for_each_entry(c, &g_cdevs, ukc_link)
        if (dev >= c->dev && dev < c->dev + c->count) { fops = c->ops; break; }
    spin_unlock_irqrestore(&g_dev_lock, f);
    if (!fops) { *err = -ENODEV; return NULL; }
    uf = kzalloc(sizeof(*uf), GFP_KERNEL);
    if (!uf) { *err = -ENOMEM; return NULL; }
    uf->inode.i_rdev = dev;
    uf->inode.i_mapping = &uf->inode.i_data;
    uf->inode.i_data.host = &uf->inode;
    uf->inode.i_data.a_ops = &g_empty_aops;
    uf->file.f_inode = &uf->inode;
    uf->file.f_mapping = uf->inode.i_mapping;
    uf->file.f_op = fops;
    uf->file.f_flags = O_RDWR | O_CLOEXEC;
    uf->file.f_mode = FMODE_READ | FMODE_WRITE;
    uf->file.ukc_fd = -1;
    INIT_LIST_HEAD(&uf->bound);
    atomic_long_set(&uf->file.f_count, 1);
    uf->file.ukc_mm = get_task_mm(current);
    if (fops->open && (ret = fops->open(&uf->inode, &uf->file)) != 0) {
        if (uf->file.ukc_mm) mmput(uf->file.ukc_mm);
        kfree(uf);
        *err = ret < 0 ? ret : -EIO;
        return NULL;
    }
    atomic_long_inc(&g_files_live);
    *err = 0;
    return &uf->file;
}

int ukc_file_bind_fd(struct file *file, void *proc, int fd)
{
    struct ukc_file *uf = container_of(file, struct ukc_file, file), *o;
    unsigned long f;
    if (fd < 0 || !proc) return -EINVAL;
    spin_lock_irqsave(&g_dev_lock, f);
    if (!list_empty(&uf->bound)) { spin_unlock_irqrestore(&g_dev_lock, f); return -EBUSY; }
    list_for_each_entry(o, &g_bound, bound)
        if (o->file.ukc_proc == proc && o->file.ukc_fd == fd) { spin_unlock_irqrestore(&g_dev_lock, f); return -EBUSY; }
    file->ukc_proc = proc;
    file->ukc_fd = fd;
    list_add_tail(&uf->bound, &g_bound);
    spin_unlock_irqrestore(&g_dev_lock, f);
    return 0;
}

struct file *fget(unsigned int fd)
{
    struct task_struct *t = current;
    struct ukc_file *o;
    struct file *file = NULL;
    unsigned long f;
    if (!t->ukc_proc) return NULL;
    spin_lock_irqsave(&g_dev_lock, f);
    list_for_each_entry(o, &g_bound, bound)
        if (o->file.ukc_proc == t->ukc_proc && o->file.ukc_fd == (int)fd) { file = get_file(&o->file); break; }
    spin_unlock_irqrestore(&g_dev_lock, f);
    return file;
}

void fput(struct file *file)
{
    struct ukc_file *uf = container_of(file, struct ukc_file, file);
    if (!atomic_long_dec_and_test(&file->f_count)) return;
    might_sleep();
    WARN_ON(!list_empty(&uf->bound));
    if (file->f_op->release) file->f_op->release(&uf->inode, file);
    if (file->ukc_mm) mmput(file->ukc_mm);
    atomic_long_dec(&g_files_live);
    kfree(uf);
}

long ukc_file_ioctl(struct file *file, unsigned int cmd, unsigned long arg)
{
    if (!file->f_op->unlocked_ioctl) return -ENOTTY;
    return file->f_op->unlocked_ioctl(file, cmd, arg);
}

static void file_vmas_close(struct file *file);
void ukc_file_release(struct file *file)
{
    struct ukc_file *uf = container_of(file, struct ukc_file, file);
    unsigned long f;
    file_vmas_close(file);
    spin_lock_irqsave(&g_dev_lock, f);   /* the descriptor is gone: fget no longer finds it */
    if (!list_empty(&uf->bound)) list_del_init(&uf->bound);
    spin_unlock_irqrestore(&g_dev_lock, f);
    fput(file);
}

void ukc_file_exit(void)
{
    WARN(atomic_long_read(&g_files_live) != 0, "ukc: %ld files still open at exit\n", atomic_long_read(&g_files_live));
    WARN(!list_empty(&g_cdevs) || !list_empty(&g_regions), "ukc: chardevs still registered at exit\n");
}

/* ---- mmap of a file: nvidia-uvm's semaphore pools ---------------------------------------------------------------
 * Linux's mmap(/dev/nvidia-uvm) over a semaphore pool runs uvm_mmap, which vm_insert_page's every page of the pool
 * into the new VMA there and then. ukc keeps one record per such VMA: find_vma sees it, vm_insert_page fills its page
 * list, and the pages are then mapped into the calling task at the VMA's address (nvxnu_kpi_map_user_pages_fixed).
 * unmap_mapping_range takes that task mapping away again (the record stays until munmap or close, as a Linux VMA whose
 * PTEs were zapped). A mapping that the handler leaves without pages (a managed range, which needs CPU faults XNU
 * cannot deliver here) is closed again and refused. */
struct ukc_vma {
    struct vm_area_struct vma;
    struct list_head      link;
    unsigned long         npages, filled;
    u64                  *phys;
    void                 *xmap;
};
static DEFINE_SPINLOCK(g_vma_lock);
static LIST_HEAD(g_vmas);

static struct ukc_vma *vma_record(struct vm_area_struct *v) { return container_of(v, struct ukc_vma, vma); }

struct vm_area_struct *ukc_find_vma(struct mm_struct *mm, unsigned long start, unsigned long end)
{
    struct ukc_vma *u, *best = NULL;
    unsigned long f;
    spin_lock_irqsave(&g_vma_lock, f);
    list_for_each_entry(u, &g_vmas, link)
        if (u->vma.vm_mm == mm && u->vma.vm_end > start && u->vma.vm_start < end &&
            (!best || u->vma.vm_start < best->vma.vm_start)) best = u;
    spin_unlock_irqrestore(&g_vma_lock, f);
    return best ? &best->vma : NULL;
}

int vm_insert_page(struct vm_area_struct *vma, unsigned long addr, struct page *page)
{
    struct ukc_vma *u = vma_record(vma);
    unsigned long i;
    if (!page || addr < vma->vm_start || addr >= vma->vm_end || (addr & ~PAGE_MASK)) return -EINVAL;
    i = (addr - vma->vm_start) >> PAGE_SHIFT;
    if (u->xmap) return -EBUSY;   /* only while the handler builds the mapping */
    if (!u->phys[i]) u->filled++;
    u->phys[i] = page_to_phys(page);
    return 0;
}

static void vma_zap(struct ukc_vma *u)
{
    void *m = u->xmap;
    u->xmap = NULL;
    if (m) nvxnu_kpi_unmap(m);
}

void unmap_mapping_range(struct address_space *mapping, loff_t const holebegin, loff_t const holelen, int even_cows)
{
    struct ukc_vma *u;
    unsigned long f, b = (unsigned long)holebegin, e = holelen ? b + (unsigned long)holelen : ~0UL;
    (void)even_cows;
    for (;;) {   /* one at a time: the task mapping is released outside the spinlock */
        struct ukc_vma *hit = NULL;
        spin_lock_irqsave(&g_vma_lock, f);
        list_for_each_entry(u, &g_vmas, link)
            if (u->xmap && u->vma.vm_file && u->vma.vm_file->f_mapping == mapping &&
                (u->vma.vm_pgoff << PAGE_SHIFT) < e && b < (u->vma.vm_pgoff << PAGE_SHIFT) + (u->vma.vm_end - u->vma.vm_start)) {
                hit = u;
                break;
            }
        if (hit) { void *m = hit->xmap; hit->xmap = NULL; spin_unlock_irqrestore(&g_vma_lock, f); nvxnu_kpi_unmap(m); continue; }
        spin_unlock_irqrestore(&g_vma_lock, f);
        return;
    }
}

static void vma_free(struct ukc_vma *u)
{
    if (u->vma.vm_file) fput(u->vma.vm_file);
    kfree(u->phys);
    kfree(u);
}

/* the VMA goes: close with the mm's lock held for writing (as munmap), its task mapping released, the record freed */
static void vma_close(struct ukc_vma *u)
{
    struct mm_struct *mm = u->vma.vm_mm;
    unsigned long f;
    spin_lock_irqsave(&g_vma_lock, f);
    list_del_init(&u->link);
    spin_unlock_irqrestore(&g_vma_lock, f);
    if (mm) mmap_write_lock(mm);
    if (u->vma.vm_ops && u->vma.vm_ops->close) u->vma.vm_ops->close(&u->vma);
    if (mm) mmap_write_unlock(mm);
    vma_zap(u);
    vma_free(u);
}

int ukc_file_mmap(struct file *file, unsigned long addr, unsigned long len, unsigned long pgoff, int prot)
{
    struct mm_struct *mm = current->mm;
    struct ukc_vma *u, *o;
    vm_flags_t vf = VM_SHARED | VM_MAYSHARE | VM_MAYREAD | VM_MAYWRITE;
    unsigned long f;
    int ret;
    might_sleep();
    if (!mm || !file->f_op->mmap) return -ENODEV;
    if (!len || (addr & ~PAGE_MASK) || (len & ~PAGE_MASK) || addr + len < addr || addr + len > mm->task_size) return -EINVAL;
    if (prot & ~3) return -EINVAL;
    if (prot & 1) vf |= VM_READ;
    if (prot & 2) vf |= VM_WRITE;
    u = kzalloc(sizeof(*u), GFP_KERNEL);
    if (!u) return -ENOMEM;
    u->npages = len >> PAGE_SHIFT;
    u->phys = kcalloc(u->npages, sizeof(*u->phys), GFP_KERNEL);
    if (!u->phys) { kfree(u); return -ENOMEM; }
    INIT_LIST_HEAD(&u->link);
    INIT_LIST_HEAD(&u->vma.anon_vma_chain);
    u->vma.vm_start = addr;
    u->vma.vm_end = addr + len;
    u->vma.vm_mm = mm;
    u->vma.vm_pgoff = pgoff;
    vm_flags_init(&u->vma, vf);
    u->vma.vm_page_prot = vm_get_page_prot(vf);
    u->vma.vm_file = get_file(file);
    mmap_write_lock(mm);
    spin_lock_irqsave(&g_vma_lock, f);
    list_for_each_entry(o, &g_vmas, link)
        if (o->vma.vm_mm == mm && o->vma.vm_end > addr && o->vma.vm_start < addr + len) {
            spin_unlock_irqrestore(&g_vma_lock, f);
            mmap_write_unlock(mm);
            u->vma.vm_mm = NULL;
            vma_free(u);
            return -EBUSY;   /* MAP_FIXED over one of these mappings: munmap it first */
        }
    list_add_tail(&u->link, &g_vmas);
    spin_unlock_irqrestore(&g_vma_lock, f);
    ret = file->f_op->mmap(file, &u->vma);
    mmap_write_unlock(mm);
    if (ret == 0 && u->filled != u->npages) {
        pr_warn_once("ukc: mmap of [0x%lx, 0x%lx) left %lu of %lu pages unmapped (needs faults): refused\n",
                     addr, addr + len, u->npages - u->filled, u->npages);
        ret = -EOPNOTSUPP;
    }
    if (ret == 0) {
        void *m = NULL;
        if (!nvxnu_kpi_map_user_pages_fixed(addr, u->phys, (unsigned int)u->npages, NVXNU_CACHE_WB, &m)) ret = -ENOMEM;
        else u->xmap = m;
        if (ret) { vma_close(u); return ret; }
        return 0;
    }
    if (ret == -EOPNOTSUPP) { vma_close(u); return ret; }
    /* the handler failed: no VMA, as on Linux (its vm_ops are not called) */
    spin_lock_irqsave(&g_vma_lock, f);
    list_del_init(&u->link);
    spin_unlock_irqrestore(&g_vma_lock, f);
    vma_free(u);
    return ret;
}

int ukc_file_munmap(struct file *file, unsigned long addr, unsigned long len)
{
    struct ukc_vma *u, *hit = NULL;
    unsigned long f;
    spin_lock_irqsave(&g_vma_lock, f);
    list_for_each_entry(u, &g_vmas, link)
        if (u->vma.vm_file == file && u->vma.vm_start == addr && u->vma.vm_end == addr + len) { hit = u; break; }
    spin_unlock_irqrestore(&g_vma_lock, f);
    if (!hit) return -EINVAL;
    vma_close(hit);
    return 0;
}

/* the connection closes: its mappings go first (on Linux they hold the file; the process's exit unmaps them) */
static void file_vmas_close(struct file *file)
{
    for (;;) {
        struct ukc_vma *u, *hit = NULL;
        unsigned long f;
        spin_lock_irqsave(&g_vma_lock, f);
        list_for_each_entry(u, &g_vmas, link)
            if (u->vma.vm_file == file) { hit = u; break; }
        spin_unlock_irqrestore(&g_vma_lock, f);
        if (!hit) return;
        vma_close(hit);
    }
}
