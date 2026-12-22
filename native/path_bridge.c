/* Ordinary filesystem paths and descriptor-aware operations.
 * No device creation or synthetic Linux device metadata. Not a sandbox. */
#ifdef __APPLE__
#define _DARWIN_C_SOURCE 1
#else
#define _GNU_SOURCE 1
#endif
#ifdef __APPLE__
#include <mach-o/dyld.h>
#endif
#include "guest_fd.h"
#include <unistd.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <sys/file.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <stdint.h>
#include <errno.h>
#include <limits.h>
#include "io_trace.h"
NVG_IO_ENABLE(nvg_path_trace_enable)
int *nvg_errno_location(void);
static int fail(int e){*nvg_errno_location()=e;return -1;}
static int err(int e){
    switch(e){
        case EPERM:return 1;case ENOENT:return 2;case EINTR:return 4;
        case EIO:return 5;case ENXIO:return 6;case EBADF:return 9;
        case EAGAIN:return 11;case ENOMEM:return 12;case EACCES:return 13;
        case EFAULT:return 14;case EBUSY:return 16;case EEXIST:return 17;
        case EXDEV:return 18;case ENODEV:return 19;case ENOTDIR:return 20;
        case EISDIR:return 21;case EINVAL:return 22;case ENFILE:return 23;
        case EMFILE:return 24;case EFBIG:return 27;case ENOSPC:return 28;
        case ESPIPE:return 29;case EROFS:return 30;case EMLINK:return 31;
        case ENAMETOOLONG:return 36;case ENOLCK:return 37;case ENOSYS:return 38;
        case ENOTEMPTY:return 39;case ELOOP:return 40;case EOVERFLOW:return 75;
        case ENOTSUP:return 95;case EDQUOT:return 122;default:return 5;
    }
}
static void drop(int fd){int old=errno;if(fd>=0)(void)close(fd);errno=old;}
#define PATH_OP(NAME,CALL,ARGS,CHECK) \
int nvg_##NAME ARGS { \
    if(!(CHECK))return fail(14); \
    int old=errno,rc=(CALL),e=errno;errno=old; \
    return rc<0?fail(err(e)):rc; \
}
PATH_OP(unlink,unlink(p),(const char *p),p)
PATH_OP(remove,remove(p),(const char *p),p)
PATH_OP(mkdir,mkdir(p,(mode_t)(mode&07777u)),(const char *p,unsigned mode),p)
PATH_OP(symlink,symlink(target,p),(const char *target,const char *p),target&&p)
PATH_OP(chmod,chmod(p,(mode_t)(mode&07777u)),(const char *p,unsigned mode),p)
PATH_OP(chown,chown(p,(uid_t)uid,(gid_t)gid),(const char *p,uint32_t uid,uint32_t gid),p)
PATH_OP(chdir,chdir(p),(const char *p),p)
/* Stage 146 (optional libcuda module). */
PATH_OP(rename,rename(from,p),(const char *from,const char *p),from&&p)
PATH_OP(rmdir,rmdir(p),(const char *p),p)
PATH_OP(mkfifo,mkfifo(p,(mode_t)(mode&07777u)),(const char *p,unsigned mode),p)
/* libstdc++ (std::filesystem). */
PATH_OP(link,link(from,p),(const char *from,const char *p),from&&p)
PATH_OP(truncate,truncate(p,(off_t)len),(const char *p,int64_t len),p)
int nvg_access(const char *p,int mode){
    int rc;
    if(!p)rc=fail(14);
    else if(mode&~7)rc=fail(22);
    else{
        int old=errno;rc=access(p,mode);int e=errno;errno=old;
        if(rc<0)rc=fail(err(e));
    }
    nvg_io_log("access",p,512,rc,*nvg_errno_location(),(unsigned long)mode);return rc;
}
/* /proc/self/exe (and /proc/<own pid>/exe): the process's executable, as Linux's procfs link gives it: the canonical
 * absolute path, not NUL-terminated, truncated to n. NGX reads it to name the application (NGXGetLibraryFromAddress). */
#ifdef __APPLE__
static int proc_exe(const char *p){
    if(!strcmp(p,"/proc/self/exe")||!strcmp(p,"/proc/thread-self/exe"))return 1;
    char own[48];snprintf(own,sizeof own,"/proc/%d/exe",(int)getpid());
    return !strcmp(p,own);
}
#endif
ssize_t nvg_readlink(const char *p,char *buf,size_t n){
    if(!p||!buf)return fail(14);
    if(!n||n>(size_t)SSIZE_MAX)return fail(22);
#ifdef __APPLE__
    if(proc_exe(p)){
        char raw[PATH_MAX],real[PATH_MAX];uint32_t size=sizeof raw;
        int old=errno;
        if(_NSGetExecutablePath(raw,&size)||!realpath(raw,real)){errno=old;return fail(2);}
        errno=old;size_t len=strlen(real);if(len>n)len=n;
        memcpy(buf,real,len);nvg_io_log("readlink",p,512,(int)len,0,0);return (ssize_t)len;
    }
#endif
    int old=errno;ssize_t rc=readlink(p,buf,n);int e=errno;errno=old;
    return rc<0?fail(err(e)):rc;
}
/* Stage 149 (NVML bridges): readlinkat on a guest directory descriptor, pinned to its host fd for the call. */
ssize_t nvg_readlinkat(int dirfd,const char *p,char *buf,size_t n){
    if(!p||!buf)return fail(14);
    if(dirfd==-100||p[0]=='/')return nvg_readlink(p,buf,n);
    if(!n||n>(size_t)SSIZE_MAX)return fail(22);
    int pin=nvg_guest_pin_native(dirfd);if(pin<0)return -1;
    int old=errno;ssize_t rc=readlinkat(pin,p,buf,n);int e=errno;(void)close(pin);errno=old;
    return rc<0?fail(err(e)):rc;
}
char *nvg_getcwd(char *buf,size_t size){
    if(buf&&!size){fail(22);return NULL;}
    int old=errno;char *p=getcwd(buf,size);int e=errno;errno=old;
    if(!p)fail(e==ERANGE?34:err(e));
    return p;
}
char *nvg_realpath(const char *p,char *buf){
    if(!p){fail(22);return NULL;}
    /* Native realpath(NULL) allocates using the same malloc family.
     * The Linux caller's non-NULL buffer is assumed to have PATH_MAX bytes. */
    int old=errno;char *resolved=realpath(p,NULL);int e=errno;errno=old;
    if(!resolved){fail(err(e));return NULL;}
    if(!buf)return resolved;
    size_t n=strlen(resolved)+1;
    if(n>4096){free(resolved);fail(36);return NULL;}
    memcpy(buf,resolved,n);free(resolved);errno=old;return buf;
}
char *nvg_dirname(char *p){
    static char dot[]=".",root[]="/";
    if(!p||!*p)return dot;
    size_t n=strlen(p);
    while(n&&p[n-1]=='/')n--;
    if(!n)return root;
    while(n&&p[n-1]!='/')n--;
    if(!n)return dot;
    while(n&&p[n-1]=='/')n--;
    if(!n)return root;
    p[n]=0;return p;
}
/* Linux AT_FDCWD=-100, AT_EACCESS=0x200, AT_SYMLINK_NOFOLLOW=0x100.
 * Both flags have explicit translation, not numeric passthrough. */
static int access_at(int dir,const char *p,int mode,int flags,int guest){
    if(!p)return fail(14);
    if(mode&~7||flags&~0x300)return fail(22);
    int native_flags=0,base=AT_FDCWD,owned=-1;
    if(flags&0x200)native_flags|=AT_EACCESS;
    if(flags&0x100)native_flags|=AT_SYMLINK_NOFOLLOW;
    if(p[0]!='/'&&dir!=-100){
        if(guest){owned=nvg_guest_pin_native(dir);if(owned<0)return -1;base=owned;}
        else base=dir;
    }
    int old=errno,rc=faccessat(base,p,mode,native_flags),e=errno;errno=old;
    drop(owned);return rc<0?fail(err(e)):rc;
}
int nvg_faccessat(int d,const char *p,int mode,int flags){return access_at(d,p,mode,flags,0);}
int nvg_guest_faccessat(int d,const char *p,int mode,int flags){return access_at(d,p,mode,flags,1);}
static int flock_op(int fd,int op){
    int base=op&~4,native;
    switch(base){case 1:native=LOCK_SH;break;case 2:native=LOCK_EX;break;
        case 8:native=LOCK_UN;break;default:return fail(22);}
    if(op&4)native|=LOCK_NB;
    int old=errno,rc=flock(fd,native),e=errno;errno=old;
    return rc<0?fail(e==EWOULDBLOCK?11:err(e)):rc;
}
int nvg_flock(int fd,int op){return flock_op(fd,op);}
int nvg_guest_flock(int fd,int op){
    int pin=nvg_guest_pin_native(fd);if(pin<0)return -1;
    int rc=flock_op(pin,op);drop(pin);return rc;
}
static int lockf_op(int fd,int cmd,int64_t length){
    int native;
    switch(cmd){case 0:native=F_ULOCK;break;case 1:native=F_LOCK;break;
        case 2:native=F_TLOCK;break;case 3:native=F_TEST;break;default:return fail(22);}
    int old=errno,rc=lockf(fd,native,(off_t)length),e=errno;errno=old;
    return rc<0?fail(err(e)):rc;
}
int nvg_lockf(int fd,int cmd,int64_t length){return lockf_op(fd,cmd,length);}
/* POSIX record locks are process-associated and any close can release them.
 * Temporary pin/close is incompatible with lockf, so guest lockf is not bound. */
int nvg_mkstemp(char *p){
    if(!p)return fail(14);
    int old=errno,fd=mkstemp(p),e=errno;errno=old;
    return fd<0?fail(err(e)):fd;
}
int nvg_guest_mkstemp(char *p){
    int fd=nvg_mkstemp(p);if(fd<0)return -1;
    int g=nvg_guest_import(fd,0),ge=*nvg_errno_location();
    drop(fd);
    if(g<0){int old=errno;(void)unlink(p);errno=old;return fail(ge);}
    return g;
}
