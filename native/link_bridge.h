#ifndef NVG_LINK_BRIDGE_H
#define NVG_LINK_BRIDGE_H
#include <stdint.h>
#include <stddef.h>
int nvg_link_register(unsigned,const char*,const char*);
int nvg_link_export(unsigned,const char*,const char*,uintptr_t);
int nvg_link_freeze(void);
int nvg_link_enable_worker_scope(void);
int nvg_link_worker_path(unsigned,const char *);
int nvg_link_late_path(unsigned,const char *);
void nvg_link_reset(void);
void *nvg_dlopen(const char*,int);
void *nvg_dlsym(void*,const char*);
void *nvg_dlvsym(void*,const char*,const char*);
int nvg_dlclose(void*);
char *nvg_dlerror(void);
int nvg___cxa_atexit(void (*)(void*),void*,void*);
void nvg___cxa_finalize(void*);
/* Linux x86-64 program header and initial dl_phdr_info ABI prefix. */
struct nvg_phdr {uint32_t type,flags;uint64_t offset,vaddr,paddr,filesz,memsz,align;};
struct nvg_phdr_info {uintptr_t addr;const char *name;const struct nvg_phdr *phdr;uint16_t phnum;};
struct nvg_dl_info {const char *fname;void *fbase;const char *sname;void *saddr;};
_Static_assert(sizeof(struct nvg_phdr)==56,"ELF64 phdr");
_Static_assert(sizeof(struct nvg_phdr_info)==32,"Linux dl_phdr_info prefix");
_Static_assert(sizeof(struct nvg_dl_info)==32,"Linux Dl_info");
int nvg_link_image(unsigned,uintptr_t,size_t,const struct nvg_phdr *,unsigned);
int nvg_link_export_sized(unsigned,const char*,const char*,uintptr_t,size_t);
int nvg_dladdr(const void *,struct nvg_dl_info *);
int nvg_link_name_address(uintptr_t,char *,size_t,uintptr_t *);
/* Public glibc link_map prefix; private loader fields are not exposed. */
struct nvg_link_map {uintptr_t addr;const char *name;void *dynamic;struct nvg_link_map *next,*prev;};
_Static_assert(sizeof(struct nvg_link_map)==40,"Linux link_map public prefix");
int nvg_link_dynamic(unsigned,uintptr_t);
int nvg_link_symbol_record(unsigned,const char *,uintptr_t,uintptr_t);
int nvg_dladdr1(const void *,struct nvg_dl_info *,void **,int);
int nvg_link_defer(unsigned,const char*,const char*,int (*)(unsigned));
int nvg_link_publish(unsigned);
int nvg_link_publish_native(unsigned);
/* Host only, before freeze: resolves dlopen("/proc/self/fd/N") to a registered module name by content (0, or errno). */
int nvg_link_fd_resolver(int (*)(int,char*,size_t));
int nvg_link_deferred_state(unsigned);
void nvg_link_set_error(const char*);
int nvg_dl_iterate_phdr(int (*)(struct nvg_phdr_info *,size_t,void *),void *);
#endif
