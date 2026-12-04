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

void ukc_file_release(struct file *file)
{
    struct ukc_file *uf = container_of(file, struct ukc_file, file);
    unsigned long f;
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
