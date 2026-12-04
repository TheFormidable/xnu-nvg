/* SPDX-License-Identifier: Apache-2.0 */
/* ukc: module surface (linux/module.h, moduleparam.h, init.h, export.h, version.h, utsname.h). nvidia-uvm lives
 * inside NVGRM's kext: module_init/module_exit name the functions NVGRM calls (nvxnu_uvm_start/stop, U2), symbols
 * need no export, and module parameters keep their compiled-in defaults (no boot-args yet). */
#ifndef UKC_MODULE_H
#define UKC_MODULE_H

struct module { const char *name; };
extern struct module ukc_this_module;
#define THIS_MODULE (&ukc_this_module)
static inline bool try_module_get(struct module *m) { (void)m; return true; }
static inline void module_put(struct module *m) { (void)m; }
static inline void __module_get(struct module *m) { (void)m; }
#define module_init(fn)  int ukc_module_init(void) { return fn(); }
#define module_exit(fn)  void ukc_module_exit(void) { fn(); }
int  ukc_module_init(void);
void ukc_module_exit(void);
#define MODULE_LICENSE(x)
#define MODULE_INFO(t, i)
#define MODULE_VERSION(x)
#define MODULE_DESCRIPTION(x)
#define MODULE_AUTHOR(x)
#define MODULE_ALIAS(x)
#define MODULE_ALIAS_CHARDEV_MAJOR(x)
#define MODULE_DEVICE_TABLE(t, n)
#define MODULE_SOFTDEP(x)
#define MODULE_PARM_DESC(p, d)
#define MODULE_IMPORT_NS(ns)
#define EXPORT_SYMBOL(s)
#define EXPORT_SYMBOL_GPL(s)
#define EXPORT_SYMBOL_NS_GPL(s, ns)
#define module_param(name, type, perm)              static void *__ukc_param_##name __attribute__((unused)) = &(name)
#define module_param_named(n, v, type, perm)        static void *__ukc_param_##n __attribute__((unused)) = &(v)
#define module_param_string(name, s, len, perm)     static void *__ukc_param_##name __attribute__((unused)) = (s)
#define module_param_array(name, type, nump, perm)  static void *__ukc_param_##name __attribute__((unused)) = (name)
#define S_IRUSR 00400
#define S_IWUSR 00200
#define S_IRGRP 00040
#define S_IROTH 00004
#define S_IRUGO (S_IRUSR | S_IRGRP | S_IROTH)
#define S_IWUGO (S_IWUSR | 00020 | 00002)
#define S_IXUSR 00100
#define S_IXGRP 00010
#define S_IXOTH 00001
#define S_IXUGO (S_IXUSR | S_IXGRP | S_IXOTH)
#define S_IFMT  0170000
#define S_IFDIR 0040000
#define S_IFCHR 0020000
#define S_IFREG 0100000
#define S_IFLNK 0120000
#define S_ISDIR(m) (((m) & S_IFMT) == S_IFDIR)
#define S_ISREG(m) (((m) & S_IFMT) == S_IFREG)
#define S_ISLNK(m) (((m) & S_IFMT) == S_IFLNK)

#define LINUX_VERSION_CODE KERNEL_VERSION(6, 8, 0)   /* the API shape ukc implements (U0 measured on 6.8) */
#define UTS_RELEASE "6.8.0-ukc"
struct new_utsname { char sysname[65], nodename[65], release[65], version[65], machine[65], domainname[65]; };
struct new_utsname *ukc_utsname(void);
#define init_utsname() ukc_utsname()
#define utsname()      ukc_utsname()

void get_random_bytes(void *buf, size_t n);
static inline u32 get_random_u32(void) { u32 v; get_random_bytes(&v, sizeof(v)); return v; }
static inline u64 get_random_u64(void) { u64 v; get_random_bytes(&v, sizeof(v)); return v; }
#define prandom_u32() get_random_u32()

#endif
