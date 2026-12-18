/* Provisional ordinary-descriptor and tracked VM backend. No NVIDIA devices,
 * no arbitrary ioctl/syscall, no executable or fixed mappings. */
#ifdef __APPLE__
#define _DARWIN_C_SOURCE 1
#else
#define _DEFAULT_SOURCE 1
#endif
#include <sys/types.h>
#include <sys/stat.h>
#include <sys/mman.h>
#include <unistd.h>
#include <fcntl.h>
#include <stdarg.h>
#include <stdint.h>
#include <stddef.h>
#include <errno.h>
#include <pthread.h>
#include <stdlib.h>
#include <string.h>
#include <limits.h>
#include <stdio.h>
#include "nvg_note.h"   /* refusals reach the unified log too */
int *nvg_errno_location(void);
static int linux_error(int e){
    switch(e){
        case EPERM:return 1;case ENOENT:return 2;case EINTR:return 4;
        case EIO:return 5;case ENXIO:return 6;case EBADF:return 9;
        case EAGAIN:return 11;case ENOMEM:return 12;case EACCES:return 13;
        case EFAULT:return 14;case EBUSY:return 16;case EEXIST:return 17;
        case ENODEV:return 19;case ENOTDIR:return 20;case EISDIR:return 21;
        case EINVAL:return 22;case ENFILE:return 23;case EMFILE:return 24;
        case EFBIG:return 27;case ENOSPC:return 28;case ESPIPE:return 29;
        case EROFS:return 30;case EPIPE:return 32;case ENOSYS:return 38;
        case EOVERFLOW:return 75;case ENOTSUP:return 95;default:return 5;
    }
}
static int fail(int e){*nvg_errno_location()=linux_error(e);return -1;}
/* These are native descriptor numbers, not a virtual namespace. Caller must
 * own them and serialize close/reuse with operations. Exclude special devices. */
static int ordinary(int fd,int regular_only){
    struct stat s;int old=errno,rc=fstat(fd,&s),e=errno;errno=old;
    if(rc)return fail(e);
    if(S_ISREG(s.st_mode)||(!regular_only&&(S_ISFIFO(s.st_mode)||S_ISDIR(s.st_mode))))return 0;
    return fail(ENOTSUP);
}
#define FD_CALL(T,N,ARGS,CALL,REG) T nvg_##N ARGS { \
    if(ordinary(fd,REG))return -1; \
    int old=errno;T v=CALL;int e=errno;errno=old; \
    if(v<0){return fail(e);}return v; }
FD_CALL(ssize_t,read,(int fd,void *p,size_t n),read(fd,p,n),0)
FD_CALL(ssize_t,write,(int fd,const void *p,size_t n),write(fd,p,n),0)
FD_CALL(int,close,(int fd),close(fd),0)
FD_CALL(int,dup,(int fd),dup(fd),0)
FD_CALL(int64_t,lseek,(int fd,int64_t offset,int whence),lseek(fd,(off_t)offset,whence),0)
FD_CALL(int,ftruncate,(int fd,int64_t n),ftruncate(fd,(off_t)n),1)
int64_t nvg_lseek64(int fd,int64_t off,int w){return nvg_lseek(fd,off,w);}
int nvg_ftruncate64(int fd,int64_t n){return nvg_ftruncate(fd,n);}
int nvg_pipe(int *p){
    if(!p)return fail(EFAULT);
    int old=errno,rc=pipe(p),e=errno;errno=old;return rc?fail(e):0;
}
/* Linux F_* numbers and flag values are not Darwin values. Only audited
 * integer/no-argument operations are allowed; no pointer-valued fcntl. */
int nvg_fcntl(int fd,int cmd,...){
    if(ordinary(fd,0))return -1;
    int native, arg=0,hasarg=0;
    switch(cmd){
        case 0:native=F_DUPFD;hasarg=1;break;
        case 1:native=F_GETFD;break;
        case 2:native=F_SETFD;hasarg=1;break;
        case 3:native=F_GETFL;break;
        case 4:native=F_SETFL;hasarg=1;break;
        default:return fail(ENOTSUP);
    }
    if(hasarg){va_list ap;va_start(ap,cmd);arg=va_arg(ap,int);va_end(ap);}
    if(cmd==2){if(arg&~1)return fail(EINVAL);arg=arg?FD_CLOEXEC:0;}
    if(cmd==4){
        /* Accept access bits and append/nonblocking only. */
        if(arg&~(3|0x400|0x800|0x8000))return fail(ENOTSUP);
        arg=((arg&0x400)?O_APPEND:0)|((arg&0x800)?O_NONBLOCK:0);
    }
    int old=errno,v=hasarg?fcntl(fd,native,arg):fcntl(fd,native),e=errno;errno=old;
    if(v<0)return fail(e);
    if(cmd==1)return (v&FD_CLOEXEC)?1:0;
    if(cmd==3){
        int access=v&O_ACCMODE,out;
        if(access==O_RDONLY)out=0;else if(access==O_WRONLY)out=1;
        else if(access==O_RDWR)out=2;else return fail(ENOTSUP);
        if(v&O_APPEND)out|=0x400;
        if(v&O_NONBLOCK)out|=0x800;
        return out|0x8000; /* x86-64 kernel O_LARGEFILE bit */
    }
    return v;
}
#define LIMIT 65536   /* Linux keeps vm.max_map_count (65530) mappings; loops stop at regions_hw */
#define PAGE 4096u
struct region {uintptr_t base;size_t length;};
static struct region regions[LIMIT];
static int regions_hw;
static pthread_mutex_t vm_lock=PTHREAD_MUTEX_INITIALIZER;
/* A guest mapping request this bridge cannot honour is always said on stderr (the first 64), never only as errno. */
static void vm_note(const char *what,void *p,size_t n,int arg){
    static int said;if(__atomic_fetch_add(&said,1,__ATOMIC_RELAXED)>=64)return;
    unsigned live=0;for(int i=0;i<regions_hw;i++)if(regions[i].length)live++;
    int e=errno;fprintf(stderr,"%s address=%p bytes=0x%zx arg=%d live_regions=%u\n",what,p,n,arg,live);fflush(stderr);errno=e;
}
static size_t rounded(size_t n){return n&&n<=SIZE_MAX-(PAGE-1)?(n+PAGE-1)&~(size_t)(PAGE-1):0;}
static int tracked(void *p,size_t n,int exact){
    uintptr_t base=(uintptr_t)p;
    if(!n||base%PAGE||base>UINTPTR_MAX-n)return -1;
    for(int i=0;i<regions_hw;i++){
        struct region *r=&regions[i];
        if(!r->length||base<r->base)continue;
        size_t off=base-r->base;
        if(off<=r->length&&n<=r->length-off&&(!exact||(off==0&&n==r->length)))return i;
    }
    return -1;
}
/* The guest's anonymous memory carries a VM tag on Darwin (mmap's fd for MAP_ANON), so a range can be asked whether all
 * of it is still that memory. vfd.c gives its reservations inside guest ranges the same tag (NVG_VM_TAG, vm_tag.h). */
#include "vm_tag.h"
#ifdef __APPLE__
#include <mach/mach.h>
#include <mach/mach_vm.h>
#define NVG_ANON_FD VM_MAKE_TAG(NVG_VM_TAG)
static int range_is_guest(uintptr_t a,size_t n){
    mach_vm_address_t at=a;const mach_vm_address_t end=(mach_vm_address_t)a+n;
    while(at<end){
        mach_vm_address_t start=at;mach_vm_size_t size=0;natural_t depth=0;
        struct vm_region_submap_info_64 info;
        for(;;){
            mach_msg_type_number_t count=VM_REGION_SUBMAP_INFO_COUNT_64;start=at;
            if(mach_vm_region_recurse(mach_task_self(),&start,&size,&depth,(vm_region_recurse_info_t)&info,&count)!=KERN_SUCCESS)return 0;
            if(!info.is_submap)break;
            depth++;
        }
        if(start>at||!size||info.user_tag!=NVG_VM_TAG)return 0;   /* a hole, or not the guest's anonymous memory */
        at=start+size;
    }
    return 1;
}
#else
#define NVG_ANON_FD -1
static int range_is_guest(uintptr_t a,size_t n){(void)a;(void)n;return 1;}   /* no tag off Darwin: the table decides */
#endif
static int prot_native(int p){
    if(p&~3)return -1;
    return ((p&1)?PROT_READ:0)|((p&2)?PROT_WRITE:0);
}
void *nvg_mmap(void *hint,size_t length,int prot,int flags,int fd,int64_t off){
    /* Linux MAP_NORESERVE (0x4000) and MAP_POPULATE (0x8000) only say how the pages are committed; XNU commits on touch
     * and keeps no reservation either way, so both are dropped. K1 24H241 (16:25): every allocation over 64 MiB (a 66 MB
     * buffer, a 4K RGBA16F image) failed inside the ICD with no call reaching the facade; a refused guest mapping was
     * said nowhere, and a reservation with one of these flags is the likeliest one (now logged either way). */
    if(flags&0xc000){
        static int said;
        if(__atomic_fetch_add(&said,1,__ATOMIC_RELAXED)<8)
            fprintf(stderr,"NVG_VM_MMAP_FLAGS length=0x%zx prot=0x%x flags=0x%x fd=%d: NORESERVE/POPULATE dropped\n",length,prot,flags,fd);
        flags&=~0xc000;
    }
    size_t n=rounded(length);int np=prot_native(prot),jit=0;(void)jit;
#ifdef MAP_JIT
    /* NVIDIA's GL asks for small anonymous read-write-execute blocks for the code it generates (K1 diario 13-dic: Chess,
     * 276 refusals of 0x2000 bytes prot=7, retried every ~256 calls). Darwin gives those as MAP_JIT pages; a process whose
     * signature does not allow JIT gets them refused by the kernel, as before. NVG_VM_EXEC=0 keeps refusing them all. */
    if(prot==7&&(flags&~0x40)==0x22&&fd==-1&&!off){
        const char *x=getenv("NVG_VM_EXEC");
        if(!x||strcmp(x,"0")){np=PROT_READ|PROT_WRITE|PROT_EXEC;jit=1;}
    }
#endif
    /* Linux MAP_32BIT (0x40) asks for the low 2 GB. A 64-bit Darwin process has its first 4 GB as __PAGEZERO, so the
     * request can never be met here; Linux answers ENOMEM when the low range is full and callers then map without it
     * (K1 15-dic: every process asks 0xdbf00 RW and 0x2000 RWX this way and goes on). Same answer, said once. */
    if(flags&0x40){
        static int said;
        if(!__atomic_fetch_add(&said,1,__ATOMIC_RELAXED))
            fprintf(stderr,"NVG_VM_32BIT_UNAVAILABLE length=0x%zx prot=0x%x flags=0x%x: no low 2 GB on Darwin, ENOMEM as Linux\n",length,prot,flags);
        fail(ENOMEM);return MAP_FAILED;
    }
    /* MAP_FIXED|MAP_ANONYMOUS, as Linux: it replaces what the guest holds at that address (libcuda commits and gives
     * back pieces of its reservations this way; cuc14: a refused 2 MB shared RW one ended cuDevicePrimaryCtxRetain with
     * OUT_OF_MEMORY). Only over pages that are the guest's own anonymous memory: the range must lie in a tracked region
     * AND, on Darwin, every page of it must carry this bridge's VM tag, so host pages that came to sit in a hole of a
     * tracked region (K1 15-dic, 0dd2f1c: No Man's Sky's TLV thunks read 0) or a live device alias are never replaced.
     * NVG_VM_FIXED=0 refuses them all, as before. */
    int fixed=0;
    if((flags&0x10)&&(flags&0x20)&&((flags&~0x10)==0x22||(flags&~0x10)==0x21)&&hint&&n&&!((uintptr_t)hint%PAGE)){
        const char *fx=getenv("NVG_VM_FIXED");
        if(!fx||fx[0]!='0'){
            pthread_mutex_lock(&vm_lock);fixed=tracked(hint,n,0)>=0;pthread_mutex_unlock(&vm_lock);
            if(fixed&&!range_is_guest((uintptr_t)hint,n)){
                fixed=0;
                fprintf(stderr,"NVG_VM_FIXED_NOT_GUEST address=%p bytes=0x%zx prot=0x%x flags=0x%x\n",hint,n,prot,flags);
            }
        }
        if(fixed)flags&=~0x10;
    }
    if(!n||n>PTRDIFF_MAX||sysconf(_SC_PAGESIZE)!=PAGE||np<0||
       (flags&~0x23)||((flags&3)!=1&&(flags&3)!=2)||off<0||off%PAGE){
        /* K1 24H241: said, so a refused guest mapping is seen in the unified log (nvg_note.h) */
        fprintf(stderr,"NVG_VM_MMAP_REFUSED hint=%p length=0x%zx prot=0x%x flags=0x%x fd=%d offset=0x%llx\n",hint,length,prot,flags,fd,(unsigned long long)off);
        fail(EINVAL);return MAP_FAILED;
    }
    int nf=(flags&3)==1?MAP_SHARED:MAP_PRIVATE;
    /* Linux ignores fd with MAP_ANONYMOUS (libcuda passes 0 there) */
    if(flags&0x20){if(off){fail(EINVAL);return MAP_FAILED;}fd=-1;nf|=MAP_ANON;}
    else if(ordinary(fd,1))return MAP_FAILED;
    /* after the anonymous/file choice: between the two, the else bound to if(jit) and every anonymous mapping without
     * JIT went through ordinary(-1) and was refused (K1 14-dic: WindowServer's ICD negotiation failed, -3) */
#ifdef MAP_JIT
    if(jit)nf|=MAP_JIT;
#endif
    if(fixed){
        /* inside a tracked region: no new entry, the region keeps covering it */
        int old=errno;void *p=mmap(hint,n,np,nf|MAP_FIXED,NVG_ANON_FD,0);int e=errno;errno=old;
        if(p==MAP_FAILED){fprintf(stderr,"NVG_VM_MMAP_FAILED length=0x%zx prot=0x%x flags=0x%x fixed=1 errno=%d\n",n,prot,flags|0x10,e);fail(e);}
        return p;
    }
    pthread_mutex_lock(&vm_lock);
    int i;for(i=0;i<regions_hw&&regions[i].length;i++){}
    if(i==LIMIT){pthread_mutex_unlock(&vm_lock);vm_note("NVG_VM_TABLE_FULL",NULL,n,LIMIT);fail(ENOMEM);return MAP_FAILED;}
    int old=errno;void *p=mmap(hint,n,np,nf,(flags&0x20)?NVG_ANON_FD:fd,(off_t)off);int e=errno;errno=old;
    if(p!=MAP_FAILED){regions[i]=(struct region){(uintptr_t)p,n};if(i>=regions_hw)regions_hw=i+1;}
    pthread_mutex_unlock(&vm_lock);
    if(p==MAP_FAILED){fprintf(stderr,"NVG_VM_MMAP_FAILED length=0x%zx prot=0x%x flags=0x%x fd=%d errno=%d\n",n,prot,flags,fd,e);fail(e);}
    return p;
}
void *nvg_mmap64(void *p,size_t n,int prot,int flags,int fd,int64_t off){return nvg_mmap(p,n,prot,flags,fd,off);}
/* whether [p, p+n) lies inside one range the guest mapped itself (for a device MAP_FIXED into it) */
int nvg_vm_guest_owns(const void *p,size_t length){
    size_t n=rounded(length);if(!n)return 0;
    pthread_mutex_lock(&vm_lock);int i=tracked((void *)(uintptr_t)p,n,0);pthread_mutex_unlock(&vm_lock);
    return i>=0;
}
static int vm_op(void *p,size_t length,int op,int arg,int posix){
    size_t n=rounded(length);
    int old_guest=*nvg_errno_location();
    if(!n||((uintptr_t)p%PAGE))return posix?22:fail(EINVAL);
    pthread_mutex_lock(&vm_lock);
    /* munmap of part of one mapping is Linux's (libcuda trims an over-sized reservation to its alignment, cuc10/cuc12):
     * the head, the tail, or the middle (which splits the record in two, so one free record is needed first) */
    int i=tracked(p,n,0);
    int split=-1;
    if(i>=0&&op==0&&(uintptr_t)p!=regions[i].base&&(uintptr_t)p+n!=regions[i].base+regions[i].length){
        for(int k=0;k<regions_hw&&split<0;k++)if(!regions[k].length)split=k;
        if(split<0&&regions_hw<LIMIT)split=regions_hw;
        if(split<0)i=-1;
    }
    if(i<0){pthread_mutex_unlock(&vm_lock);vm_note("NVG_VM_UNTRACKED",p,n,op);return posix?22:fail(EINVAL);}
    int old=errno,rc=-1,e=EINVAL;
    switch(op){
        case 0:rc=munmap(p,n);break;
        case 1:rc=mprotect(p,n,arg);break;
        case 2:rc=mlock(p,n);break;
        case 3:rc=munlock(p,n);break;
        case 4:rc=madvise(p,n,arg);break;
    }
    e=errno;errno=old;
    if(!rc&&op==0){
        struct region *r=&regions[i];uintptr_t b=(uintptr_t)p,end=r->base+r->length;
        if(b==r->base&&n==r->length)*r=(struct region){0,0};
        else if(b==r->base){r->base+=n;r->length-=n;}
        else if(b+n==end)r->length-=n;
        else{regions[split]=(struct region){b+n,end-(b+n)};r->length=b-r->base;if(split==regions_hw)regions_hw++;}
    }
    pthread_mutex_unlock(&vm_lock);
    if(posix){*nvg_errno_location()=old_guest;return rc?linux_error(e):0;}
    return rc?fail(e):0;
}
int nvg_munmap(void *p,size_t n){return vm_op(p,n,0,0,0);}
/* A range inside a region the guest holds is emptied for a mapping another layer puts there (the kext's uvm_mmap), and
 * given back as an inaccessible reservation when that mapping ended or failed. The region stays tracked throughout. */
int nvg_vm_hole(void *p,size_t length){
    size_t n=rounded(length);
    if(!n||((uintptr_t)p%PAGE))return fail(EINVAL);
    pthread_mutex_lock(&vm_lock);int i=tracked(p,n,0);pthread_mutex_unlock(&vm_lock);
    if(i<0||!range_is_guest((uintptr_t)p,n)){vm_note("NVG_VM_HOLE_REFUSED",p,n,i);return fail(EINVAL);}
    int old=errno,rc=munmap(p,n),e=errno;errno=old;
    return rc?fail(e):0;
}
int nvg_vm_refill(void *p,size_t length){
    size_t n=rounded(length);
    if(!n||((uintptr_t)p%PAGE))return fail(EINVAL);
    pthread_mutex_lock(&vm_lock);int i=tracked(p,n,0);pthread_mutex_unlock(&vm_lock);
    if(i<0)return fail(EINVAL);
    /* no MAP_FIXED: if anything came to sit in the hole meanwhile it is not replaced */
    int old=errno;void *v=mmap(p,n,PROT_NONE,MAP_PRIVATE|MAP_ANON,NVG_ANON_FD,0);int e=errno;errno=old;
    if(v==MAP_FAILED)return fail(e);
    if(v!=p){munmap(v,n);vm_note("NVG_VM_REFILL_MOVED",p,n,0);return fail(EBUSY);}
    return 0;
}
int nvg_mprotect(void *p,size_t n,int prot){int v=prot_native(prot);return v<0?fail(ENOTSUP):vm_op(p,n,1,v,0);}
int nvg_mlock(void *p,size_t n){return vm_op(p,n,2,0,0);}
int nvg_munlock(void *p,size_t n){return vm_op(p,n,3,0,0);}
static int advice(int v){
    switch(v){
        case 0:return MADV_NORMAL;case 1:return MADV_RANDOM;
        case 2:return MADV_SEQUENTIAL;case 3:return MADV_WILLNEED;
        default:return -1;
    }
}
int nvg_madvise(void *p,size_t n,int v){int a=advice(v);return a<0?fail(ENOTSUP):vm_op(p,n,4,a,0);}
int nvg_posix_madvise(void *p,size_t n,int v){int a=advice(v);return a<0?22:vm_op(p,n,4,a,1);}
