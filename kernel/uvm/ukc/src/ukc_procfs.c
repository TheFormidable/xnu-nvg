// SPDX-License-Identifier: GPL-3.0-only
// ukc: an unmounted procfs tree and seq_file (ukc/procfs.h).
//
// Entries form a tree under a root that already holds "driver", as Linux's /proc does, so nvidia-uvm's
// proc_mkdir("driver/nvidia-uvm", NULL) works unchanged. A name with slashes walks existing directories. The tree is
// changed under a mutex; a reader holds a use count on its entry instead of the mutex (nvidia-uvm's read handlers
// take its own locks, which it also holds while removing entries), and proc_remove waits for the count to drain.
#include "ukc_internal.h"

#define FMODE_UKC_KBUF ((fmode_t)0x80000000u)   /* the reader's buffer is a kernel buffer (ukc_proc_read) */

struct proc_dir_entry {
    char                   name[64];
    umode_t                mode;
    struct proc_dir_entry *parent;
    struct list_head       children;
    struct list_head       sibling;
    const struct proc_ops *ops;
    void                  *data;
    char                  *target;     /* symlink */
    atomic_t               in_use;
    bool                   removed;
};

static DEFINE_MUTEX(g_proc_lock);
static DECLARE_WAIT_QUEUE_HEAD(g_proc_wq);
static struct proc_dir_entry g_root = {
    .name = "", .mode = S_IFDIR | 0555, .children = LIST_HEAD_INIT(g_root.children),
    .sibling = LIST_HEAD_INIT(g_root.sibling),
};
static struct proc_dir_entry g_driver = {
    .name = "driver", .mode = S_IFDIR | 0555, .parent = &g_root, .children = LIST_HEAD_INIT(g_driver.children),
    .sibling = LIST_HEAD_INIT(g_driver.sibling),
};
static bool g_root_ready;

static void root_ready_locked(void)
{
    if (g_root_ready) return;
    list_add_tail(&g_driver.sibling, &g_root.children);
    g_root_ready = true;
}

static struct proc_dir_entry *child_locked(struct proc_dir_entry *dir, const char *name, size_t len)
{
    struct proc_dir_entry *e;
    list_for_each_entry(e, &dir->children, sibling)
        if (strlen(e->name) == len && !strncmp(e->name, name, len)) return e;
    return NULL;
}

/* the directory that will hold the last component of path, and that component */
static struct proc_dir_entry *walk_locked(struct proc_dir_entry *dir, const char *path, const char **last)
{
    const char *slash;
    while ((slash = strchr(path, '/')) != NULL) {
        struct proc_dir_entry *d = child_locked(dir, path, (size_t)(slash - path));
        if (!d || !S_ISDIR(d->mode)) return NULL;
        dir = d;
        path = slash + 1;
    }
    *last = path;
    return dir;
}

static struct proc_dir_entry *create(const char *name, umode_t mode, struct proc_dir_entry *parent,
                                     const struct proc_ops *ops, void *data, const char *target)
{
    struct proc_dir_entry *e, *dir;
    const char *last;
    e = kzalloc(sizeof(*e), GFP_KERNEL);
    if (!e) return NULL;
    if (target && !(e->target = kmalloc(strlen(target) + 1, GFP_KERNEL))) { kfree(e); return NULL; }
    if (target) strcpy(e->target, target);
    INIT_LIST_HEAD(&e->children);
    INIT_LIST_HEAD(&e->sibling);
    e->mode = mode;
    e->ops = ops;
    e->data = data;
    mutex_lock(&g_proc_lock);
    root_ready_locked();
    dir = walk_locked(parent ? parent : &g_root, name, &last);
    if (!dir || !*last || strlen(last) >= sizeof(e->name) || child_locked(dir, last, strlen(last)) || dir->removed) {
        mutex_unlock(&g_proc_lock);
        kfree(e->target);
        kfree(e);
        return NULL;
    }
    strcpy(e->name, last);
    e->parent = dir;
    list_add_tail(&e->sibling, &dir->children);
    mutex_unlock(&g_proc_lock);
    return e;
}

struct proc_dir_entry *proc_mkdir_mode(const char *name, umode_t mode, struct proc_dir_entry *parent)
{
    return create(name, S_IFDIR | (mode & 07777 ? mode & 07777 : 0555), parent, NULL, NULL, NULL);
}

struct proc_dir_entry *proc_mkdir(const char *name, struct proc_dir_entry *parent)
{
    return proc_mkdir_mode(name, 0555, parent);
}

struct proc_dir_entry *proc_create_data(const char *name, umode_t mode, struct proc_dir_entry *parent,
                                        const struct proc_ops *ops, void *data)
{
    if ((mode & S_IFMT) == 0) mode |= S_IFREG;
    if (!S_ISREG(mode) || !ops) return NULL;
    return create(name, mode, parent, ops, data, NULL);
}

struct proc_dir_entry *proc_symlink(const char *name, struct proc_dir_entry *parent, const char *dest)
{
    return create(name, S_IFLNK | 0777, parent, NULL, NULL, dest);
}

static void mark_removed_locked(struct proc_dir_entry *e)
{
    struct proc_dir_entry *c;
    e->removed = true;   /* create() refuses a removed directory */
    list_for_each_entry(c, &e->children, sibling) mark_removed_locked(c);
}

/* e is out of the tree: free its subtree once no reader uses an entry of it */
static void free_subtree(struct proc_dir_entry *e)
{
    while (!list_empty(&e->children)) {
        struct proc_dir_entry *c = list_first_entry(&e->children, struct proc_dir_entry, sibling);
        list_del_init(&c->sibling);
        free_subtree(c);
    }
    wait_event(g_proc_wq, atomic_read(&e->in_use) == 0);
    kfree(e->target);
    kfree(e);
}

void proc_remove(struct proc_dir_entry *e)
{
    if (!e || e == &g_root || e == &g_driver) return;
    might_sleep();
    mutex_lock(&g_proc_lock);
    mark_removed_locked(e);
    list_del_init(&e->sibling);
    mutex_unlock(&g_proc_lock);
    free_subtree(e);
}

void remove_proc_entry(const char *name, struct proc_dir_entry *parent)
{
    struct proc_dir_entry *e, *dir;
    const char *last;
    mutex_lock(&g_proc_lock);
    dir = walk_locked(parent ? parent : &g_root, name, &last);
    e = dir ? child_locked(dir, last, strlen(last)) : NULL;
    mutex_unlock(&g_proc_lock);
    if (!e) { WARN(1, "ukc: remove_proc_entry(%s): no such entry\n", name); return; }
    WARN(!list_empty(&e->children), "ukc: remove_proc_entry(%s): directory not empty\n", name);
    proc_remove(e);
}

void *pde_data(const struct inode *inode) { return inode->i_private; }

/* ---- seq_file ---------------------------------------------------------------------------------------------------- */
struct ukc_single {
    struct seq_file m;
    int (*show)(struct seq_file *, void *);
    bool filled;
};
#define SEQ_MAX (1UL << 20)

int single_open(struct file *f, int (*show)(struct seq_file *, void *), void *data)
{
    struct ukc_single *s = kzalloc(sizeof(*s), GFP_KERNEL);
    if (!s) return -ENOMEM;
    s->show = show;
    s->m.private = data;
    f->private_data = &s->m;
    return 0;
}

int single_release(struct inode *inode, struct file *f)
{
    struct ukc_single *s = container_of((struct seq_file *)f->private_data, struct ukc_single, m);
    (void)inode;
    kfree(s->m.buf);
    kfree(s);
    f->private_data = NULL;
    return 0;
}

/* run show into a buffer large enough for all of it, as Linux's seq_read grows its buffer and retries */
static int seq_fill(struct ukc_single *s)
{
    size_t size = PAGE_SIZE;
    for (;;) {
        int ret;
        kfree(s->m.buf);
        s->m.buf = kmalloc(size, GFP_KERNEL);
        if (!s->m.buf) return -ENOMEM;
        s->m.size = size;
        s->m.count = 0;
        s->m.overflow = false;
        ret = s->show(&s->m, NULL);
        if (ret < 0) return ret;
        if (!s->m.overflow) break;
        if (size >= SEQ_MAX) return -ENOMEM;
        size *= 2;
    }
    s->filled = true;
    return 0;
}

ssize_t seq_read(struct file *f, char __user *buf, size_t size, loff_t *ppos)
{
    struct ukc_single *s = container_of((struct seq_file *)f->private_data, struct ukc_single, m);
    size_t avail;
    if (!s->filled || *ppos == 0) {
        int ret = seq_fill(s);
        if (ret) return ret;
    }
    if (*ppos < 0) return -EINVAL;
    if ((size_t)*ppos >= s->m.count) return 0;
    avail = s->m.count - (size_t)*ppos;
    if (size > avail) size = avail;
    if (f->f_mode & FMODE_UKC_KBUF) memcpy((char *)buf, s->m.buf + *ppos, size);
    else if (copy_to_user(buf, s->m.buf + *ppos, size)) return -EFAULT;
    *ppos += size;
    return (ssize_t)size;
}

loff_t seq_lseek(struct file *f, loff_t offset, int whence)
{
    if (whence == 0 && offset >= 0) { f->f_pos = offset; return offset; }
    if (whence == 1 && f->f_pos + offset >= 0) { f->f_pos += offset; return f->f_pos; }
    return -EINVAL;
}

void seq_vprintf(struct seq_file *m, const char *fmt, va_list ap)
{
    int n;
    if (m->overflow) return;
    n = vsnprintf(m->buf + m->count, m->size - m->count, fmt, ap);
    if (n < 0 || (size_t)n >= m->size - m->count) { m->overflow = true; return; }
    m->count += (size_t)n;
}

void seq_printf(struct seq_file *m, const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    seq_vprintf(m, fmt, ap);
    va_end(ap);
}

void seq_puts(struct seq_file *m, const char *s) { seq_printf(m, "%s", s); }

void seq_putc(struct seq_file *m, char c)
{
    if (m->overflow) return;
    if (m->count + 1 > m->size) { m->overflow = true; return; }
    m->buf[m->count++] = c;
}

/* ---- reading an entry ------------------------------------------------------------------------------------------- */
ssize_t ukc_proc_read(const char *path, char *buf, size_t size)
{
    struct proc_dir_entry *e = NULL, *dir;
    struct inode inode;
    struct file file;
    const char *last;
    ssize_t ret = 0;
    loff_t pos = 0;
    might_sleep();
    mutex_lock(&g_proc_lock);
    root_ready_locked();
    dir = walk_locked(&g_root, path, &last);
    if (dir) e = child_locked(dir, last, strlen(last));
    if (e && S_ISLNK(e->mode)) {   /* one level of symlink, relative to its directory */
        struct proc_dir_entry *t = walk_locked(e->parent, e->target, &last);
        e = t ? child_locked(t, last, strlen(last)) : NULL;
    }
    if (e && (e->removed || !S_ISREG(e->mode) || !e->ops || !e->ops->proc_read)) e = NULL;
    if (e) atomic_inc(&e->in_use);
    mutex_unlock(&g_proc_lock);
    if (!e) return -ENOENT;
    memset(&inode, 0, sizeof(inode));
    memset(&file, 0, sizeof(file));
    inode.i_private = e->data;
    file.f_inode = &inode;
    file.f_mode = FMODE_READ | FMODE_UKC_KBUF;
    file.ukc_fd = -1;
    atomic_long_set(&file.f_count, 1);
    if (e->ops->proc_open) ret = e->ops->proc_open(&inode, &file);
    if (ret == 0) {
        size_t done = 0;
        while (done < size) {
            ssize_t n = e->ops->proc_read(&file, (char __user *)(buf + done), size - done, &pos);
            if (n <= 0) { if (n < 0) ret = n; break; }
            done += (size_t)n;
        }
        if (ret == 0) ret = (ssize_t)done;
        if (e->ops->proc_release) e->ops->proc_release(&inode, &file);
    }
    if (atomic_dec_and_test(&e->in_use)) wake_up_all(&g_proc_wq);
    return ret;
}

void ukc_procfs_exit(void)
{
    mutex_lock(&g_proc_lock);
    WARN(g_root_ready && (!list_is_singular(&g_root.children) || !list_empty(&g_driver.children)),
         "ukc: procfs entries left at exit\n");
    mutex_unlock(&g_proc_lock);
}
