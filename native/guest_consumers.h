#ifndef NVG_GUEST_CONSUMERS_H
#define NVG_GUEST_CONSUMERS_H
#include "fs_bridge.h"
#include <stdio.h>
int nvg_guest_fxstat(int,int,struct nvg_stat *);
void *nvg_guest_mmap(void *,size_t,int,int,int,int64_t);
int nvg_guest_munmap(void *,size_t);
FILE *nvg_guest_fdopen(int,const char *);
FILE *nvg_guest_fopen(const char *,const char *);
int nvg_guest_fileno(FILE *);
int nvg_guest_fclose(FILE *);
struct nvg_dir *nvg_guest_opendir(const char *);
int nvg_guest_dirfd(struct nvg_dir *);
int nvg_guest_closedir(struct nvg_dir *);
#endif
