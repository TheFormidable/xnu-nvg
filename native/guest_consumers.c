/* Isolated consumer integration; never registered in the vendor ELF resolver.
 * Caller serializes operations on each FILE/DIR, including close. */
#ifdef __APPLE__
#define _DARWIN_C_SOURCE 1
#else
#define _POSIX_C_SOURCE 200809L
#endif
#include "guest_consumers.h"
#include "guest_fd.h"
#include "uvm_fd.h"
int nvg_vm_hole(void *,size_t);
int nvg_vm_refill(void *,size_t);
#include <pthread.h>
#include <sys/mman.h>
#include <unistd.h>
#include <errno.h>
#include <string.h>
#include <stdlib.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <time.h>
#include "io_trace.h"
#include "nvg_note.h"   /* its refusals, in the system's log; its lines on stderr, only when asked for */
NVG_IO_ENABLE(nvg_consumer_trace_enable)
int *nvg_errno_location(void);
FILE *nvg_fdopen(int,const char *);
int nvg_fclose(FILE *);
void *nvg_mmap(void *,size_t,int,int,int,int64_t);
int nvg_vm_guest_owns(const void *,size_t);
int nvg_munmap(void *,size_t);
void *nvg_guest_mmap_impl(void *,size_t,int,int,int,int64_t);
static int fail(int e){*nvg_errno_location()=e;return -1;}
static void close_native(int fd){int e=errno;(void)close(fd);errno=e;}
int nvg_guest_fxstat(int ver,int fd,struct nvg_stat *out){
    int role=nvg_guest_device_role(fd);
    if(role){
        if(ver!=0&&ver!=1)return fail(22);
        if(!out)return fail(14);
        int rc=nvg_worker_device_stat(role,out);
        if(rc)return rc<0?-1:0;
    }
    int pin=nvg_guest_pin_native(fd);if(pin<0)return -1;
    int rc=nvg___fxstat(ver,pin,out);close_native(pin);return rc;
}
#include <pthread.h>
#include "host_stack_linux.h"
static void vm_backtrace(const char *tag){
    pthread_t self=pthread_self();
#ifdef __APPLE__
    uintptr_t top=(uintptr_t)pthread_get_stackaddr_np(self),bottom=top-pthread_get_stacksize_np(self);
#else
    uintptr_t top,bottom;nvg_linux_stack(self,&bottom,&top);
#endif
    uintptr_t *fp=(uintptr_t*)__builtin_frame_address(0);
    fprintf(stderr,"NVG_VM_BACKTRACE %s",tag);
    for(int i=0;i<12&&(uintptr_t)fp>=bottom&&(uintptr_t)fp+16<=top&&!((uintptr_t)fp&7);i++){
        fprintf(stderr," 0x%lx",(unsigned long)fp[1]);
        uintptr_t *next=(uintptr_t*)fp[0];if(next<=fp)break;fp=next;
    }
    fputc('\n',stderr);
}
static int vm_trace(void){static int on=-1;if(on<0){const char *e=getenv("NVG_VM_TRACE");on=e&&e[0]=='1';}return on;}
/* NVG_SLOW_US=N (see guest_entry.c): a device mmap or a GPU-mapping munmap that takes N us or more prints
 *   NVG_SLOW kind=mmap|munmap fd=<fd> bytes=0x<n> us=<us> */
static long slow_us(void){
    static long v=-1;
    if(v<0){const char *e=getenv("NVG_SLOW_US");long k=e?strtol(e,NULL,10):0;v=k>0&&k<=10000000?k:0;}
    return v;
}
static uint64_t mono_us(void){struct timespec t;clock_gettime(CLOCK_MONOTONIC,&t);return (uint64_t)t.tv_sec*1000000u+(uint64_t)t.tv_nsec/1000u;}
static void slow_note(const char *kind,int fd,size_t n,uint64_t t0){
    uint64_t us=mono_us()-t0;
    if(us<(uint64_t)slow_us())return;
    int saved=errno,e=*nvg_errno_location();
    fprintf(stderr,"NVG_SLOW kind=%s fd=%d bytes=0x%zx us=%llu\n",kind,fd,n,(unsigned long long)us);
    fflush(stderr);errno=saved;*nvg_errno_location()=e;
}
static void *guest_mmap(void *p,size_t n,int prot,int flags,int fd,int64_t off);
void *nvg_guest_mmap(void *p,size_t n,int prot,int flags,int fd,int64_t off){
    if(!slow_us()||(flags&0x20))return guest_mmap(p,n,prot,flags,fd,off);
    uint64_t t0=mono_us();
    void *v=guest_mmap(p,n,prot,flags,fd,off);
    slow_note("mmap",fd,n,t0);
    return v;
}
static void *guest_mmap(void *p,size_t n,int prot,int flags,int fd,int64_t off){
    if(vm_trace()&&!(flags&0x20)&&nvg_guest_device_role(fd)){
        void *v=nvg_guest_mmap_impl(p,n,prot,flags,fd,off);int e=*nvg_errno_location();
        fprintf(stderr,"NVG_VM_TRACE mmap fd=%d bytes=0x%zx -> %p\n",fd,n,v);fflush(stderr);*nvg_errno_location()=e;return v;
    }
    return nvg_guest_mmap_impl(p,n,prot,flags,fd,off);
}
/* mmap of /dev/nvidia-uvm: libcuda maps its UVM semaphore pool for the CPU with MAP_SHARED|MAP_FIXED at the pool's own
 * address, offset == address (uvm_mmap's rule), over the reservation it holds there. The reservation is unmapped first,
 * as Linux's mmap_region does, then the kext's uvm_mmap maps the pool's pages at that address; the range stays the
 * guest's (tracked). A failure puts an inaccessible reservation back. A managed range (cuMemAllocManaged) is mapped the
 * same way by libcuda; its pages come by faults, see below. Any other mmap of the fd is refused by uvm_mmap's own rules
 * in the kext, not here, except what cannot reach it: no address, or one outside what the guest holds. */
static void *uvm_mmap(uint32_t token,void *p,size_t n,int prot,int flags,int fd,int64_t off){
    size_t len=(n+4095)&~(size_t)4095;int rc=0;
    if(!p||flags!=0x11||off<0||(uint64_t)off!=(uint64_t)(uintptr_t)p||!len)rc=22;
    else if(!nvg_vm_guest_owns(p,len))rc=22;
    else if(nvg_vm_hole(p,len))rc=*nvg_errno_location();
    else if((rc=nvg_uvm_mmap(token,(uint64_t)(uintptr_t)p,len,(uint32_t)prot,(uint64_t)off))){
        nvg_vm_refill(p,len);
        /* EOPNOTSUPP: the mapping's pages come by faults (managed memory). Where the kernel serves them, the range
         * stays the inaccessible reservation it is again, and the kernel maps single pages over it (uvm_fd.c). */
        if(rc==95){int f=nvg_uvm_mmap_faulting(token,(uint64_t)(uintptr_t)p,len,(uint32_t)prot,(uint64_t)off);if(f!=19)rc=f;}
    }
    {
        static int said;
        if(vm_trace()||__atomic_fetch_add(&said,1,__ATOMIC_RELAXED)<32){
            fprintf(stderr,"NVG_UVM_MMAP fd=%d address=%p bytes=0x%zx prot=0x%x flags=0x%x offset=0x%llx rc=%d\n",fd,p,n,prot,flags,(unsigned long long)off,rc);
            fflush(stderr);}
    }
    if(rc){fail(rc);return MAP_FAILED;}
    return p;
}
/* A range nvg_uvm_mmap mapped is the kext's: when the guest unmaps it, or maps over it with MAP_FIXED (libcuda drops its
 * semaphore pool's CPU view by mapping PROT_NONE over it, then UVM_FREE, which nvidia-uvm refuses while the view is
 * alive: cuc19, the second context's pool got ADDRESS_IN_USE), the kext's MUNMAP ends it, as the vma's close on Linux,
 * never a native munmap or mmap under the kext's mapping. Where the kext's mappings were is the guest's reservation
 * again. <0: none there; 0: done; >0: errno. */
static int uvm_release_range(void *p,size_t n,const char *why){
    uint64_t rb[8],rl[8];int rest=0;
    const uint64_t len=((uint64_t)n+4095)&~(uint64_t)4095;
    int u=nvg_uvm_munmap_range((uint64_t)(uintptr_t)p,len,rb,rl,&rest);
    if(u<0)return u;
    {static int said;
     if(u||vm_trace()||__atomic_fetch_add(&said,1,__ATOMIC_RELAXED)<16){
        int e=*nvg_errno_location();fprintf(stderr,"NVG_UVM_MUNMAP by=%s address=%p bytes=0x%zx rc=%d rest=%d\n",why,p,n,u,rest);fflush(stderr);*nvg_errno_location()=e;}}
    if(u)return u;
    uint64_t at=(uint64_t)(uintptr_t)p,end=at+len;
    for(int i=0;i<=rest;i++){
        uint64_t stop=i<rest?rb[i]:end;
        if(stop>at)nvg_vm_refill((void *)(uintptr_t)at,(size_t)(stop-at));
        if(i<rest)at=rb[i]+rl[i];
    }
    return 0;
}
void *nvg_guest_mmap_impl(void *p,size_t n,int prot,int flags,int fd,int64_t off){
    if(flags&0x20){
        if(p&&(flags&0x10)){int u=uvm_release_range(p,n,"mmap_fixed");if(u>0){fail(u);return MAP_FAILED;}}
        void *v=nvg_mmap(p,n,prot,flags,fd,off);
        if(p&&vm_trace()){int e=*nvg_errno_location();
            fprintf(stderr,"NVG_VM_TRACE anon hint=%p bytes=0x%zx prot=0x%x flags=0x%x -> %p errno=%d\n",p,n,prot,flags,v,v==MAP_FAILED?e:0);
            vm_backtrace("mmap");
            fflush(stderr);*nvg_errno_location()=e;}
        return v;
    }
    if(nvg_guest_device_role(fd)){
        if(p){
            /* MAP_SHARED|MAP_FIXED inside a range the guest holds: only a CUDA MAP_FIXED mapping takes it (vfd checks) */
            if(flags!=0x11||!nvg_vm_guest_owns(p,n)){
                fprintf(stderr,"NVG_GPU_MMAP_FIXED_REFUSED fd=%d address=%p bytes=0x%zx prot=0x%x flags=0x%x held=%d\n",fd,p,n,prot,flags,flags==0x11&&nvg_vm_guest_owns(p,n));
                fail(95);return MAP_FAILED;
            }
            int rc=nvg_guest_map_claim_fixed(fd,n,prot,(uint64_t)(uintptr_t)p,off);
            return rc?MAP_FAILED:p;
        }
        uint64_t address=0;int rc=nvg_guest_map_claim(fd,n,prot,flags,off,&address);
        if(nvg_io_take()){
            int saved=errno;
            fprintf(stderr,"NVG_GPU_MMAP fd=%d bytes=%zu prot=0x%x flags=0x%x offset=0x%llx rc=%d\n",fd,n,prot,flags,(unsigned long long)off,rc);
            fflush(stderr);errno=saved;
        }
        return rc?MAP_FAILED:(void*)(uintptr_t)address;
    }
    uint32_t uvm=0;
    if(!nvg_guest_uvm_token(fd,&uvm))return uvm_mmap(uvm,p,n,prot,flags,fd,off);
    int pin=nvg_guest_pin_native(fd);
    if(pin<0){
        {   /* never silent (cuc13: libcuda's mmap of /dev/nvidia-uvm over its semaphore pool failed unseen, then 801) */
            static int said;int e=*nvg_errno_location();
            if(__atomic_fetch_add(&said,1,__ATOMIC_RELAXED)<32){
                fprintf(stderr,"NVG_MMAP_FD_REFUSED fd=%d hint=%p bytes=0x%zx prot=0x%x flags=0x%x offset=0x%llx errno=%d\n",fd,p,n,prot,flags,(unsigned long long)off,e);
                fflush(stderr);}
            *nvg_errno_location()=e;
        }
        if(vm_trace()){int e=*nvg_errno_location();
            fprintf(stderr,"NVG_VM_TRACE fd_refused fd=%d hint=%p bytes=0x%zx prot=0x%x flags=0x%x offset=0x%llx errno=%d\n",fd,p,n,prot,flags,(unsigned long long)off,e);
            fflush(stderr);*nvg_errno_location()=e;}
        return MAP_FAILED;
    }
    void *v=nvg_mmap(p,n,prot,flags,pin,off);close_native(pin);return v;
}
static int guest_munmap_one(void *p,size_t n);
int nvg_guest_munmap(void *p,size_t n){
    int u=uvm_release_range(p,n,"munmap");
    if(u>0)return fail(u);
    return guest_munmap_one(p,n);
}
static int guest_munmap_one(void *p,size_t n){
    uint64_t t0=slow_us()?mono_us():0;
    int rc=nvg_guest_map_munmap((uintptr_t)p,n);
    if(t0&&rc!=2)slow_note("munmap",-1,n,t0);
    if(vm_trace()&&rc!=2){fprintf(stderr,"NVG_VM_TRACE munmap gpu %p bytes=0x%zx rc=%d\n",p,n,rc);fflush(stderr);}
    if(vm_trace()&&rc==2&&n>=0x100000){fprintf(stderr,"NVG_VM_TRACE munmap host %p bytes=0x%zx\n",p,n);vm_backtrace("munmap");fflush(stderr);}
    return rc==2?nvg_munmap(p,n):rc?fail(rc):0;
}
#define LIMIT 1024
struct owner {void *stream;int kind,fd;};
static struct owner owners[LIMIT];
/* Lifecycle setup/teardown requires a quiescent guest. Slots have stable addresses. */
static FILE *standard[3],*standard_owned[3];
static int standard_ready;
static pthread_mutex_t lock=PTHREAD_MUTEX_INITIALIZER;
static int register_owner(void *stream,int kind,int fd){
    pthread_mutex_lock(&lock);int i;
    for(i=0;i<LIMIT&&owners[i].stream;i++){}
    if(i<LIMIT)owners[i]=(struct owner){stream,kind,fd};
    pthread_mutex_unlock(&lock);return i<LIMIT?0:fail(24);
}
static int get_owner(void *stream,int kind,int take){
    int fd=-1;pthread_mutex_lock(&lock);
    if(stream)for(int i=0;i<LIMIT;i++)
        if(owners[i].stream==stream&&owners[i].kind==kind){
            fd=owners[i].fd;if(take)owners[i]=(struct owner){0};break;
        }
    pthread_mutex_unlock(&lock);return fd<0?fail(9):fd;
}
FILE *nvg_guest_fdopen(int fd,const char *mode){
    int pin=nvg_guest_claim_native(fd);if(pin<0)return NULL;
    FILE *f=nvg_fdopen(pin,mode);
    if(!f){close_native(pin);nvg_guest_release_claim(fd,0);return NULL;}
    if(register_owner(f,1,fd)){
        int e=*nvg_errno_location();nvg_fclose(f);nvg_guest_release_claim(fd,0);fail(e);return NULL;
    }
    return f;
}
static int mode_flags(const char *m){
    if(!m||!*m)return -1;
    int flags;
    switch(*m++){case 'r':flags=0;break;case 'w':flags=1|0x40|0x200;break;
        case 'a':flags=1|0x40|0x400;break;default:return -1;}
    /* glibc's 'e' is O_CLOEXEC at open (NVIDIA's GLCache opens its .toc with "rb+e" and "ab+e");
       'x', 'c' and 'm' stay refused until something needs them */
    int plus=0,binary=0,cloexec=0;
    while(*m){if(*m=='+'&&!plus)plus=1;else if(*m=='b'&&!binary)binary=1;else if(*m=='e'&&!cloexec)cloexec=1;else return -1;m++;}
    if(plus)flags=(flags&~3)|2;
    if(cloexec)flags|=0x80000;
    return flags;
}
static FILE *guest_fopen(const char *path,const char *mode){
    int flags=mode_flags(mode);
    if(flags<0){fail(22);return NULL;}
    /* Do not even open the control client on a stdio path. */
    if(path&&(!strcmp(path,"/dev/nvidiactl"))){fail(95);return NULL;}
    /* the host stream takes the mode without 'e': close-on-exec is already on the descriptor */
    char host_mode[8];size_t n=0;
    for(const char *c=mode;*c&&n<sizeof host_mode-1;c++)if(*c!='e')host_mode[n++]=*c;
    host_mode[n]=0;
    int fd=nvg_guest_open(path,flags,0666);if(fd<0)return NULL;
    FILE *f=nvg_guest_fdopen(fd,host_mode);
    if(!f){int e=*nvg_errno_location();nvg_guest_close(fd);fail(e);}
    return f;
}
FILE *nvg_guest_fopen(const char *path,const char *mode){
    FILE *out=guest_fopen(path,mode);
    /* detail = the mode string's first 8 bytes, little-endian, so a refused mode is visible in the trace */
    unsigned long md=0;
    for(int i=0;mode&&i<8&&mode[i];i++)md|=(unsigned long)(unsigned char)mode[i]<<(8*i);
    nvg_io_log("fopen",path,512,out?0:-1,*nvg_errno_location(),md);return out;
}
int nvg_guest_fileno(FILE *f){return get_owner(f,1,0);}
int nvg_guest_fclose(FILE *f){
    int fd=get_owner(f,1,1);if(fd<0)return -1;
    for(int i=0;i<3;i++){
        if(standard[i]==f)standard[i]=NULL;
        if(standard_owned[i]==f)standard_owned[i]=NULL;
    }
    int rc=nvg_fclose(f),e=*nvg_errno_location();
    int release=nvg_guest_release_claim(fd,1);
    if(rc){fail(e);return rc;}return release;
}
struct nvg_dir *nvg_guest_opendir(const char *path){
    struct nvg_dir *d=nvg_opendir(path);if(!d)return NULL;
    int native=nvg_dirfd(d);
    int fd=native<0?-1:nvg_guest_import(native,1);
    if(fd<0){int e=*nvg_errno_location();nvg_closedir(d);fail(e);return NULL;}
    int pin=nvg_guest_claim_native(fd);
    if(pin<0){int e=*nvg_errno_location();nvg_guest_close(fd);nvg_closedir(d);fail(e);return NULL;}
    close_native(pin);
    if(register_owner(d,2,fd)){
        int e=*nvg_errno_location();nvg_guest_release_claim(fd,1);nvg_closedir(d);fail(e);return NULL;
    }
    return d;
}
int nvg_guest_dirfd(struct nvg_dir *d){return get_owner(d,2,0);}
int nvg_guest_closedir(struct nvg_dir *d){
    int fd=get_owner(d,2,1);if(fd<0)return -1;
    int rc=nvg_closedir(d),e=*nvg_errno_location();
    int release=nvg_guest_release_claim(fd,1);
    if(rc){fail(e);return rc;}return release;
}

/* Explicit, host-only setup. Duplicate sources, never close the host originals.
 * No implicit process-wide stdio replacement. */
int nvg_guest_stdio_init(int input,int output,int error){
    if(standard_ready)return fail(16);
    int sources[3]={input,output,error},installed=0;
    const char *modes[3]={"r","w","w"};
    for(int i=0;i<3;i++){
        if(nvg_guest_install_stdio_fd(i,sources[i]))goto rollback;
        installed++;
        standard_owned[i]=nvg_guest_fdopen(i,modes[i]);
        if(!standard_owned[i])goto rollback;
        /* Trusted setup accepts regular files and pipes only. Fix buffering
         * before the first operation; stderr must not be fully buffered. */
        if(i&&setvbuf(standard_owned[i],NULL,i==2?_IONBF:_IOFBF,i==2?0:BUFSIZ)){
            fail(5);goto rollback;
        }
    }
    for(int i=0;i<3;i++)standard[i]=standard_owned[i];
    standard_ready=1;return 0;
rollback:;
    int e=*nvg_errno_location();
    for(int i=0;i<installed;i++){
        if(standard_owned[i])nvg_guest_fclose(standard_owned[i]);
        else nvg_guest_close(i);
    }
    return fail(e);
}
int nvg_guest_stdio_shutdown(void){
    if(!standard_ready)return fail(22);
    int rc=0,e=0;
    for(int i=0;i<3;i++){
        if(standard_owned[i]&&nvg_guest_fclose(standard_owned[i])){rc=-1;e=*nvg_errno_location();}
        standard[i]=NULL;
    }
    standard_ready=0;return rc?fail(e):0;
}
void *nvg_guest_stdio_slot(unsigned i){return i<3?&standard[i]:NULL;}
int nvg_vfprintf(FILE *,const char *,va_list);
int nvg_fputs(const char *,FILE *);
int nvg_fputc(int,FILE *);
int nvg_fflush(FILE *);
int nvg_guest_printf(const char *format,...){
    FILE *f=standard[1];if(get_owner(f,1,0)<0)return -1;
    va_list ap;va_start(ap,format);int rc=nvg_vfprintf(f,format,ap);va_end(ap);return rc;
}
int nvg_guest_puts(const char *s){
    FILE *f=standard[1];if(get_owner(f,1,0)<0)return -1;
    flockfile(f);
    int rc=nvg_fputs(s,f);
    if(rc>=0)rc=nvg_fputc('\n',f);
    funlockfile(f);return rc<0?-1:0;
}
int nvg_guest_putchar(int v){
    FILE *f=standard[1];return get_owner(f,1,0)<0?-1:nvg_fputc(v,f);
}
int nvg_guest_fflush(FILE *f){
    if(f)return get_owner(f,1,0)<0?-1:nvg_fflush(f);
    /* Only registered guest FILEs, not unrelated host streams. */
    int rc=0,e=0;
    pthread_mutex_lock(&lock);
    for(int i=0;i<LIMIT;i++)if(owners[i].stream&&owners[i].kind==1)
        if(nvg_fflush(owners[i].stream)){rc=-1;e=*nvg_errno_location();}
    pthread_mutex_unlock(&lock);
    return rc?fail(e):0;
}
