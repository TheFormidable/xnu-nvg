/* SPDX-License-Identifier: GPL-3.0-only */
/* ukc: procfs and seq_file (linux/proc_fs.h, seq_file.h). src/ukc_procfs.c.
 * A real in-kernel tree of entries (directories, files with their proc_ops and data, symlinks), not mounted
 * anywhere: nvidia-uvm creates its /proc/driver/nvidia-uvm tree and nothing outside the kernel reads it yet.
 * seq_file buffers output in memory, as Linux's does, for whoever reads an entry (ukc_proc_read, for diagnostics). */
#ifndef UKC_PROCFS_H
#define UKC_PROCFS_H

struct proc_dir_entry;
struct seq_file {
    char   *buf;
    size_t  size;
    size_t  count;
    loff_t  index;
    void   *private;
    bool    overflow;
};
struct proc_ops {
    unsigned int proc_flags;
    int (*proc_open)(struct inode *, struct file *);
    ssize_t (*proc_read)(struct file *, char __user *, size_t, loff_t *);
    ssize_t (*proc_write)(struct file *, const char __user *, size_t, loff_t *);
    loff_t (*proc_lseek)(struct file *, loff_t, int);
    int (*proc_release)(struct inode *, struct file *);
};
struct proc_dir_entry *proc_mkdir(const char *name, struct proc_dir_entry *parent);
struct proc_dir_entry *proc_mkdir_mode(const char *name, umode_t mode, struct proc_dir_entry *parent);
struct proc_dir_entry *proc_create_data(const char *name, umode_t mode, struct proc_dir_entry *parent,
                                        const struct proc_ops *ops, void *data);
struct proc_dir_entry *proc_symlink(const char *name, struct proc_dir_entry *parent, const char *dest);
void proc_remove(struct proc_dir_entry *e);
void remove_proc_entry(const char *name, struct proc_dir_entry *parent);
void *pde_data(const struct inode *inode);
#define PDE_DATA pde_data

int single_open(struct file *f, int (*show)(struct seq_file *, void *), void *data);
int single_release(struct inode *inode, struct file *f);
ssize_t seq_read(struct file *f, char __user *buf, size_t size, loff_t *ppos);
loff_t seq_lseek(struct file *f, loff_t offset, int whence);
void seq_printf(struct seq_file *m, const char *fmt, ...) __printf(2, 3);
void seq_vprintf(struct seq_file *m, const char *fmt, va_list ap);
void seq_puts(struct seq_file *m, const char *s);
void seq_putc(struct seq_file *m, char c);

/* ukc: read a file of the tree ("driver/nvidia-uvm/gpus/...") into a kernel buffer from the start, as a reader of /proc
 * would (diagnostics, tests). Bytes read or a negative errno. Removal waits for a read in progress, as on Linux. */
ssize_t ukc_proc_read(const char *path, char *buf, size_t size);

#endif
