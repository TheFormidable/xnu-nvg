/* Ordinary host filesystem ABI. GPU virtual descriptors are not supported. */
#ifdef __APPLE__
#define _DARWIN_C_SOURCE 1
#else
#define _DEFAULT_SOURCE 1
#endif
#include "fs_bridge.h"
#include <sys/types.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#ifdef __APPLE__
#include <sys/mount.h>
#else
#include <sys/vfs.h>
#endif
#include <fcntl.h>
#include <unistd.h>
#ifndef __APPLE__
#include <sys/sysmacros.h>
#endif
#include <dirent.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include <limits.h>
#include "io_trace.h"
NVG_IO_ENABLE(nvg_fs_trace_enable)
int *nvg_errno_location(void);
void *nvg_malloc(size_t);
void *nvg_realloc(void *,size_t);
void nvg_free(void *);
static int linux_error(int e){
    switch(e){
        case EPERM:return 1;case ENOENT:return 2;case EINTR:return 4;
        case EIO:return 5;case ENXIO:return 6;case EBADF:return 9;
        case EAGAIN:return 11;case ENOMEM:return 12;case EACCES:return 13;
        case EFAULT:return 14;case EBUSY:return 16;case EEXIST:return 17;
        case ENODEV:return 19;case ENOTDIR:return 20;case EISDIR:return 21;
        case EINVAL:return 22;case ENFILE:return 23;case EMFILE:return 24;
        case EFBIG:return 27;case ENOSPC:return 28;case EROFS:return 30;
        case ENAMETOOLONG:return 36;case ENOSYS:return 38;case ELOOP:return 40;
        case EOVERFLOW:return 75;case ENOTSUP:return 95;
        default:return 5;
    }
}
static int fail(int e){*nvg_errno_location()=linux_error(e);return -1;}
static uint64_t dev_number(dev_t d){
    uint64_t a=(uint32_t)major(d),b=(uint32_t)minor(d);
    return ((a&0xfff)<<8)|(b&0xff)|((b&~UINT64_C(0xff))<<12)|((a&~UINT64_C(0xfff))<<32);
}
static void convert(const struct stat *s,struct nvg_stat *out){
    struct nvg_stat g={0};
    g.dev=dev_number(s->st_dev);g.ino=s->st_ino;g.nlink=s->st_nlink;
    g.mode=s->st_mode;g.uid=s->st_uid;g.gid=s->st_gid;g.rdev=dev_number(s->st_rdev);
    g.size=s->st_size;g.blksize=s->st_blksize;g.blocks=s->st_blocks;
#ifdef __APPLE__
    g.atime_sec=s->st_atimespec.tv_sec;g.atime_nsec=s->st_atimespec.tv_nsec;
    g.mtime_sec=s->st_mtimespec.tv_sec;g.mtime_nsec=s->st_mtimespec.tv_nsec;
    g.ctime_sec=s->st_ctimespec.tv_sec;g.ctime_nsec=s->st_ctimespec.tv_nsec;
#else
    g.atime_sec=s->st_atim.tv_sec;g.atime_nsec=s->st_atim.tv_nsec;
    g.mtime_sec=s->st_mtim.tv_sec;g.mtime_nsec=s->st_mtim.tv_nsec;
    g.ctime_sec=s->st_ctim.tv_sec;g.ctime_nsec=s->st_ctim.tv_nsec;
#endif
    memcpy(out,&g,sizeof(g));
}
/* Guest-only projection of the Linux NVIDIA character-device namespace.
 * Host controller must first prove the real NVRM control/device connection,
 * matching version and a valid single card. No host mknod or file changes.
 * Publication is once per disposable worker, before vendor execution. */
static atomic_uint device_namespace;
int nvg_worker_device_namespace_enable(const struct nvg_rm_card *card){
    if(!card||card->valid!=1||card->pci.vendor_id!=0x10de||!card->pci.device_id||
       card->minor_number!=0||card->pci.slot>31||card->pci.function>7)return 22;
    unsigned expected=0;
    return atomic_compare_exchange_strong(&device_namespace,&expected,1)?0:16;
}
int nvg_worker_device_stat(int role,struct nvg_stat *out){
    if(!atomic_load(&device_namespace)||role<1||role>2)return 0;
    if(!out)return fail(EFAULT);
    /* Linux ABI identifiers: NVIDIA char major 195, control minor 255,
     * device minor 0. Inodes and permissions are virtual namespace data,
     * not properties of Darwin's actual /dev filesystem. */
    struct nvg_stat g={0};
    g.ino=role==1?1:2;g.nlink=1;g.mode=0020666;
    g.uid=(uint32_t)getuid();g.gid=(uint32_t)getgid();
    g.rdev=(UINT64_C(195)<<8)|(role==1?255u:0u);g.blksize=4096;
    *out=g;return 1;
}
static int stat_op(int ver,const char *p,int fd,struct nvg_stat *out,int op){
    if(ver!=0&&ver!=1)return fail(EINVAL);
    if(!out||(op!=1&&!p))return fail(EFAULT);
    if(op!=1){
        int role=!strcmp(p,"/dev/nvidiactl")?1:!strcmp(p,"/dev/nvidia0")?2:0;
        int found=nvg_worker_device_stat(role,out);
        if(found)return found<0?-1:0;
    }
    struct stat s;
    int old=errno,rc=op==1?fstat(fd,&s):op==2?lstat(p,&s):stat(p,&s);
    int e=errno;errno=old;
    if(rc)return fail(e);
    convert(&s,out);return 0;
}
int nvg___xstat(int v,const char *p,struct nvg_stat *out){
    int rc=stat_op(v,p,0,out,0);
    nvg_io_log("xstat",p,512,rc,*nvg_errno_location(),(unsigned long)v);return rc;
}
int nvg___xstat64(int v,const char *p,struct nvg_stat *out){return nvg___xstat(v,p,out);}
int nvg___fxstat(int v,int fd,struct nvg_stat *out){return stat_op(v,NULL,fd,out,1);}
int nvg___fxstat64(int v,int fd,struct nvg_stat *out){return nvg___fxstat(v,fd,out);}
int nvg___lxstat(int v,const char *p,struct nvg_stat *out){return stat_op(v,p,0,out,2);}
int nvg___lxstat64(int v,const char *p,struct nvg_stat *out){return nvg___lxstat(v,p,out);}

struct nvg_dir {DIR *host;struct nvg_dirent current;};
struct nvg_dir *nvg_opendir(const char *p){
    if(!p){fail(EFAULT);return NULL;}
    int old=errno;DIR *d=opendir(p);int e=errno;errno=old;
    if(!d){fail(e);nvg_io_log("opendir",p,512,-1,*nvg_errno_location(),0);return NULL;}
    nvg_io_log("opendir",p,512,0,0,0);
    struct nvg_dir *g=nvg_malloc(sizeof(*g));
    if(!g){closedir(d);errno=old;return NULL;}
    g->host=d;return g;
}
static uint8_t dtype(unsigned char t){
    switch(t){
        case DT_FIFO:return 1;case DT_CHR:return 2;case DT_DIR:return 4;
        case DT_BLK:return 6;case DT_REG:return 8;case DT_LNK:return 10;
        case DT_SOCK:return 12;default:return 0;
    }
}
struct nvg_dirent *nvg_readdir(struct nvg_dir *g){
    if(!g){fail(EBADF);return NULL;}
    int old=errno;errno=0;struct dirent *d=readdir(g->host);int e=errno;
    if(!d){errno=old;if(e)fail(e);return NULL;}
    size_t n=strlen(d->d_name);
    if(n>=sizeof(g->current.name)){errno=old;fail(ENAMETOOLONG);return NULL;}
    errno=0;
    long off=telldir(g->host);
    e=errno;errno=old;
    if(off==-1&&e){fail(e);return NULL;}
    memset(&g->current,0,sizeof(g->current));
    g->current.ino=d->d_ino;g->current.off=off;g->current.type=dtype(d->d_type);
    g->current.reclen=(uint16_t)((offsetof(struct nvg_dirent,name)+n+1+7)&~(size_t)7);
    memcpy(g->current.name,d->d_name,n+1);return &g->current;
}
int nvg_closedir(struct nvg_dir *g){
    if(!g)return fail(EBADF);
    int old=errno,rc=closedir(g->host),e=errno;nvg_free(g);errno=old;
    return rc?fail(e):0;
}
int nvg_dirfd(struct nvg_dir *g){
    if(!g)return fail(EBADF);
    int old=errno,fd=dirfd(g->host),e=errno;errno=old;
    return fd<0?fail(e):fd;
}
int nvg_alphasort(const struct nvg_dirent **a,const struct nvg_dirent **b){
    return strcoll((*a)->name,(*b)->name);
}
int nvg_alphasort64(const struct nvg_dirent **a,const struct nvg_dirent **b){return nvg_alphasort(a,b);}
static void sort(struct nvg_dirent **v,struct nvg_dirent **tmp,size_t a,size_t b,nvg_compare cmp){
    if(b-a<2)return;
    size_t m=a+(b-a)/2;sort(v,tmp,a,m,cmp);sort(v,tmp,m,b,cmp);
    size_t i=a,j=m,k=a;
    while(i<m&&j<b){
        const struct nvg_dirent *left=v[i],*right=v[j];
        tmp[k++]=cmp(&left,&right)<=0?v[i++]:v[j++];
    }
    while(i<m)tmp[k++]=v[i++];
    while(j<b)tmp[k++]=v[j++];
    memcpy(v+a,tmp+a,(b-a)*sizeof(*v));
}
int nvg_scandir(const char *path,struct nvg_dirent ***out,nvg_filter select,nvg_compare cmp){
    if(!out)return fail(EFAULT);
    struct nvg_dir *d=nvg_opendir(path);if(!d)return -1;
    struct nvg_dirent **v=NULL;size_t n=0,cap=0;
    int saved=*nvg_errno_location(),error=0;
    for(;;){
        *nvg_errno_location()=0;
        struct nvg_dirent *e=nvg_readdir(d);
        if(!e){error=*nvg_errno_location();break;}
        if(select&&!select(e))continue;
        if(n==(size_t)INT_MAX){error=75;break;}
        if(n==cap){
            size_t next=cap?cap*2:32;if(next>(size_t)INT_MAX)next=INT_MAX;
            void *p=nvg_realloc(v,next*sizeof(*v));if(!p){error=12;break;}
            v=p;cap=next;
        }
        v[n]=nvg_malloc(sizeof(*e));if(!v[n]){error=12;break;}
        memcpy(v[n],e,sizeof(*e));n++;
    }
    if(nvg_closedir(d)&&!error)error=*nvg_errno_location();
    if(!error&&cmp&&n>1){
        struct nvg_dirent **tmp=nvg_malloc(n*sizeof(*tmp));
        if(!tmp)error=12;
        else{sort(v,tmp,0,n,cmp);nvg_free(tmp);}
    }
    if(error){for(size_t i=0;i<n;i++)nvg_free(v[i]);nvg_free(v);*nvg_errno_location()=error;return -1;}
    *out=v;*nvg_errno_location()=saved;return (int)n;
}
int nvg_scandir64(const char *p,struct nvg_dirent ***out,nvg_filter f,nvg_compare c){return nvg_scandir(p,out,f,c);}

/* Linux __xmknod v0: only ordinary files and FIFOs in the isolated
 * worker. Never manufacture Linux device nodes or route to host devices. */
static int worker_xmknod(int ver,const char *path,uint32_t mode,const uint64_t *dev){
    if(ver!=0)return fail(EINVAL);
    if(!path||!dev)return fail(EFAULT);
    if(mode&~0177777u)return fail(EINVAL);
    uint32_t type=mode&0170000u;
    if(type==0020000u||type==0060000u)return fail(EPERM);
    if(type&&type!=0100000u&&type!=0010000u)return fail(ENOTSUP);
    int saved=errno,rc,e;
    if(type==0010000u)rc=mkfifo(path,(mode_t)(mode&07777u));
    else{
        int fd=open(path,O_WRONLY|O_CREAT|O_EXCL,(mode_t)(mode&07777u));
        rc=fd<0?-1:close(fd);
    }
    e=errno;errno=saved;return rc?fail(e):0;
}

int nvg_worker_xmknod(int ver,const char *path,uint32_t mode,const uint64_t *dev){
    int rc=worker_xmknod(ver,path,mode,dev);
    nvg_io_log("xmknod",path,512,rc,*nvg_errno_location(),mode);return rc;
}

/* Linux statfs capacity and flags. Darwin-only filesystems have no
 * Linux kernel magic: return zero (unknown), not a made-up ext4 type. */
int nvg_statfs(const char *path,struct nvg_statfs *out){
    if(!path||!out)return fail(EFAULT);
    struct statfs x;
    int saved=errno,rc=statfs(path,&x),e=errno;errno=saved;
    if(rc)return fail(e);
    struct nvg_statfs z={0};
    z.bsize=x.f_bsize;z.blocks=x.f_blocks;z.bfree=x.f_bfree;
    z.bavail=x.f_bavail;z.files=x.f_files;z.ffree=x.f_ffree;
    memcpy(z.fsid,&x.f_fsid,sizeof(z.fsid));
#ifdef __APPLE__
    struct statvfs v;
    saved=errno;rc=statvfs(path,&v);e=errno;errno=saved;
    if(rc)return fail(e);
    z.namelen=v.f_namemax;z.frsize=v.f_frsize;
    if(!strcmp(x.f_fstypename,"nfs"))z.type=0x6969;
    else if(!strcmp(x.f_fstypename,"msdos"))z.type=0x4d44;
    else if(!strcmp(x.f_fstypename,"exfat"))z.type=0x2011bab0;
    else if(!strcmp(x.f_fstypename,"cd9660"))z.type=0x9660;
    else if(!strcmp(x.f_fstypename,"udf"))z.type=0x15013346;
    if(x.f_flags&MNT_RDONLY)z.flags|=1;
    if(x.f_flags&MNT_NOSUID)z.flags|=2;
    if(x.f_flags&MNT_NODEV)z.flags|=4;
    if(x.f_flags&MNT_NOEXEC)z.flags|=8;
    if(x.f_flags&MNT_SYNCHRONOUS)z.flags|=16;
#else
    z.type=x.f_type;z.namelen=x.f_namelen;z.frsize=x.f_frsize;z.flags=x.f_flags;
#endif
    *out=z;return 0;
}
int nvg_statfs64(const char *path,struct nvg_statfs *out){return nvg_statfs(path,out);}

/* ---------- Stage 149: NVML (optional module 37) ---------- */
int nvg_guest_pin_native(int fd);
/* glibc __fxstatat(ver, dirfd, path, out, flags): AT_FDCWD (-100) or an absolute path is exactly
 * __xstat/__lxstat (including the guest's /dev/nvidia* namespace); a guest directory descriptor is
 * pinned and asked natively. Only AT_SYMLINK_NOFOLLOW (0x100) is a valid flag here. */
int nvg___fxstatat(int v,int dirfd,const char *p,struct nvg_stat *out,int flags){
    if(flags&~0x100)return fail(EINVAL);
    if(!p||!out)return fail(EFAULT);
    if(dirfd==-100||p[0]=='/')return flags?nvg___lxstat(v,p,out):nvg___xstat(v,p,out);
    if(v!=0&&v!=1)return fail(EINVAL);
    int pin=nvg_guest_pin_native(dirfd);if(pin<0)return -1;
    struct stat s;
    int old=errno,rc=fstatat(pin,p,&s,flags?AT_SYMLINK_NOFOLLOW:0),e=errno;
    (void)close(pin);errno=old;
    if(rc)return fail(e);
    convert(&s,out);return 0;
}
/* statx (syscall 332), the Linux struct: CUPTI's boost::filesystem calls it directly and has no fallback. Answered from
 * the same data as __fxstatat (basic stats; no birth time or attributes, which the mask says). Flags: SYMLINK_NOFOLLOW,
 * NO_AUTOMOUNT, the two sync hints and EMPTY_PATH (the descriptor itself). */
int nvg_statx(int dirfd,const char *p,int flags,unsigned mask,struct nvg_statx *out){
    (void)mask;
    if(flags&~(0x100|0x800|0x6000|0x1000))return fail(EINVAL);
    if(!p||!out)return fail(EFAULT);
    struct nvg_stat s;
    if(!*p){
        if(!(flags&0x1000))return fail(ENOENT);
        if(dirfd==-100){if(nvg___xstat(1,".",&s))return -1;}
        else{
            int pin=nvg_guest_pin_native(dirfd);if(pin<0)return -1;
            struct stat h;int old=errno,rc=fstat(pin,&h),e=errno;
            (void)close(pin);errno=old;
            if(rc)return fail(e);
            convert(&h,&s);
        }
    }else if(nvg___fxstatat(1,dirfd,p,&s,flags&0x100))return -1;
    struct nvg_statx x={0};
    x.mask=0x7ff;x.blksize=(uint32_t)s.blksize;x.nlink=(uint32_t)s.nlink;x.uid=s.uid;x.gid=s.gid;x.mode=(uint16_t)s.mode;
    x.ino=s.ino;x.size=(uint64_t)s.size;x.blocks=(uint64_t)s.blocks;
    x.atime.sec=s.atime_sec;x.atime.nsec=(uint32_t)s.atime_nsec;
    x.mtime.sec=s.mtime_sec;x.mtime.nsec=(uint32_t)s.mtime_nsec;
    x.ctime.sec=s.ctime_sec;x.ctime.nsec=(uint32_t)s.ctime_nsec;
    x.rdev_major=(uint32_t)(((s.rdev>>8)&0xfff)|((s.rdev>>32)&~UINT64_C(0xfff)));
    x.rdev_minor=(uint32_t)((s.rdev&0xff)|((s.rdev>>12)&~UINT64_C(0xff)));
    x.dev_major=(uint32_t)(((s.dev>>8)&0xfff)|((s.dev>>32)&~UINT64_C(0xfff)));
    x.dev_minor=(uint32_t)((s.dev&0xff)|((s.dev>>12)&~UINT64_C(0xff)));
    *out=x;return 0;
}
void nvg_rewinddir(struct nvg_dir *g){if(g)rewinddir(g->host);}
