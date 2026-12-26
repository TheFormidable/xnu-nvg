/* SPDX-License-Identifier: GPL-3.0-only */
/* ukc: files and character devices (linux/fs.h, file.h, cdev.h, poll.h). src/ukc_file.c.
 * /dev/nvidia-uvm on XNU is the XnuNvgUVM user client (U3): every connection is one struct file that ukc builds and
 * hands to nvidia-uvm's file_operations (open, unlocked_ioctl, release). The chardev registration nvidia-uvm does in
 * uvm_init is kept as bookkeeping (cdev_add records the file_operations ukc uses for those files). fget(fd) looks the
 * descriptor up in the calling process's table that SET_FD fills (nvxnu_uvm_bind_fd), as Linux's fget does in the
 * caller's files_struct. */
#ifndef UKC_FS_H
#define UKC_FS_H

#define MINORBITS   20
#define MINORMASK   ((1U << MINORBITS) - 1)
#define MAJOR(dev)  ((unsigned int)((dev) >> MINORBITS))
#define MINOR(dev)  ((unsigned int)((dev) & MINORMASK))
#define MKDEV(ma, mi) (((ma) << MINORBITS) | (mi))

#define O_RDONLY    00000000
#define O_WRONLY    00000001
#define O_RDWR      00000002
#define O_CLOEXEC   02000000
#define FMODE_READ  ((fmode_t)0x1)
#define FMODE_WRITE ((fmode_t)0x2)

struct inode;
struct file;
struct address_space_operations { int (*dummy)(void); };
struct address_space {
    struct inode *host;
    const struct address_space_operations *a_ops;
    void *private_data;
    unsigned long nrpages;
};
void address_space_init_once(struct address_space *mapping);
#define POLLIN      0x0001
#define POLLPRI     0x0002
#define POLLOUT     0x0004
#define POLLERR     0x0008
#define POLLHUP     0x0010
#define POLLNVAL    0x0020
#define POLLRDNORM  0x0040
#define POLLWRNORM  0x0100
struct poll_table_struct;
typedef struct poll_table_struct poll_table;
struct file_operations {
    struct module *owner;
    loff_t (*llseek)(struct file *, loff_t, int);
    ssize_t (*read)(struct file *, char __user *, size_t, loff_t *);
    ssize_t (*write)(struct file *, const char __user *, size_t, loff_t *);
    __poll_t (*poll)(struct file *, struct poll_table_struct *);
    long (*unlocked_ioctl)(struct file *, unsigned int, unsigned long);
    long (*compat_ioctl)(struct file *, unsigned int, unsigned long);
    int (*mmap)(struct file *, struct vm_area_struct *);
    int (*open)(struct inode *, struct file *);
    int (*flush)(struct file *, void *id);
    int (*release)(struct inode *, struct file *);
};
struct inode {
    dev_t                  i_rdev;
    loff_t                 i_size;
    struct address_space  *i_mapping;
    struct address_space   i_data;
    void                  *i_private;
};
struct file {
    atomic_long_t          f_count;
    unsigned int           f_flags;
    fmode_t                f_mode;
    loff_t                 f_pos;
    struct inode          *f_inode;
    const struct file_operations *f_op;
    struct address_space  *f_mapping;
    void                  *private_data;
    /* ukc */
    void                  *ukc_proc;       /* process whose descriptor table holds it (SET_FD) */
    int                    ukc_fd;
    struct mm_struct      *ukc_mm;         /* the opener's mm, held while the file lives (mm_users) */
};
static inline struct inode *file_inode(const struct file *f) { return f->f_inode; }
static inline unsigned int iminor(const struct inode *i) { return MINOR(i->i_rdev); }
static inline unsigned int imajor(const struct inode *i) { return MAJOR(i->i_rdev); }
static inline loff_t i_size_read(const struct inode *i) { return i->i_size; }
static inline int nonseekable_open(struct inode *i, struct file *f) { (void)i; (void)f; return 0; }
loff_t noop_llseek(struct file *f, loff_t o, int w);
struct file *fget(unsigned int fd);
void fput(struct file *f);
static inline struct file *get_file(struct file *f) { atomic_long_inc(&f->f_count); return f; }
static inline void poll_wait(struct file *f, wait_queue_head_t *wq, poll_table *p) { (void)f; (void)wq; (void)p; }

/* ukc side of the XnuNvgUVM connection (U2 calls these from nvxnu_uvm_open/bind_fd/ioctl/release, with the calling
 * thread inside ukc_task_enter_user; proc is the same process identity given there). */
int  ukc_chrdev_lookup(const char *name, unsigned int minor, dev_t *dev);  /* a registered region's device: 0, -ENODEV */
struct file *ukc_file_open(dev_t dev, int *err);                  /* the cdev's open(); NULL with *err negative */
int  ukc_file_bind_fd(struct file *f, void *proc, int fd);        /* 0, -EBUSY, -EINVAL */
long ukc_file_ioctl(struct file *f, unsigned int cmd, unsigned long arg);
void ukc_file_release(struct file *f);                            /* drops the connection's reference */
/* mmap of the file at addr (MAP_SHARED|MAP_FIXED, offset == addr as nvidia-uvm requires): f_op->mmap, then every page
 * it inserted (vm_insert_page) mapped into the calling task at addr. Only mappings whose pages the handler inserts
 * there and then (nvidia-uvm's semaphore pools) need addr free in the task. One whose pages come by later faults
 * (managed memory) is kept only with UKC_MMAP_RESERVED, the caller's word that [addr, addr+len) stays an inaccessible
 * reservation in the task (pages are then mapped over it one by one, ukc_file_fault); without it, it is closed again
 * and answered -EOPNOTSUPP. munmap takes the whole mapping only. */
#define UKC_MMAP_RESERVED 1
int  ukc_file_mmap(struct file *f, unsigned long addr, unsigned long len, unsigned long pgoff, int prot, int flags);
int  ukc_file_fault(struct file *f, unsigned long addr, int write);
int  ukc_file_munmap(struct file *f, unsigned long addr, unsigned long len);

struct cdev {
    struct module *owner;
    const struct file_operations *ops;
    dev_t dev;
    unsigned int count;
    struct list_head ukc_link;
};
void cdev_init(struct cdev *c, const struct file_operations *fops);
int  cdev_add(struct cdev *c, dev_t dev, unsigned int count);
void cdev_del(struct cdev *c);
int  alloc_chrdev_region(dev_t *dev, unsigned int baseminor, unsigned int count, const char *name);
void unregister_chrdev_region(dev_t from, unsigned int count);

#endif
