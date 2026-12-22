#ifndef NVG_FS_BRIDGE_H
#define NVG_FS_BRIDGE_H
#include <stdint.h>
#include <stddef.h>
#include "rm_card.h"
struct nvg_stat {
    uint64_t dev,ino,nlink;
    uint32_t mode,uid,gid,pad;
    uint64_t rdev;
    int64_t size,blksize,blocks;
    int64_t atime_sec,atime_nsec,mtime_sec,mtime_nsec,ctime_sec,ctime_nsec;
    int64_t reserved[3];
};
struct nvg_dirent {
    uint64_t ino;
    int64_t off;
    uint16_t reclen;
    uint8_t type;
    char name[256];
};
_Static_assert(sizeof(struct nvg_stat)==144,"Linux x86-64 stat size");
_Static_assert(offsetof(struct nvg_stat,mode)==24 && offsetof(struct nvg_stat,rdev)==40 && offsetof(struct nvg_stat,atime_sec)==72,"stat offsets");
_Static_assert(sizeof(struct nvg_dirent)==280 && offsetof(struct nvg_dirent,name)==19,"Linux x86-64 dirent size");
struct nvg_dir;
typedef int (*nvg_filter)(const struct nvg_dirent *);
typedef int (*nvg_compare)(const struct nvg_dirent **,const struct nvg_dirent **);
/* Host-only namespace setup; role 1 control, role 2 device. */
int nvg_worker_device_namespace_enable(const struct nvg_rm_card *);
int nvg_worker_device_stat(int,struct nvg_stat *);
int nvg___xstat(int,const char *,struct nvg_stat *);
int nvg___xstat64(int,const char *,struct nvg_stat *);
int nvg___fxstat(int,int,struct nvg_stat *);
int nvg___fxstat64(int,int,struct nvg_stat *);
int nvg___lxstat(int,const char *,struct nvg_stat *);
int nvg___lxstat64(int,const char *,struct nvg_stat *);
struct nvg_dir *nvg_opendir(const char *);
struct nvg_dirent *nvg_readdir(struct nvg_dir *);
int nvg_closedir(struct nvg_dir *);
int nvg_dirfd(struct nvg_dir *);
int nvg_scandir(const char *,struct nvg_dirent ***,nvg_filter,nvg_compare);
int nvg_scandir64(const char *,struct nvg_dirent ***,nvg_filter,nvg_compare);
int nvg_alphasort(const struct nvg_dirent **,const struct nvg_dirent **);
int nvg_alphasort64(const struct nvg_dirent **,const struct nvg_dirent **);
int nvg_worker_xmknod(int,const char *,uint32_t,const uint64_t *);
struct nvg_statfs {int64_t type,bsize;uint64_t blocks,bfree,bavail,files,ffree;int32_t fsid[2];int64_t namelen,frsize,flags,spare[4];};
_Static_assert(sizeof(struct nvg_statfs)==120&&offsetof(struct nvg_statfs,namelen)==64,"Linux x86-64 statfs");
int nvg_statfs(const char *,struct nvg_statfs *);
int nvg_statfs64(const char *,struct nvg_statfs *);
struct nvg_statx_time {int64_t sec;uint32_t nsec;int32_t pad;};
struct nvg_statx {
    uint32_t mask,blksize;uint64_t attributes;uint32_t nlink,uid,gid;uint16_t mode,pad0;
    uint64_t ino,size,blocks,attributes_mask;
    struct nvg_statx_time atime,btime,ctime,mtime;
    uint32_t rdev_major,rdev_minor,dev_major,dev_minor;
    uint64_t spare[14];
};
_Static_assert(sizeof(struct nvg_statx)==256&&offsetof(struct nvg_statx,ino)==32&&offsetof(struct nvg_statx,atime)==64&&offsetof(struct nvg_statx,rdev_major)==128,"Linux statx");
int nvg_statx(int,const char *,int,unsigned,struct nvg_statx *);
#endif
