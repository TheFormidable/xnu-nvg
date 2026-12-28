/* SPDX-License-Identifier: GPL-3.0-only */
/* ukc: module surface (linux/module.h, moduleparam.h, init.h, export.h, version.h, utsname.h). nvidia-uvm lives
 * inside NVGRM's kext: module_init/module_exit name the functions NVGRM calls (nvxnu_uvm_start/stop, U2), symbols
 * need no export. Module parameters are read from boot-args as Linux reads them from its command line,
 * nvidia_uvm.<name>=<value> (K-UVM §10): module_param leaves a record (struct ukc_param) under a global name of its
 * own, build_uvm_ukc.sh lists those records from the compiled objects into a table, and module_init applies the
 * table (ukc_params_load) before it runs uvm_init. Without the boot-arg a parameter keeps its compiled-in default. */
#ifndef UKC_MODULE_H
#define UKC_MODULE_H

struct module { const char *name; };
extern struct module ukc_this_module;
#define THIS_MODULE (&ukc_this_module)
static inline bool try_module_get(struct module *m) { (void)m; return true; }
static inline void module_put(struct module *m) { (void)m; }
static inline void __module_get(struct module *m) { (void)m; }
/* The types nvidia-uvm 620.70.06 declares parameters with. charp values live in ukc's own storage (ukc_params.c). */
enum ukc_param_type { UKC_PARAM_int, UKC_PARAM_uint, UKC_PARAM_bool, UKC_PARAM_ulong, UKC_PARAM_charp };
typedef int           ukc_param_ctype_int;
typedef unsigned int  ukc_param_ctype_uint;
typedef bool          ukc_param_ctype_bool;
typedef unsigned long ukc_param_ctype_ulong;
typedef char *        ukc_param_ctype_charp;
struct ukc_param {
    const char          *name;
    enum ukc_param_type  type;
    void                *var;
};
/* The type check is Linux's __param_check: a pointer to the variable must convert to a pointer to the type, so an
 * int declared as uint passes (only a pointer-sign difference, as nvidia-uvm has two) and anything else fails. */
#define UKC_PARAM(pname, v, type)                                                                                  \
    static inline __attribute__((unused)) ukc_param_ctype_##type *ukc_param_check__##pname(void) { return &(v); } \
    const struct ukc_param ukc_param__##pname = { #pname, UKC_PARAM_##type, &(v) }
/* Applies a NULL-terminated table: each parameter whose boot-arg is present takes its value. Returns how many did. */
int  ukc_params_apply(const struct ukc_param *const *table);
void ukc_params_load(void);   /* the table build_uvm_ukc.sh generates (ukc_params_table.c) */
#define module_init(fn)  int ukc_module_init(void) { ukc_params_load(); return fn(); }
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
#define module_param(name, type, perm)              UKC_PARAM(name, name, type)
#define module_param_named(n, v, type, perm)        UKC_PARAM(n, v, type)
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
